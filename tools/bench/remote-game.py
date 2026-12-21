"""Active writer control. See docs/remote-game-benchmark.md for the two-host setup."""
import argparse
from contextlib import ExitStack
import json
import math
import os
from pathlib import Path
import pwd
import re
import shutil
import signal
import subprocess as sp
import sys
import tempfile
import time


def stats(values):
    if not values:
        return None
    values = sorted(values)
    return {f"p{p}": round(values[math.ceil(p * len(values) / 100) - 1] / 1e6, 3)
            for p in (50, 95, 99, 100)}


def responses(raw):
    matched = {}
    for t, _, marker in raw["frame"]:
        matched.setdefault(marker, t)
    latency, missed = [], []
    for sent, marker, due in raw["key"]:
        if marker not in matched or matched[marker] > due + 1_000_000_000:
            missed.append(marker)
        elif matched[marker] < sent:
            raise ValueError("marker preceded its input")
        else:
            latency.append(matched[marker] - sent)
    return latency, missed


def frame_intervals(raw):
    (start, rx, tx), (end, rx2, tx2) = raw["bytes"]
    if end <= start or rx2 < rx or tx2 < tx:
        raise ValueError("invalid byte snapshots")
    times = [t for t, _, _ in raw["frame"] if start <= t < end]
    gaps = [b - a for a, b in zip(times, times[1:])]
    return times, gaps


def summarize(raw):
    (start, rx, tx), (end, rx2, tx2) = raw["bytes"]
    times, gaps = frame_intervals(raw)
    latency, missed = responses(raw)
    edges = [start, *times, end]
    longest = max(b - a for a, b in zip(edges, edges[1:]))
    seconds = (end - start) / 1e9
    return dict(seconds=seconds, distinct=len(times), fps=round(len(times) / seconds, 2),
                gap_ms=stats(gaps), longest_hold_ms=longest / 1e6,
                response_ms=stats(latency), matched=len(latency), missed=missed,
                injection_lag_ms=stats([t - due for t, _, due in raw["key"]]),
                down_mbps=round(8e-6 * (rx2 - rx) / seconds, 3),
                up_mbps=round(8e-6 * (tx2 - tx) / seconds, 3))


def aggregate(trials):
    failed = [i for i, trial in enumerate(trials, 1) if not trial["complete"]]
    # Keep missed-marker trials in the pool and separate runs without a full input window.
    measured = [trial for trial in trials if "summary" in trial]
    latency, gaps = [], []
    for trial in measured:
        matched, _ = responses(trial["raw"])
        latency.extend(matched)
        _, intervals = frame_intervals(trial["raw"])
        gaps.extend(intervals)
    fps = [trial["summary"]["fps"] for trial in measured]
    holds = [trial["summary"]["longest_hold_ms"] for trial in measured]
    summary = dict(failed_trials=failed, measured_trials=len(measured),
                   matched=len(latency), missed=sum(len(t["summary"]["missed"]) for t in measured),
                   unmeasured_inputs=20 * (len(trials) - len(measured)),
                   response_ms=stats(latency), gap_ms=stats(gaps), fps_min=min(fps, default=None),
                   fps_max=max(fps, default=None), longest_hold_ms=max(holds, default=None))
    return dict(complete=not failed, summary=summary, trials=trials)


