import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { on, once } from 'node:events';
import { mkdtemp, readFile, rm } from 'node:fs/promises';
import { createServer } from 'node:http';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { setTimeout as delay } from 'node:timers/promises';

const host = '127.0.0.1';
const controller = new AbortController();
const { signal } = controller;
const children = [];
let stage = 'read the build artifacts';
const timeout = setTimeout(() => controller.abort(new Error(`Timed out while waiting to ${stage}`)), 40_000);
const interrupt = () => controller.abort(new Error(`Interrupted while waiting to ${stage}`));
for (const name of ['SIGINT', 'SIGTERM']) process.on(name, interrupt);

function launch(command, args, env = process.env) {
    const child = spawn(command, args, { env, detached: true, stdio: ['ignore', 'ignore', 'pipe'] });
    const processInfo = { child, command, stderr: '' };
    children.push(processInfo);
    child.stderr.setEncoding('utf8').on('data', chunk => {
        processInfo.stderr = (processInfo.stderr + chunk).slice(-6000);
    });
    child.on('error', error => controller.abort(error));
    child.on('exit', (code, name) => {
        controller.abort(new Error(`${command} exited (${name ?? code}) while waiting to ${stage}`));
    });
    return child;
}

async function stop({ child }) {
    if (!child.pid) return;
    const kill = name => {
        try { process.kill(-child.pid, name); }
        catch (error) { if (error.code !== 'ESRCH') throw error; }
    };
    const exited = () => child.exitCode !== null || child.signalCode !== null;
    kill('SIGTERM');
    try {
        if (!exited()) await once(child, 'exit', { signal: AbortSignal.timeout(2500) });
    } catch (error) {
        if (error.name !== 'AbortError') throw error;
    } finally {
        kill('SIGKILL');
        if (!exited()) await once(child, 'exit', { signal: AbortSignal.timeout(2500) });
    }
}

async function waitFor(description, check) {
    stage = description;
    while (true) {
        signal.throwIfAborted();
        const result = await check();
        if (result) return result;
        await delay(50, undefined, { signal });
    }
}

async function listen(server) {
    server.listen(0, host);
    await once(server, 'listening', { signal });
    return server.address().port;
}

const close = server => new Promise(resolve => {
    server.close(resolve);
    server.closeAllConnections();
});

async function openSocket(url) {
    const socket = new WebSocket(url);
    socket.binaryType = 'arraybuffer';
    const opening = on(socket, 'open', { signal, close: ['error', 'close'] });
    try {
        if (!(await opening.next()).done) return socket;
    } finally {
        await opening.return();
        if (socket.readyState !== WebSocket.OPEN) socket.close();
    }
}

function binary(type, value, size) {
    const data = Buffer.alloc(size);
    data[`write${type}LE`](value);
    return data;
}

const u16 = value => binary('UInt16', value, 2);
const u32 = value => binary('UInt32', value, 4);
const u64 = value => binary('BigUInt64', BigInt(value), 8);
const f32 = value => binary('Float', value, 4);
const bytes = data => Buffer.concat([u32(data.length), data]);

function readFrame(data) {
    assert.ok(data.length >= 12, 'Missing n2t header');
    assert.equal(data.readUInt32LE(0), data.length - 12, 'Incorrect n2t payload length');
    return { op: data.readUInt16LE(4), flags: data.readUInt16LE(6),
             target: data.readUInt32LE(8), body: data.subarray(12) };
}

