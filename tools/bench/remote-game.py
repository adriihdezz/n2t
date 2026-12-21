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


def summarize(raw):
    (start, rx, tx), (end, rx2, tx2) = raw["bytes"]
    times = [t for t, _, _ in raw["frame"] if start <= t < end]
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
    gaps = [b - a for a, b in zip(times, times[1:])]
    edges = [start, *times, end]
    longest = max(b - a for a, b in zip(edges, edges[1:]))
    seconds = (end - start) / 1e9
    return dict(seconds=seconds, distinct=len(times), fps=round(len(times) / seconds, 2),
                gap_ms=stats(gaps), longest_hold_ms=longest / 1e6,
                response_ms=stats(latency), matched=len(latency), missed=missed,
                injection_lag_ms=stats([t - due for t, _, due in raw["key"]]),
                down_mbps=round(8e-6 * (rx2 - rx) / seconds, 3),
                up_mbps=round(8e-6 * (tx2 - tx) / seconds, 3))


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
    size = ["--width", "1920", "--height", "1080"]
    cc = ["cc", "-O2", "-Wall", "-Wextra", source,
          *sp.check_output(["pkg-config", "--cflags", "--libs", "sdl3"], text=True).split()]

    def start(program, *options, ready):
        proc = sp.Popen([args.build / program, *options], env=env, stdout=sys.stderr)
        stack.callback(stop, proc)
        for _ in range(500):
            if proc.poll() is not None:
                break
            if Path(ready.format(proc.pid)).is_socket():
                return proc
            time.sleep(.01)
        sys.exit(f"{program} did not start")

    if args.mode != "viewer":
        sp.run([*cc, "-o", "game"], check=True)
        Path("cli").symlink_to(args.build / "n2t")
        uri = "unix://" + work + "/sock"
        start("n2t-server", "--socket", work + "/sock", ready="sock")
        if args.game_trace:
            env["N2T_BENCH_GAME_TRACE"] = str(args.game_trace)
        bridge = start("n2t-wl", "--connect", uri, *size, "--", work + "/game",
                       ready="n2t-wl-{}")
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
    raw = dict(frame=[], key=[], bytes=[])
    for line in Path("trace").read_text().splitlines():
        kind, *fields = line.split()
        raw[kind].append(list(map(int, fields)))
    result = dict(mode=args.mode, raw=raw, gui_exit=gui.returncode, timed_out=timed_out, complete=False)
    if len(raw["bytes"]) == 2 and len(raw["key"]) == 20:
        summary = summarize(raw)
        if args.mode == "local":
            summary["down_mbps"] = summary["up_mbps"] = None
        result.update(summary=summary, complete=not timed_out and gui.returncode == 0
                      and not summary["missed"] and summary["injection_lag_ms"]["p100"] < 250)
    print(json.dumps(result))
    if not result["complete"]:
        if Path("n2t/n2t.log").exists():
            print(Path("n2t/n2t.log").read_text()[-1500:], file=sys.stderr)
        sys.exit(1)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=["local", "loopback", "host", "viewer", "check"])
    parser.add_argument("--build", type=Path, default=Path("build"))
    parser.add_argument("--game-trace", type=Path, help="new game poll and surface log for local, loopback or host")
    parser.add_argument("--config", type=Path)
    parser.add_argument("--host")
    parser.add_argument("--remote")
    args = parser.parse_args()
    if args.game_trace:
        if args.mode in ("check", "viewer"):
            parser.error("--game-trace requires local, loopback or host")
        args.game_trace = args.game_trace.absolute()
        if args.game_trace.exists():
            parser.error("--game-trace needs a new file")
    if args.mode == "check":
        self_test()
        sys.exit()
    args.build = args.build.resolve()
    if args.mode == "viewer":
        if not (args.config and re.fullmatch(r"[a-zA-Z0-9][a-zA-Z0-9._-]*", args.host or "")
                and re.fullmatch(r"/[a-zA-Z0-9_./-]+", args.remote or "")):
            parser.error("viewer needs --config FILE --host ALIAS --remote /absolute/path")
        args.config = args.config.resolve()
    elif args.host or args.config or args.remote:
        parser.error("SSH options are only for viewer")
    with tempfile.TemporaryDirectory() as work, ExitStack() as stack:
        run(args, work, stack)