def compare(lines, result):
    raw = result["raw"]
    missed = result["summary"]["missed"]
    if type(result["complete"]) is not bool:
        raise ValueError("expected boolean viewer complete")
    if not isinstance(missed, list) or any(type(k) is not int or not 1 <= k <= 20 for k in missed):
        raise ValueError("invalid viewer missed markers")
    for kind in ("key", "frame"):
        if not isinstance(raw[kind], list):
            raise ValueError(f"expected viewer {kind} list")
        for row in raw[kind]:
            if (not isinstance(row, list) or len(row) != 3
                    or any(type(n) is not int or n < 0 for n in row)
                    or (kind == "key" and not 1 <= row[1] <= 20)
                    or (kind == "frame" and (not 1 <= row[1] <= 65535 or row[2] > 20))):
                raise ValueError(f"invalid viewer {kind} row: {row}")

    game_keys = []
    polls, surfaces, frames = {}, {}, {}
    last_tick = last_surface = 0
    for line in lines:
        event, tick, marker, ns = line.split()
        tick, marker, ns = map(int, (tick, marker, ns))
        if not (last_surface < tick <= 65535 and tick >= last_tick and 0 <= marker <= 20 and ns >= 0):
            raise ValueError(f"invalid game record: {line.strip()}")
        last_tick = tick
        if event == "key" and marker:
            game_keys.append(marker)
            polls.setdefault(marker, tick)
        elif event == "surface":
            last_surface = tick
            surfaces[tick] = marker
        else:
            raise ValueError(f"unexpected game record: {line.strip()}")

    errors = []
    expected = list(range(1, 21))
    if [k for _, k, _ in raw["key"]] != expected:
        errors.append("expected viewer keys 1 through 20 in order")
    if game_keys != expected:
        errors.append(f"unexpected game keys: {game_keys}")
    missing = sorted(set(expected) - set(surfaces.values()))
    if missing:
        errors.append(f"no surface for markers {missing}")
    previous = 0
    for _, tick, marker in raw["frame"]:
        if tick <= previous:
            raise ValueError(f"out-of-order viewer tick {tick}")
        previous = tick
        frames[tick] = marker
        if surfaces.get(tick) != marker:
            errors.append(f"tick {tick}: surface {surfaces.get(tick)}, viewer {marker}")
    if not frames:
        errors.append("no viewer frames")

    details = [dict(marker=k, poll_tick=polls.get(k),
                    surface_ticks=[t for t, m in surfaces.items() if m == k],
                    viewer_ticks=[t for t, m in frames.items() if m == k])
               for k in missed]
    return dict(viewer_complete=result["complete"], viewer_ticks=len(frames),
                surface_ticks=len(surfaces), missed=details, errors=errors)


def self_test():
    raw = dict(bytes=[[0, 0, 0], [2_000_000_000, 250000, 0]],
               key=[[1, 1, 1], [2, 2, 2], [3, 3, 3]],
               frame=[[5, 1, 0], [25000001, 2, 1], [30000001, 3, 1],
                      [1200000000, 4, 3], [2000000000, 5, 3]])
    result = summarize(raw)
    assert result["missed"] == [2, 3] and result["response_ms"]["p95"] == 25
    assert result["fps"] == 2 and result["down_mbps"] == 1
    assert result["gap_ms"]["p100"] == 1170
    raw["frame"] = []
    assert summarize(raw)["longest_hold_ms"] == 2000

    keys = list(range(1, 21))
    lines = [row for k in keys for row in
             (f"key {k} {k} 900000000000", f"surface {k} {k} 900000000001")]
    raw["key"] = [[k, k, k] for k in keys]
    raw["frame"] = [[k + 10, k, k] for k in keys]
    viewer = dict(raw=raw, summary=summarize(raw), complete=True)
    slow = dict(raw, frame=[[k * 1_000_000 + 90_000_000, k, k] for k in keys[:-1]])
    failed = dict(raw=slow, summary=summarize(slow), complete=False)
    missing = dict(complete=False)
    pooled = aggregate([viewer, failed, missing])["summary"]
    assert pooled["failed_trials"] == [2, 3] and pooled["unmeasured_inputs"] == 20
    assert pooled["matched"] == 39 and pooled["missed"] == 1
    assert pooled["response_ms"]["p50"] == 0 and pooled["response_ms"]["p95"] == 108
    assert pooled["fps_min"] == 9.5 and pooled["fps_max"] == 10
    assert pooled["gap_ms"]["p95"] == pooled["gap_ms"]["p100"] == 1
    assert pooled["longest_hold_ms"] == viewer["summary"]["longest_hold_ms"]
    assert aggregate([missing])["summary"]["response_ms"] is None
    assert not compare(lines, viewer)["errors"]
    assert compare(lines[:1] + lines, viewer)["errors"]
    for invalid in (
        dict(viewer, complete="false"),
        dict(viewer, raw=dict(raw, frame=[[1, 21, None]])),
        dict(viewer, raw=dict(raw, frame=[[False, 1, 1]])),
        dict(viewer, raw=dict(raw, key=[[1, True, 1]] + raw["key"][1:])),
        dict(viewer, raw=dict(raw, key=[[1, 1]])),
        dict(viewer, summary=dict(missed={})),
        dict(viewer, summary=dict(missed=[False])),
    ):
        try:
            compare(lines, invalid)
        except ValueError:
            continue
        raise AssertionError("accepted malformed viewer data")

    raw["frame"] = raw["frame"][:18] + [[1_200_000_000, 20, 20]]
    viewer.update(summary=summarize(raw), complete=False)
    report = compare(lines, viewer)
    assert not report["errors"] and report["missed"] == [
        dict(marker=19, poll_tick=19, surface_ticks=[19], viewer_ticks=[]),
        dict(marker=20, poll_tick=20, surface_ticks=[20], viewer_ticks=[20])]
    assert compare(lines[1:], viewer)["errors"]
    assert compare(lines[:-1], viewer)["errors"] == [
        "no surface for markers [20]", "tick 20: surface None, viewer 20"]
    raw["frame"][-1][2] = 19
    assert compare(lines, viewer)["errors"] == ["tick 20: surface 20, viewer 19"]


