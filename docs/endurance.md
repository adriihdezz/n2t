# Eight-hour Linux endurance procedure

Use a fresh private checkout with Ghostty in `build/ghostty-vt`, DMA-BUF support,
Mesa Intel GLES, SDL3, Xvfb, XTest headers, Neovim, Python 3.9+ and a systemd user
manager with cgroup v2. Keep the user manager alive and the checkout unchanged
through cleanup. Use Bash at the repository root. These two endurance jobs run
independently. Do not start a second pair over existing evidence.

## Prepare private copies

The following edits target the smoke scripts at `169ffcb`. Each replacement checks
its anchor so changes to the smoke tests require review. The copies retain the
original assertions, temporary sockets, Xvfb and offscreen isolation, and cleanup.

Use a native Neovim executable. If `nvim` is an AppImage, set
`NVIM_APPIMAGE` to its absolute path before running this block. Extract it
outside the disposable work directory so no FUSE mount can survive teardown.

```bash
set -eu
umask 077
make -j2 build/n2t-server build/n2t-term build/n2t-gui build/n2t-wl build/probe-wl.so
E=$PWD/build/endurance
mkdir "$E"
if [[ -n ${NVIM_APPIMAGE:-} ]]; then
    (cd "$E" && "$NVIM_APPIMAGE" --appimage-extract >extract.log)
    test -x "$E/squashfs-root/usr/bin/nvim"
    export PATH="$E/squashfs-root/usr/bin:$PATH"
fi
python3 - <<'PY'
from pathlib import Path
import shlex, shutil

def replace(old, new):
    global script
    assert script.count(old) == 1, old
    script = script.replace(old, new)

for job, test in [('terminal', 'refocus'), ('gpu', 'gpu')]:
    script = Path(f'tools/bench/smoke-{test}.sh').read_text()
    replace('work=$(mktemp -d)', '''work=$(mktemp -d)
echo "work=$work"
stamp() { date -Is; python3 -c "import time; print('monotonic_s=',time.monotonic())"; }
stamp''')
    if job == 'terminal':
        nvim = Path(shutil.which('nvim')).absolute()
        replace('exec nvim ', 'exec ' + shlex.quote(str(nvim)) + ' ')
        replace('    kill "$writer"', '    sleep 28.8\n    kill "$writer"')
        replace('done\nkill -CONT "$reader"', 'done\nstamp\nkill -CONT "$reader"')
    else:
        replace('gpu_frames 0\ntouch hold\nsleep .3', '''gpu_frames 0
for round in {1..96}; do
    touch hold
    stamp
    echo "round=$round activations=$(activations) frames=$(wc -l <viewer)"
    sleep 300
    unlink hold
    gpu_frames 0
    [[ $(activations) == 1 ]]
    echo "completed=$round frames=$(wc -l <viewer) last=$(tail -1 viewer)"
done
touch hold
sleep .3
stamp''')
    replace('echo "PASS ', 'stamp\necho "PASS ')
    Path(f'build/endurance/{job}.sh').write_text(script)
PY
bash -n "$E/terminal.sh"
bash -n "$E/gpu.sh"
```

## Launch and observe

Run in the same shell. The sampler needs both live services. Confirm the bridge,
viewer and marker have i915 descriptors in `/proc/PID/fdinfo`. The Mesa vendor
selection alone does not identify a device.

```bash
prefix=n2t-endurance-$$
echo "$prefix" >"$E/prefix"
run_job() {
    local role=$1 log=$2
    shift 2
    systemd-run --user --unit="$prefix-$role" --working-directory="$PWD" \
        -p Type=exec -p UMask=0077 -p LimitFSIZE=33554432 -p LimitCORE=0 \
        -p "StandardOutput=append:$E/$log" -p StandardError=inherit "$@"
}
for job in terminal gpu; do
    run_job "$job" "$job.log" /usr/bin/env -i PATH=/usr/bin:/bin LANG=C.UTF-8 \
        HOME="$E" TMPDIR=/tmp __EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json \
        /usr/bin/bash "$E/$job.sh" build 1000
done
sleep 2
systemctl --user is-active "$prefix-terminal"
systemctl --user is-active "$prefix-gpu"
run_job monitor samples.jsonl /usr/bin/python3 tools/bench/endurance-monitor.py "$prefix"
tail -n 10 "$E"/{terminal,gpu}.log
```

Review `samples.jsonl` every time progress is in doubt. Each ten-second sample
maps PID to name, Linux state, RSS in KiB and open descriptor count. Compare
persistent PIDs at like phases after warmup and at the end. Report ranges,
net growth and sustained increases. Treat replacement writers separately.
Missing samples or errors during a run are coverage gaps. Temporary work files
disappear at exit. Keep all raw logs private.