async function publish(socket, protocol, op, color, sequence) {
    const { cap, client_role: role, flag } = protocol.enums;
    const name = bytes(Buffer.from('wasm-smoke'));
    const events = on(socket, 'message', { signal, close: ['close', 'error'] });
    const send = (opcode, target, flags, ...parts) => {
        const payload = Buffer.concat(parts);
        socket.send(Buffer.concat([u32(payload.length), u16(opcode), u16(flags), u32(target), payload]));
    };
    async function receive(expected) {
        stage = `receive plugin reply for opcode 0x${expected.toString(16)}`;
        while (true) {
            const event = await events.next();
            assert.ok(!event.done, 'Plugin WebSocket disconnected');
            const frame = readFrame(Buffer.from(event.value[0].data));
            assert.notEqual(frame.op, op.ERROR, `Server rejected fixture: ${frame.body.toString('utf8', 10)}`);
            if (frame.op === expected) return frame.body;
        }
    }
    try {
        send(op.HELLO, 0, 0, Buffer.from(protocol.magic), u16(protocol.version.major),
             u16(protocol.version.minor), u64(cap.DRAW_LIST), Buffer.of(role.PLUGIN), name);
        const hello = await receive(op.HELLO_ACK);
        assert.equal(hello.toString('ascii', 0, 4), protocol.magic);
        assert.equal(hello.readBigUInt64LE(8), BigInt(cap.DRAW_LIST));
        assert.equal(hello[16], role.PLUGIN);
        const capabilities = await receive(op.CAPABILITIES);
        send(op.CAPABILITIES, 0, 0, capabilities);
        send(op.SESSION_CREATE, 0, 0, u32(0), name);
        const session = (await receive(op.SESSION_CREATE)).readUInt32LE();
        assert.ok(session, 'Server did not create the fixture session');
        send(op.SURFACE_CREATE, session, 0, u32(0), u32(640), u32(480), f32(1));
        const surface = (await receive(op.SURFACE_CREATE)).readUInt32LE();
        assert.ok(surface, 'Server did not create the fixture surface');
        const clear = protocol.draw_commands.find(command => command.name === 'CLEAR');
        send(op.DRAW_LIST, surface, 0, bytes(Buffer.concat([u16(Number(clear.opcode)), u32(4), u32(color)])));
        send(op.FRAME_COMMIT, surface, flag.END_OF_FRAME, u64(sequence));
        send(op.PING, 0, 0, u64(sequence));
        assert.equal((await receive(op.PONG)).readBigUInt64LE(), sequence);
        return surface;
    } finally {
        await events.return();
    }
}

function cdp(socket, event) {
    let id = 0;
    const pending = new Map();
    signal.addEventListener('abort', () => {
        for (const { reject } of pending.values()) reject(signal.reason);
    }, { once: true });
    socket.addEventListener('close', () => controller.abort(new Error('Chromium lost its DevTools connection')));
    socket.addEventListener('message', ({ data }) => {
        try {
            const message = JSON.parse(data);
            if (!message.id) return event(message);
            const reply = pending.get(message.id);
            pending.delete(message.id);
            if (message.error) reply.reject(new Error(`${reply.method}: ${message.error.message}`));
            else reply.resolve(message.result);
        } catch (error) {
            controller.abort(error);
        }
    });
    return (method, params) => {
        signal.throwIfAborted();
        const reply = Promise.withResolvers();
        pending.set(++id, { ...reply, method });
        socket.send(JSON.stringify({ id, method, params }));
        return reply.promise;
    };
}

async function view(devtools, url, op, surface, sequence, color) {
    let committed = false;
    let acknowledged = false;
    const send = cdp(devtools, ({ method, params }) => {
        if (method === 'Runtime.exceptionThrown') {
            const error = params.exceptionDetails;
            throw new Error(error.exception?.description ?? error.text);
        }
        if (!['Network.webSocketFrameReceived', 'Network.webSocketFrameSent'].includes(method) ||
            params.response.opcode !== 2) return;
        const frame = readFrame(Buffer.from(params.response.payloadData, 'base64'));
        if (method === 'Network.webSocketFrameReceived') {
            assert.notEqual(frame.op, op.ERROR, `Server rejected viewer: ${frame.body.toString('utf8', 10)}`);
            if (frame.op === op.FRAME_COMMIT && frame.target === surface)
                committed ||= frame.body.readBigUInt64LE() === sequence;
        } else if (frame.op === op.FRAME_ACK && frame.target === surface) {
            acknowledged ||= committed && frame.body.readBigUInt64LE() === sequence;
        }
    });
    await send('Network.enable');
    await send('Runtime.enable');
    await send('Emulation.setDeviceMetricsOverride', { width: 640, height: 480, deviceScaleFactor: 1, mobile: false });
    const navigation = await send('Page.navigate', { url });
    assert.ok(!navigation.errorText, navigation.errorText);
    await waitFor('receive the browser frame acknowledgement', () => acknowledged);
    await waitFor('see the fixture color in the browser screenshot', async () => {
        const { data } = await send('Page.captureScreenshot', {
            clip: { x: 320, y: 240, width: 1, height: 1, scale: 1 },
        });
        // Decode the compositor screenshot in Chromium so WebGL buffer lifetime is irrelevant.
        const { result, exceptionDetails } = await send('Runtime.evaluate', {
            expression: `(async () => {
                const png = await fetch('data:image/png;base64,${data}');
                const image = await createImageBitmap(await png.blob());
                const ctx = new OffscreenCanvas(1, 1).getContext('2d');
                ctx.drawImage(image, 0, 0);
                return Array.from(ctx.getImageData(0, 0, 1, 1).data);
            })()`,
            awaitPromise: true, returnByValue: true,
        });
        assert.ok(!exceptionDetails, exceptionDetails?.exception?.description);
        const pixel = result.value;
        stage = `see the fixture color ${color} in the browser screenshot (last pixel ${pixel})`;
        return pixel.every((value, i) => value === color[i]);
    });
}