def loopback(work):
    # Like native/visible.cpp, run an unprivileged inetd daemon without a listener.
    sshd = shutil.which("sshd", path="/usr/sbin:/usr/bin")
    if not sshd:
        sys.exit("loopback needs sshd")
    for key in ("host", "user"):
        sp.run(["ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-f", key], check=True)
    Path("known").write_text("fixture " + Path("host.pub").read_text())
    Path("daemon").write_text(f"""HostKey {work}/host
AuthorizedKeysFile {work}/user.pub
AllowUsers {pwd.getpwuid(os.getuid()).pw_name}
AuthenticationMethods publickey
LogLevel ERROR
UsePAM no
StrictModes no
DisableForwarding yes
PermitTTY no
PermitUserRC no
ForceCommand {work}/cli bridge --socket {work}/sock
""")
    Path("client").write_text(f"""ProxyCommand {sshd} -i -e -f {work}/daemon
IdentityFile {work}/user
UserKnownHostsFile {work}/known
GlobalKnownHostsFile none
IdentityAgent none
IdentitiesOnly yes
""")


def stop(proc):
    proc.terminate()
    try:
        proc.wait(timeout=3)
    except sp.TimeoutExpired:
        proc.kill()
        proc.wait()


def video(args, env, stack):
    binary = args.build / "game-video"
    build = Path(args.remote) if args.host else args.build
    if args.source == "n2t":
        driver = build / "remote-game.py" if args.host else Path(__file__).resolve()
        command = ["python3", driver, "video-host", "--build", build, "--encoder", args.encoder]
    else:
        command = [build / "game-video", "host", args.encoder]
        if args.source_socket:
            command.append(args.source_socket)
    if args.host:
        command = ["ssh", "-F", args.config, "-S", "none", "-T", "-oBatchMode=yes",
                   "-oStrictHostKeyChecking=yes", "-oUpdateHostKeys=no", "-oClearAllForwardings=yes",
                   "--", args.host, *command]
    host = sp.Popen(command, stdin=sp.PIPE, stdout=sp.PIPE)
    stack.callback(stop, host)
    viewer = sp.Popen([binary, "viewer", args.decoder], env=env, stdin=host.stdout, stdout=host.stdin)
    stack.callback(stop, viewer)
    host.stdout.close()
    host.stdin.close()
    timed_out = False
    try:
        viewer.wait(timeout=25)
        host.wait(timeout=3)
    except sp.TimeoutExpired:
        timed_out = True
        stop(viewer)
        stop(host)
    return report(args, viewer, timed_out, host_exit=host.returncode, encoder=args.encoder,
                  decoder=args.decoder, transport="ssh" if args.host else "pipe",
                  source="n2t" if args.source_socket else args.source)


