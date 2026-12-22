# Linux endurance history

**Use the [stabilization checklist](stabilization.md) for all new runs.**
The limit is 30 minutes including recovery and cleanup. The commands below
document the original eight-hour jobs and exceed that limit.

The [baseline results](#baseline-results) failed strict verification.
Later [instrumentation and leak checks](#instrumentation-and-leak-checks)
could not recover missing evidence. The subsequent long run was cancelled.

## Historical procedure

Use a fresh private checkout with Ghostty in `build/ghostty-vt`, DMA-BUF support,
Mesa Intel GLES, SDL3, Xvfb, XTest headers, Neovim, Python 3.9+ and a systemd user
manager with cgroup v2. Keep the user manager alive and the checkout unchanged
through cleanup. Use Bash at the repository root. These two endurance jobs run
independently. Do not start a second pair over existing evidence.

### Prepare private copies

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

### Launch and observe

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

### Time accounting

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

### First progress check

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

### Initial observation on 21 December 2026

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

## Baseline results

On 21 December 2026 both workloads met the eight-hour target on `169ffcb` using the
[isolated endurance procedure](#historical-procedure). Both runners reported PASS before the [strict review](recovery-review.md).
The terminal service failed during cleanup after its PASS. No additional rounds
or reconnects were run. The feature freeze remains in place.

| Workload | CET start to pre-recovery stamp | Active seconds | Completed |
| --- | --- | ---: | ---: |
| Xvfb direct terminal | 11:16:39–19:19:19 | 28,960.148 | 1,000/1,000 reconnects |
| Intel i915 offscreen, 1920 × 1080 | 11:16:24–19:17:19 | 28,854.951 | 96/96 rounds |

Times are differences between harness monotonic stamps, including setup,
scheduled dwells and loop overhead. Each workload alone scheduled 28,800 seconds
of dwell (1,000 × 28.8 s or 96 × 300 s). The final spectator and fault checks,
cleanup, earlier abandoned runs and failed Neovim launch are excluded.
No external pause was recorded. The boot-minus-monotonic change was below
1 ms in both sample streams. No cgroup was sampled frozen. The only stopped
process sampled during endurance was the intentionally stopped terminal reader.

### Terminal

Every reconnect delivered one immediate Return press and release. The application
log contained exactly 0 through 1,000 in order. Neovim checked its PID, modified
flag and unsaved line on each update. All 1,000 writer pixels matched. Six steps
had two X11 focus-out/in pairs, each still producing one edit. The longest
interval between sampled edit changes was 30.09 s.

The same read-only viewer was stopped in all 2,885 samples. After the last
writer exited, the original spectator window showed the final expected pixel
(`#58ff00`) within the 90 ms between harness stamps. This checks one pixel.
Its color repeats every 256 edits, so it cannot uniquely identify the spectator's
buffer revision.

**Cleanup failure.** The harness printed PASS, then its exit trap tried to remove
the read-only Neovim AppImage mount under the private temporary directory.
The FUSE endpoint disconnected and the service exited with status 1. After
confirming the test processes were gone, the disconnected mount was unmounted
and the remaining test files removed. The application log and service output
were preserved privately. A clean terminal service exit remains unverified.

### Intel frame progression and recovery

The viewer recorded 14 initial changing markers, then 96 gaps of 300.090–300.732 s
matching the scheduled holds. Each resume delivered 16–26 changes before the
next pause, reaching 2,066 changes at the final paused image. The largest other
gap was 29.75 ms. The GPU link stayed at one activation and all endurance samples
showed zero bridge captures.

The round log reached 2,062 changes at the last completion check. Each round
added 13–22 by that check, above the required 12. Rendering continued until
the hold took effect. In 47 rounds the separate last-line read was one entry
ahead of the line count. The preserved viewer stream confirmed every pair and
the four final changes before the paused image.

The joining spectator received no frame during the one-second bridge stop.
After an injected read failure its first marker matched the paused viewer
(blue 20, red 0). It recorded 14 changes including that first image. Injected
texture allocation, import and release failures each produced raster motion
and GPU reactivation. The pending callback fired exactly once after resume.
Including these checks, the harness logged four activations and 119 bridge
capture calls. No unexpected playback or reconnect regression was observed.

### Resources and coverage

The [sampler](../tools/bench/endurance-monitor.py) recorded 2,885 terminal and
2,873 GPU observations before the recovery checks. Sampling began 90 and 105 s
after launch respectively and ended within 8 s of each pre-recovery stamp.
The largest sample gap was 10.042 s. There were no in-run sampling errors.
Each service produced one missing-cgroup record after exit. The table excludes
teardown and the separate GPU fault phase. Each row follows one persistent PID.

| Process | RSS first → last (KiB) | RSS range (KiB) | Change (KiB) | Open descriptors |
| --- | ---: | ---: | ---: | ---: |
| Terminal server | 3,548 → 3,396 | 3,272–3,560 | −152 | 13–14 |
| Terminal plugin | 5,788 → 4,440 | 4,100–5,792 | −1,348 | 10 |
| Stopped reader | 20,668 → 11,956 | 11,956–20,684 | −8,712 | 14 |
| Neovim UI | 9,600 → 4,512 | 4,512–9,648 | −5,088 | 22 |
| Neovim editor | 12,028 → 8,924 | 6,496–13,716 | −3,104 | 16 |
| Neovim AppImage helper | 15,636 → 10,264 | 9,780–15,672 | −5,372 | 6 |
| Xvfb | 37,052 → 30,432 | 29,272–37,392 | −6,620 | 9–12 |
| GPU server | 11,484 → 3,124 | 3,124–11,484 | −8,360 | 14 |
| Wayland bridge | 52,164 → 41,572 | 41,572–55,984 | −10,592 | 39 → 36 |
| GPU viewer | 71,344 → 51,444 | 51,444–73,284 | −19,900 | 17 |
| Marker app | 71,624 → 56,372 | 56,372–71,652 | −15,252 | 14 |

No sustained descriptor growth appeared. The bridge settled at 36 after the
first hold. Across 997 sampled replacement writer PIDs, median RSS was 19,144
and 19,176 KiB in the first and last 300 observations respectively. Writers
had 9–14 descriptors, usually 14.

Bridge and viewer RSS rose by 3,820 and 1,940 KiB early, plateaued for hours
and later fell. The editor grew to 13,716 KiB and rose again from 6,496 to
8,924 KiB as edits accumulated. At 19:12 the bridge and viewer reported
14,264 and 21,728 KiB in swap. Falling RSS cannot establish leak freedom.
The single recovery-phase sample caught the GPU server at 19,448 KiB and the
bridge at 63,100 KiB. The run ended before any subsequent trend could be measured.

Sampling can miss brief stops and peaks. These tests cover direct Xvfb viewers
and repeated Intel idle/resume with two marker pixels. Continuous rendering,
full-image integrity, managed switching, physical presentation, other GPUs
and GPU memory use remain outside this run.

## Instrumentation and leak checks

The [baseline results](#baseline-results) and [strict review](recovery-review.md)
stand. The two undated observer failures cannot be reclassified retrospectively.
No new eight-hour result is claimed. Keep the freeze.

### Cgroup evidence

The old event watch failed twice with ENODEV on seek. Separately, the periodic
sampler reported two missing cgroup paths after exit. An empty event file was
also interpreted as unfrozen. The [sampler](../tools/bench/endurance-monitor.py)
now validates both event fields and shares its seek and read logic with the
private event watch. ENODEV and ENOENT on cgroup files produce a timestamped
`cgroup_errno` record. Keep the record. Require the same invocation's successful
systemd exit and compare the record's monotonic clock to
`ExecMainExitTimestampMonotonic / 1000000`. Removal before exit or without
exit evidence remains unexplained. A missing application file, malformed event
or permission failure remains an error. Brief pauses between observations can
still escape detection.

Run `python3 tools/bench/test-endurance-monitor.py` from the repository root.
The fixtures include failed seek and read, missing files, frozen and empty
events, denied access, edits and GPU frames. The private strict checker also
rejected early observer and sampler loss, duplicate focus transitions, missing
trace evidence, failed cleanup and insufficient active time. Its short and
full synthetic successes do not count as workload runs.

### LeakSanitizer

Using Linux Bubblewrap with private PID, network, home, runtime and temporary
directories, a private procfs, no GPU devices or desktop sockets, dummy SDL
and software rendering, the first Wayland test failed its child-exit assertion.
LeakSanitizer reported 768 bytes in eight allocations from the small test
client. It left proxies alive on disconnect. The fixture now destroys its
long-lived client proxies locally, including after expected protocol errors.

On the 4552119 source with that fixture fix, all four tests below exited
zero with no sanitizer reports. They also passed on a private copy of the
combined source tree `5b2af6b141050ad6ad994f5d2cbfdf2b63363c66` with the
same cleanup including the gesture proxy. The commands below assume the
isolated environment above, Ghostty mounted at /vt and a fresh build directory.

```bash
set -eu
mkdir -p build/asan
ln -s /vt build/asan/ghostty-vt
make -j2 BUILD_DIR=build/asan TEST_DIR=build/asan GHOSTTY=/vt \
  CFLAGS="-g1 -O1 -fsanitize=address,undefined -fno-omit-frame-pointer" \
  build/asan/test_{server_pressure,gui,term,wl}
export ASAN_OPTIONS=detect_leaks=1:halt_on_error=1:verify_asan_link_order=0
export LSAN_OPTIONS=exitcode=23:log_threads=1
export UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1
build/asan/test_server_pressure
build/asan/test_gui
build/asan/test_term build/asan/n2t-term
build/asan/test_wl
```

The capture probe uses LD_PRELOAD, so ASan link order verification was disabled.
No leak suppressions were used. The runs used per-test log paths to retain
child diagnostics. They cover normal sanitizer exits in these tests only.
Signal termination and immediate exits may skip leak checks. DMA-BUF suspension
was skipped under SHM. These checks exclude the full CLI suite, physical GPU
memory and long-term growth.
