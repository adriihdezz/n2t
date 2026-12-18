#!/usr/bin/env bash
# Requires the normal native build tools, Python 3.10+, xvfb-run and ImageMagick.
set -euo pipefail
cd "$(dirname "$0")/.."
work=$HOME/.n2t-m62-test
umask 077
mkdir -m700 "$work"
cleanup() {
    if [[ -L $work/ghostty-vt ]]; then unlink "$work/ghostty-vt"; fi
    rm -r -- "$work"
}
trap cleanup EXIT
core_sources() {
    find server libn2t gui tools protocol Makefile ROADMAP.md -type f -print0 |
        sort -z | xargs -0 sha256sum
}
# M7.3 supplies the extracted host objects and relocated runtime.
[[ $# == 0 || $# == 2 ]]
build=${1:-$work}
runtime=${2:-$work}
if [[ $# == 0 ]]; then
    core_sources > "$work/before"
    make -sj6 BUILD_DIR="$work" TEST_DIR="$work/tests" GHOSTTY="$PWD/build/ghostty-vt" \
        "$work"/n2t{,-server,-commands,-tabs,-gui,-demo} "$work"/plugins/{n2t-sdl,sdl.n2t.json}
fi

# Supply the trusted host side of the published protocol/tests/desktop.c setup.
# Only the host embeds the opaque server API. Plugins get wire channels only.
cc -Iserver -Iprotocol -Ilibn2t -x c - -x none "$build"/obj/server/n2t_*.o \
    "$build/libn2t-core.a" $(pkg-config --libs lua liblz4 libzstd libsodium) -pthread -lm \
    -o "$work/host" <<'C'
#include "n2t_server.h"
#include <assert.h>
#include <poll.h>
#include <stdio.h>
int main(void) {
    n2t_server_config cfg;
    assert(!n2t_server_config_defaults(&cfg));
    n2t_server *s = n2t_server_create(&cfg);
    n2t_server_config_free(&cfg);
    assert(s && !n2t_server_listen_unix(s, "n2t.sock"));
    const char *names[] = {"output", "manager", "ui", "preview", "list"};
    struct pollfd fds[5];
    for (int i = 0; i < 5; i++) {
        fds[i] = (struct pollfd){n2t_transport_unix_listen(names[i], 1), POLLIN, 0};
        assert(fds[i].fd >= 0);
    }
    puts("ready");
    fflush(stdout);
    while (n2t_server_step(s, 10) >= 0) {
        if (poll(fds, 5, 0) <= 0) continue;
        for (int i = 0; i < 5; i++) {
            if (!(fds[i].revents & POLLIN)) continue;
            n2t_grant g = {.view_id=i+1, .raw=true, .writer=i<3, .preview_only=i==3,
                .role=i ? N2T_CLIENT_ROLE_PLUGIN : N2T_CLIENT_ROLE_VIEWER,
                .caps=N2T_CAP_SESSION_LIST | N2T_CAP_SESSION_WATCH | N2T_CAP_SESSION_VIEW,
                .desktop_view_id=(i==1 || i==2), .desktop_ui=i==2};
            if (!i) g.caps = N2T_CAP_DESKTOP_OUTPUT;
            if (i==1) g.caps |= N2T_CAP_DESKTOP_LAYOUT;
            assert(!n2t_server_admit(s, n2t_transport_unix_accept(fds[i].fd), &g));
        }
    }
    return 1;
}
C

plugins=$work/.local/share/n2t/plugins
install -d "$plugins"
install -m755 examples/external-{app/n2t-counter,picker/n2t-alt-picker,viewer/n2t-alt-viewer} "$plugins/"
repo=$PWD
[[ $work != "$repo"/* ]]
cd "$work"
env -i HOME="$work" XDG_RUNTIME_DIR="$work" TMPDIR="$work" LANG=C.UTF-8 \
    N2T_PLUGIN_PATH="$runtime/plugins" PATH="$plugins:$runtime/plugins:$runtime:/usr/bin:/bin" SDL_VIDEO_DRIVER=x11 SDL_RENDER_DRIVER=software \
    xvfb-run -a -s '-screen 0 800x480x24' python3 -u - <<'PY'
import ast, itertools, json, runpy, shutil, signal, socket, subprocess as sp, sys, time
from contextlib import ExitStack
from pathlib import Path
from struct import pack, unpack

label = "Café M6.2"
roles = {"counter":"app", "alt-picker":"desktop", "alt-viewer":"viewer"}
for name in roles:
    path = Path(shutil.which("n2t-" + name))
    assert path.is_relative_to(Path.cwd())
    source = path.read_text()
    assert "sdl" not in source.lower() and "#include" not in source
    for node in ast.walk(ast.parse(source)):
        if isinstance(node, (ast.Import, ast.ImportFrom)):
            modules = [node.module] if isinstance(node, ast.ImportFrom) else [a.name for a in node.names]
            assert all(m.split(".")[0] in sys.stdlib_module_names for m in modules)
print("PASS a  standalone Python programs outside the checkout, stdlib only")
try:
    rows = sp.check_output(["n2t", "plugins"], text=True).splitlines()
    for name, role in roles.items():
        assert any(row.split()[1:3] == [name, role] and row.split()[4] == "user" and row.endswith("selected")
                   and shutil.which("n2t-" + name) in row for row in rows), rows
finally:
    sp.run(["n2t", "shutdown"], check=True)
print("PASS b  user plugins selected", roles)

picker = runpy.run_path(shutil.which("n2t-alt-picker"))
Peer, Reader, blob = (picker[k] for k in ("Peer", "Reader", "blob"))
Frame = runpy.run_path(shutil.which("n2t-alt-viewer"))["Frame"]
stack = ExitStack()

def stop(p):
    p.terminate()
    try:
        p.wait(2)
    except sp.TimeoutExpired:
        p.kill()
        p.wait()

def start(*args, **kw):
    p = sp.Popen(args, **kw)
    stack.callback(stop, p)
    return p

def connect(path):
    s = stack.enter_context(socket.socket(socket.AF_UNIX))
    s.settimeout(5)
    s.connect(path)
    return s

def until(fn):
    for _ in range(100):
        value = fn()
        if value:
            return value
        time.sleep(.04)
    raise AssertionError(fn)

def sessions():
    rooms.send(0x102)
    r = Reader(Reader(rooms.expect(0x103)).bytes())
    rows = {}
    while r.pos < len(r.data):
        sid, = r.fields("I")
        name = r.text()
        rows[name] = (sid, *r.fields("I"))
    return rows

requests = itertools.count(1)
def snapshot():
    rid = next(requests)
    monitor.send(0x611, pack("<I", rid))
    reply = Reader(monitor.expect(0x613))
    assert reply.fields("I") == (rid,)
    rows = Reader(reply.bytes())
    result = {}
    while rows.pos < len(rows.data):
        sid, = rows.fields("I")
        launch, name, plugin = rows.bytes(), rows.text(), rows.text()
        pin, viewers, writers, expiring, seconds, managed = rows.fields("BIIBIB")
        result[name] = (f"{sid} {launch.hex()}", viewers, writers)
    return result

def viewer(session, actions):
    p = start("n2t-alt-viewer", "--session", session, "--dump-frames", "/dev/stdout",
              "--script", "/dev/stdin", stdin=sp.PIPE, stdout=sp.PIPE, text=True)
    send(p, actions)
    return p

def send(p, actions):
    print(actions, file=p.stdin, flush=True)

def frame(p, expected):
    for line in p.stdout:
        f = json.loads(line)
        if expected in " ".join(f["text"]):
            return f
    raise AssertionError(expected)

def sdl():
    return start("n2t-sdl", "--session", "counter", "--width", "800", "--height", "480")

def pixels():
    return sp.check_output(["magick", "import", "-window", "root", "-crop", "160x140+0+90",
                            "-depth", "8", "rgb:-"])

def digit():
    data = pixels()
    if data.count(bytes.fromhex("101827")) > 10000 and data.count(bytes.fromhex("f5f7ff")) > 100:
        return data

def timeout(*_):
    raise TimeoutError("M6.2 timed out")

signal.signal(signal.SIGALRM, timeout)
signal.alarm(40)
with stack:
    host = start("./host", stdout=sp.PIPE)
    assert host.stdout.readline() == b"ready\n"
    rooms = Peer(connect("n2t.sock"), 8)
    monitor = Peer(connect("list"), 4096)
    rooms.send(0x101, pack("<I", 0) + blob(b"counter"))
    sid, = unpack("<I", rooms.expect(0x101)[:4])
    start("n2t-counter", "--session", str(sid), label)
    start("n2t-demo")
    until(lambda: "Gogh" in sessions() and sessions()["counter"][1] == 2)
    alt = viewer("counter", "wait-text " + label)
    first = frame(alt, label)
    assert first["text"][:2] == [label, "0"]
    print("PASS c  counter and demo", sessions(), first["text"][:2])

    Path("cli.lua").write_text('return {mappings={["desktop.overview"]="z"}}')
    start("n2t-commands", "--app", "counter", "--config", "cli.lua")
    until(lambda: "n2t-commands" in sessions())
    help_view = viewer("n2t-commands", "wait-frame\nkey 44 1 2\nkey 44 0 2\nkey 56 1 1\nwait-text Show commands")
    help_text = frame(help_view, "Show commands")["text"]
    assert "Ctrl+Space then ?" in help_text and "Ctrl+Space then z" in help_text, help_text
    print("PASS d  Ctrl+Space then ? rendered effective Overview binding z")

    start("n2t-alt-picker", "--control-socket", "preview", "--preview")
    until(lambda: "Alt Picker" in sessions())
    before = sessions()["counter"], snapshot()["counter"]
    pv = viewer("Alt Picker", "wait-text counter  (raw)\nkey 56\ntext counter\nkey 40\nwait-text Preview 800×480:")
    frame(pv, "counter  (raw)")
    preview = frame(pv, "Preview 800×480:")["text"]
    assert any("Preview 800×480: " + label + " 0" in t for t in preview), preview
    assert before == (sessions()["counter"], snapshot()["counter"])
    print("PASS e  picker preview 800×480, unchanged clients and leases", before)

    gui = sdl()
    until(lambda: sessions()["counter"][1] == 4)
    zero = until(digit)
    send(alt, "key 44\nkey 44 0\nwait-text 1")
    updated = frame(alt, label + " 1")
    assert updated["text"][:2] == [label, "1"], updated
    one = until(lambda: (d := digit()) and d != zero and d)
    assert sum(a != b for a,b in zip(zero, one)) > 500
    send(pv, "wait-text " + label + " 1")
    frame(pv, "Preview 800×480: " + label + " 1")
    print("PASS f  both viewers and live picker saw 0 -> 1")

    # Protocol 1.2 output. The tabs plugin owns layout and focus.
    out = object.__new__(Peer)
    out.sock, out.limit = connect("output"), 16777216
    caps = 8 | 16 | 32 | 262144
    out.send(1, pack("<4sHHQB", b"N2T0", 1, 2, caps, 2) + blob(b"output"))
    assert unpack("<4sHHQBI", out.expect(2))[3] == caps
    out.send(6, pack("<QI", caps, out.limit))
    out.expect(6)
    out.send(0x701, pack("<IIf", 800, 512, 1))
    out.send(3, bytes(8))
    while out.receive()[0] != 4:
        pass
    manager, ui = connect("manager"), connect("ui")
    fds = (manager.fileno(), ui.fileno())
    tabs = start("bash", "-c", 'exec n2t-tabs 3<&"$1" 4<&"$2" 5<>checkpoint', "tabs",
                 *map(str, fds), pass_fds=fds, stdin=sp.PIPE, stdout=sp.PIPE, text=True)
    manager.close()
    ui.close()
    assert tabs.stdout.readline().strip() == "ready"
    ids = snapshot()
    active = None
    for command, expected in [("open " + ids["counter"][0], label),
                              ("open " + ids["Gogh"][0], "Gogh   /   0"),
                              ("desktop.tab.1", label), ("desktop.tab.2", "Gogh   /   0"),
                              ("desktop.tab.1", label)]:
        send(tabs, command)
        assert tabs.stdout.readline().strip() == "ok", command
        while True:
            op, target, data = out.receive()
            if op == 0x708:
                layers = Reader(data[28:]).bytes()
                active = unpack("<II", layers[:8])[1] if len(layers) == 80 else None
            elif op == 0x204:
                out.send(0x205, data + pack("<I", 2), target)
            elif op == 0x201 and target == active:
                draw = Frame()
                draw.draw(data, None)
                if expected in draw.text:
                    break
    print("PASS g  n2t-tabs placed counter -> demo -> counter -> demo -> counter")
    stop(tabs)
    out.sock.close()
    stop(gui)
    until(lambda: pixels() != one)
    send(alt, "quit")
    assert alt.wait(3) == 0
    until(lambda: sessions()["counter"][1] == 2 and snapshot()["counter"][1] == 0)
    alt = viewer("counter", "wait-text " + label)
    recovered = frame(alt, label)
    assert recovered["text"][:2] == [label, "1"] and recovered["surface"] == first["surface"]
    gui = sdl()
    until(lambda: sessions()["counter"][1] == 4 and pixels() == one)
    assert gui.poll() is None
    send(alt, "key 45\nkey 45 0\nwait-text 0")
    frame(alt, label + " 0")
    until(lambda: pixels() == zero)
    print("PASS h  both viewers reconnected, same surface, value 1 and identical SDL digit, then 1 -> 0")
PY
if [[ $# != 0 ]]; then
    echo 'PASS packaged external demonstrations'
    exit 0
fi
cd "$repo"
core_sources > "$work/after"
cmp "$work/before" "$work/after"
echo 'M6.2 PASS 8/8, core sources unchanged'