def run(args, work, stack):
    source = Path(__file__).resolve().with_suffix(".c")
    stack.callback(os.chdir, Path.cwd())
    os.chdir(work)
    if not re.fullmatch(r"/[\w./-]+", work, re.ASCII) or len(work) > 85:
        sys.exit("use a short TMPDIR with simple path components")
    env = dict(PATH="/usr/bin:/bin:/usr/sbin", HOME=work, TMPDIR=work, XDG_RUNTIME_DIR=work,
               XDG_STATE_HOME=work, XDG_CONFIG_HOME=work, SDL_VIDEO_DRIVER="offscreen",
               SDL_RENDER_DRIVER="opengles2", EGL_PLATFORM="surfaceless",
               LIBGL_ALWAYS_SOFTWARE="1", LP_NUM_THREADS="2", N2T_GPU_LINK="0", N2T_SSH_AUTO="0")
    if args.mode == "video":
        if args.decoder == "vaapi":
            del env["LIBGL_ALWAYS_SOFTWARE"]
        return video(args, env, stack)
    size = ["--width", "1920", "--height", "1080"]
    cc = ["cc", "-O2", "-Wall", "-Wextra", source,
          *sp.check_output(["pkg-config", "--cflags", "--libs", "sdl3"], text=True).split()]

    def start(program, *options, ready):
        proc = sp.Popen([args.build / program, *options], env=env, stdin=sp.DEVNULL, stdout=sys.stderr)
        stack.callback(stop, proc)
        for _ in range(500):
            if proc.poll() is not None:
                break
            if Path(ready.format(proc.pid)).is_socket():
                return proc
            time.sleep(.01)
        sys.exit(f"{program} did not start")

    if args.mode != "viewer":
        sp.run([*cc, "-o", "game"], check=True, stdout=sys.stderr)
        Path("cli").symlink_to(args.build / "n2t")
        uri = "unix://" + work + "/sock"
        start("n2t-server", "--socket", work + "/sock", ready="sock")
        if args.game_trace:
            env["N2T_BENCH_GAME_TRACE"] = str(args.game_trace)
        bridge = start("n2t-wl", "--connect", uri, *size, "--", work + "/game",
                       ready="n2t-wl-{}")
        if args.mode == "video-host":
            # Only the adapter owns the bidirectional SSH stream.
            command = [args.build / "game-video", "host", args.encoder, work + "/sock"]
            sys.exit(sp.run(command, env=env, timeout=30).returncode)
        if args.mode == "host":
            print(work, flush=True)
            try:
                sys.exit(bridge.wait(timeout=180))
            except (sp.TimeoutExpired, KeyboardInterrupt):
                return
    if args.mode != "local":
        remote = args.remote or work
        if args.mode == "loopback":
            loopback(work)
        ssh = shutil.which("ssh", path="/usr/bin:/bin")
        if not ssh:
            sys.exit("ssh client missing")
        config = args.config or (work + "/client")
        Path("ssh").write_text(f'#!/bin/sh\nunset LD_PRELOAD\nexec {ssh} -F "$CONFIG" '
                               '-S none -oStrictHostKeyChecking=yes -oUpdateHostKeys=no '
                               '-oClearAllForwardings=yes "$@"\n')
        Path("ssh").chmod(0o700)
        env.update(PATH=work + ":" + env["PATH"], CONFIG=str(config))
        uri = f"ssh://{args.host or 'fixture'}/{remote}/cli bridge --socket {remote}/sock"
    sp.run([*cc, "-DPROBE", "-shared", "-fPIC", "-ldl", "-o", "probe.so"], check=True)
    timed_out = False
    with open("trace", "w") as out:
        gui = sp.Popen([args.build / "n2t-gui", "--connect", uri, "--session", "Wayland", *size],
                       env=dict(env, LD_PRELOAD=work + "/probe.so"), stdout=out, stdin=sp.DEVNULL)
        stack.callback(stop, gui)
        try:
            gui.wait(timeout=25)
        except sp.TimeoutExpired:
            timed_out = True
            stop(gui)
    return report(args, gui, timed_out)