let temp, http, fixture, devtools;
try {
    const types = {
        '/index.html': 'text/html', '/n2t-gui.js': 'text/javascript',
        '/n2t-gui.wasm': 'application/wasm', '/n2t-gui.data': 'application/octet-stream',
    };
    const assets = new Map(await Promise.all(Object.keys(types).map(async path =>
        [path, await readFile(`build/wasm${path}`, { signal })])));
    const protocol = JSON.parse(await readFile('protocol/n2t.json', { encoding: 'utf8', signal }));
    const op = Object.fromEntries(Object.values(protocol.groups).flat().map(m => [m.name, Number(m.opcode)]));
    temp = await mkdtemp(join(tmpdir(), 'n2t-wasm-'));

    stage = 'bind loopback listeners';
    // shortcut: the server requires a nonzero port, use direct ephemeral binding when the CLI reports its port.
    const reservation = createServer();
    const port = await listen(reservation).finally(() => close(reservation));
    const ws = `ws://${host}:${port}`;
    const env = Object.fromEntries(Object.entries(process.env).filter(([name]) => !name.startsWith('N2T_')));
    launch('./build/n2t-server', ['--socket', join(temp, 'n2t.sock'), '--ws-bind', host,
        '--ws-port', String(port), '--resize-policy', 'fixed'], {
        ...env, XDG_CONFIG_HOME: temp, XDG_STATE_HOME: temp, XDG_RUNTIME_DIR: temp,
    });
    fixture = await waitFor('connect to n2t-server over WebSocket', () => openSocket(ws));
    const color = 0x1264beff;
    const sequence = 42n;
    const surface = await publish(fixture, protocol, op, color, sequence);

    http = createServer((request, response) => {
        const path = request.url.split('?')[0];
        if (!assets.has(path)) return response.writeHead(404).end();
        response.writeHead(200, { 'Content-Type': types[path] }).end(assets.get(path));
    });
    const httpPort = await listen(http);
    const profile = join(temp, 'chrome');
    launch(process.env.CHROME || 'chromium', [
        '--headless', '--no-sandbox', '--disable-dev-shm-usage', '--disable-breakpad',
        '--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--no-first-run',
        '--disable-background-networking', '--no-proxy-server',
        '--remote-debugging-port=0', `--user-data-dir=${profile}`, 'about:blank',
    ]);
    const debugPort = await waitFor('discover the Chromium DevTools port', async () => {
        try { return (await readFile(join(profile, 'DevToolsActivePort'), { encoding: 'utf8', signal })).split('\n')[0]; }
        catch (error) { if (error.code !== 'ENOENT') throw error; }
    });
    stage = 'connect to Chromium DevTools';
    const targets = await (await fetch(`http://${host}:${debugPort}/json/list`, { signal })).json();
    const page = targets.find(target => target.type === 'page');
    assert.ok(page, 'Chromium did not expose a page target');
    devtools = await openSocket(page.webSocketDebuggerUrl);
    assert.ok(devtools, 'Chromium refused the DevTools WebSocket');
    await view(devtools, `http://${host}:${httpPort}/index.html?ws=${encodeURIComponent(ws)}`,
               op, surface, sequence, [...u32(color).reverse()]);
} catch (error) {
    console.error(signal.aborted ? signal.reason : error);
    for (const { command, stderr } of children) {
        if (stderr) console.error(`${command} stderr:\n${stderr.trimEnd()}`);
    }
    process.exitCode = 1;
} finally {
    clearTimeout(timeout);
    devtools?.close();
    fixture?.close();
    try {
        await Promise.all([http && close(http), ...children.map(stop)]);
    } finally {
        if (temp) await rm(temp, { recursive: true, force: true, maxRetries: 3 });
        for (const name of ['SIGINT', 'SIGTERM']) process.off(name, interrupt);
    }
}
if (!process.exitCode)
    console.log('WASM smoke passed. Chromium acknowledged the live n2t frame and rendered the fixture color.');