- Expect an edit about every 29 seconds. Entries include the initial zero.
  Check every step from 1 through 1,000 for exactly one focus-out, one
  focus-in, one Return press and release, matching app count and
  expected RGB. The read-only viewer stays stopped (`T`) until the last writer
  exits. Require the final PASS for catch-up to the expected color in that window.
  Also require service exit status zero after cleanup, with the logged work
  directory gone and no remaining mounts beneath it.
- Expect a constant marker during each 300-second hold. Require 96 consecutive
  `completed=` lines, each with at least 12 additional changing frames, and
  one activation throughout the rounds. The final PASS also requires paused
  spectator repair, fallback, reactivation and the callback check. This measures
  repeated idle/resume, not eight hours of continuous rendering.
- Investigate unchanged counts beyond 60 seconds for edits or 330 seconds for
  frames. Check the service status and log before classifying a stall. Do not
  credit a round merely because it started.

## Time accounting

Subtract the first harness `monotonic_s` from the stamp just before spectator
checks. Require at least 28,800 seconds per job **and** all counts and assertions.
Linux CLOCK_MONOTONIC and relative sleep exclude suspend. Growth in
`boot - mono` between samples measures suspend separately. Never deduct it twice.
The scheduled 1,000 × 28.8 s writer dwells and 96 × 300 s marker holds count
while the sessions are live. Ignore wall-clock jumps and ps elapsed time.

A stopped job still accrues monotonic time. Record monotonic boundaries of any
external pause and subtract the union of those intervals per job. Check `frozen`
and unexpected stopped tasks against those records. Without exact boundaries,
exclude from the last known running sample through the next known running
sample and report uncertainty. Sampling can miss short stops. Never add prior
abandoned runs, unexplained outages or post-test monitoring to the total.
If coverage falls short, report the deficit.

## First progress check

Run during the first hold after at least one more reconnect since sampling
started. This checks both sample streams and the expected stopped spectator.
Use the harness logs for final counts because sampling can miss the last step.

```bash
python3 - <<'PY'
import json
from pathlib import Path

rows = [json.loads(line) for line in Path('build/endurance/samples.jsonl').read_text().splitlines()]
for job in ('terminal', 'gpu'):
    samples = [r for r in rows if r['job'] == job]
    assert len(samples) >= 2
    assert all('error' not in r and not r['frozen'] for r in samples)
    assert all(0 < b['mono'] - a['mono'] < 20 for a, b in zip(samples, samples[1:]))
    first, last = samples[0], samples[-1]
    awake = last['mono'] - first['mono']
    print(job, 'sampled awake seconds', awake, 'suspended seconds', round(last['boot'] - first['boot'] - awake, 3))
    if job == 'terminal':
        assert int(last['edit']) > int(first['edit'])
        assert all(r['entries'] == int(r['edit']) + 1 for r in samples)
        assert any(p[:2] == ['n2t-gui', 'T'] for p in last['processes'].values())
    else:
        assert last['hold'] and last['frames'] >= 12 and last['last'].startswith('frame ')
    for pid, (name, state, rss, fds) in last['processes'].items():
        if pid in first['processes']:
            print(pid, name, state, 'KiB/FDs', first['processes'][pid][2:], '->', [rss, fds])
PY
```

## Initial observation on 21 December 2026

Both jobs started fresh on `169ffcb`. The first terminal launch exited with
child status 127 before any edits. Resolving Neovim before entering the clean
environment fixed startup. No earlier partial run or failed launch counts.

By 11:19:38 CET the terminal (11:16:39 start) had verified seven reconnects,
each with the expected edit and pixel. The Intel job (11:16:24 start) was in
its first hold with 14 changing frames, one activation and zero bridge captures.
The bridge, viewer and marker all had i915 descriptors on 0000:00:02.0.

Independent sampling began about 90 seconds into the terminal run and 105
seconds into the GPU run. The first 80 sampled seconds showed no suspend or
frozen group. The stopped reader was intentional. Terminal server and plugin
RSS held at 3,548 and 5,788 KiB with 14 and 10 descriptors. GPU bridge RSS
rose from 52,164 to 55,984 KiB and viewer RSS from 71,344 to 73,284 KiB.
Their descriptor counts stayed at 39 and 17. Compare later holds before
drawing conclusions about growth. No GPU round, final spectator check or
eight-hour result was established at this checkpoint.