def report(args, gui, timed_out, **details):
    raw = dict(frame=[], key=[], bytes=[])
    trace = Path("trace")
    for line in trace.read_text().splitlines() if trace.exists() else []:
        kind, *fields = line.split()
        raw[kind].append(list(map(int, fields)))
    result = dict(mode=args.mode, raw=raw, gui_exit=gui.returncode, timed_out=timed_out,
                  complete=False, **details)
    if len(raw["bytes"]) == 2 and len(raw["key"]) == 20:
        if [k for _, k, _ in raw["key"]] != list(range(1, 21)):
            raise ValueError("expected keys 1 through 20 in order")
        summary = summarize(raw)
        if args.mode == "local":
            summary["down_mbps"] = summary["up_mbps"] = None
        result.update(summary=summary, complete=not timed_out and gui.returncode == 0
                      and details.get("host_exit", 0) == 0 and not summary["missed"]
                      and summary["injection_lag_ms"]["p100"] < 250)
    if not result["complete"] and Path("n2t/n2t.log").exists():
        print(Path("n2t/n2t.log").read_text()[-1500:], file=sys.stderr)
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=["local", "loopback", "host", "viewer", "video",
                                         "video-host", "check", "compare"])
    parser.add_argument("--encoder", choices=["libx264", "h264_nvenc"])
    parser.add_argument("--decoder", choices=["software", "vaapi"])
    parser.add_argument("--repeat", type=int, help="run N fresh video trials and pool their results")
    source = parser.add_mutually_exclusive_group()
    source.add_argument("--source", choices=["synthetic", "n2t"], help="start a fresh video source")
    source.add_argument("--source-socket", help="attach to an existing fresh n2t host socket")
    parser.add_argument("--build", type=Path, default=Path("build"))
    parser.add_argument("--game-trace", type=Path, help="game log to read for compare or create for local, loopback or host")
    parser.add_argument("--config", type=Path)
    parser.add_argument("--host")
    parser.add_argument("--remote")
    parser.add_argument("--viewer-json", type=Path)
    args = parser.parse_args()
    if args.repeat is not None and (args.mode != "video" or args.repeat < 1):
        parser.error("--repeat requires video mode and a positive trial count")
    if args.source_socket is not None:
        if args.mode != "video" or not re.fullmatch(r"/[a-zA-Z0-9_./-]+", args.source_socket):
            parser.error("--source-socket requires video mode and a simple absolute path")
        if args.repeat and args.repeat > 1:
            parser.error("start a fresh n2t source for each video trial")
    if args.mode in ("video", "video-host"):
        args.encoder = args.encoder or "libx264"
    elif args.encoder:
        parser.error("--encoder requires video or video-host mode")
    if args.mode == "video":
        args.source = args.source or "synthetic"
        args.decoder = args.decoder or "software"
    elif args.decoder or args.source:
        parser.error("--source and --decoder require video mode")
    if args.mode == "compare":
        if not args.game_trace or not args.viewer_json:
            parser.error("compare needs --game-trace FILE --viewer-json FILE")
        try:
            with args.game_trace.open() as lines:
                report = compare(lines, json.loads(args.viewer_json.read_text()))
        except (OSError, ValueError, KeyError, TypeError) as error:
            parser.error(f"cannot compare traces: {error}")
        print(json.dumps(report))
        sys.exit(0 if report["viewer_complete"] and not report["errors"] and not report["missed"] else 1)
    if args.viewer_json:
        parser.error("--viewer-json requires compare")
    if args.game_trace:
        if args.mode in ("check", "viewer", "video"):
            parser.error("--game-trace requires local, loopback or host")
        args.game_trace = args.game_trace.absolute()
        if args.game_trace.exists():
            parser.error("--game-trace needs a new file")
    if args.mode == "check":
        self_test()
        sys.exit()
    args.build = args.build.resolve()
    if args.mode == "viewer" or (args.mode == "video" and args.host):
        if not (args.config and re.fullmatch(r"[a-zA-Z0-9][a-zA-Z0-9._-]*", args.host or "")
                and re.fullmatch(r"/[a-zA-Z0-9_./-]+", args.remote or "")):
            parser.error("SSH needs --config FILE --host ALIAS --remote /absolute/path")
        args.config = args.config.resolve()
    elif args.host or args.config or args.remote:
        parser.error("SSH options require viewer or video with --host")
    if args.mode == "video-host":
        # Unwind the server and bridge if the local viewer or SSH session closes.
        for sig in (signal.SIGTERM, signal.SIGHUP):
            signal.signal(sig, lambda signum, frame: sys.exit(128 + signum))
    count = args.repeat or 1
    trials = []
    for i in range(count):
        if count > 1:
            print(f"Trial {i + 1}/{count}", file=sys.stderr)
        try:
            with tempfile.TemporaryDirectory() as work, ExitStack() as stack:
                trial = run(args, work, stack)
        except (OSError, KeyError, ValueError) as error:
            if count == 1:
                raise
            trial = dict(mode=args.mode, complete=False, error=str(error))
        if trial is None:  # Host mode has no viewer trace.
            sys.exit()
        trials.append(trial)
    result = aggregate(trials) if count > 1 else trials[0]
    print(json.dumps(result))
    sys.exit(0 if result["complete"] else 1)
