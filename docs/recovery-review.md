# Recovery review, 21 December 2026

For current priorities and run limits, follow the [stabilization checklist](stabilization.md).

**Keep the freeze.** Final integration `f1be0ac` contains all four queue
tips. The [baseline workloads](endurance.md#baseline-results) completed, but the
strict endurance check failed. The integrated revision has no eight-hour run.

## Final integration

The four worktrees were clean. The managed recovery branch already
contained frame integrity (`cc895eb`) and GPU faults (`e6d2b86`).
Merging the endurance branch (`773dc32`) into `16deb2a` added only the
monitor and two reports. No further conflict resolution was needed.

At `f1be0ac` the native CLI and 29 executables passed once normally
and once under ASan and UBSan with leak detection disabled. The
instrumented build warned about potentially uninitialized `rc` in
unchanged `plugins/x11/main.c:424`. Generator checks passed. Under Xvfb,
32 direct reconnects with extracted Neovim and all five read-only cases
passed. Synthetic monitor checks covered a missing log, terminal edits,
frame sampling and frozen state.

Intel and NVIDIA each passed the locked offscreen checks for managed
default, forced raster, software rendering and GPU faults. Each fault
run recorded six activations and matched full images on repair, partial
updates, retry and resume. Managed import failure and lost release
preserved the application PID, draft, first Return and spectator catch-up
on both devices. Three injected NVIDIA-to-Mesa rejections retained raster
motion. With GPU devices hidden, default and forced raster produced 97
and 96 changing frames respectively.

The original checkout had 49 modified and 14 untracked files at review.
A read-only three-way check found conflicts in the renderer's waiting and
statistics paths (`gui/n2t_gui_render.c`), desktop pinch, scroll and Return
state (`server/n2t_server.c`), and focus and scroll tests (`tests/test_gui.c`).
The earlier 25-file scratch verification below does not cover this newer
checkout. Its local edits remain separate.

## Integrated offscreen checks

The early integration at `97a48f8` combined managed writer recovery
(`e5cfbff`), frame integrity (`cc895eb`) and additional GPU faults
(`e6d2b86`). The reruns below include the startup fix at `b7da55d`.

Build the [GPU smoke prerequisites](../tools/bench/smoke-gpu.sh) including
`build/probe-wl.so` from the merged capture probe. Stage the plugins listed in
[smoke-managed-recovery.sh](../tools/bench/smoke-managed-recovery.sh).
Run from the repository root with `GPU_LOCK` pointing to the shared lock.

```bash
set -e
for round in 1 2; do
    for vendor in 50_mesa 10_nvidia; do
        export __EGL_VENDOR_LIBRARY_FILENAMES="/usr/share/glvnd/egl_vendor.d/$vendor.json"
        flock -x "$GPU_LOCK" bash tools/bench/smoke-gpu.sh
        flock -x "$GPU_LOCK" bash tools/bench/smoke-managed-recovery.sh
        if (( round == 1 )); then
            flock -x "$GPU_LOCK" bash tools/bench/smoke-gpu-default.sh
        fi
    done
done
```

| Offscreen EGL | Fault smoke | GPU activations per run | Resumed frame IDs |
| --- | --- | --- | --- |
| Intel | 2/2 | 6 | 439, 452 |
| NVIDIA | 2/2 | 6 | 504, 475 |

Each run stalled the bridge for one second after GPU revocation and failed
one read. Writer and spectator matched all 2,073,600 content pixels on
repair, subsurface addition, inset change and removal. One viewer rejected
the first partial upload and recovered before the next change.

Allocation failure, import rejection, release send failure, simulated
context loss and a dropped release each required raster motion, an F4
response and GPU reactivation. The upper band stores the frame counter in
blue and seven bits of green, leaving red for input. On resume all four
full images matched the independently counted Wayland buffer submissions
after at least one blue wrap. Red was 255 after five toggles. The pending
callback fired once on resume. Both vendors also passed managed default,
forced raster and software delivery once each.

At `97a48f8` the [hybrid smoke](../tools/bench/smoke-hybrid.sh) recovered
raster motion after three injected NVIDIA-to-Mesa rejections. Private
copies of the integrity probe modified RGBA readback immediately before
comparison. Both vendors rejected all nine controls at the injected pixel.
These covered a blank image, a stale lower half, a stale full image, mixed
input color and one-bit bottom-right damage on repair, then a changed
subsurface corner on upload retry, an inset pixel, an untouched pixel and
a green-bit error at the bottom right on resume. This checks detection
without damaging driver textures.

## Managed desktop recovery

| Offscreen EGL | Import rejection | Lost release acknowledgement |
| --- | --- | --- |
| Intel | 2/2 | 2/2 |
| NVIDIA | 2/2 | 2/2 |

The independent review found a lost Return with slow initialization and
a delayed tab manager. Delaying SDL window creation by 1.1 seconds alone
reproduced it on Intel. At `b7da55d` the writer started its one-second wait after
the handshake and renderer setup. The managed probe includes this delay
on every writer. A separate Intel attach also passed with a 350 ms delay
before launching the tab manager.

A scene carries no explicit keyboard target. The server starts at epoch 1.
The local writer can show early with layers at epoch 2. Later epochs can
also signal focus removal, so a writer first seeing such a scene waits
until the deadline even if a replacement target is ready. The GUI callback
test reproduced early exposure at epoch 3 and passed after the change.
The GUI suite and ten direct Xvfb reconnects passed.

Each session kept the same application PID and in-memory line count through
both faults. Sampled pixels changed during raster fallback and the GPU link
reactivated. After each fault a read-only viewer joined and was stopped
across a writer reconnect. Return at SDL window show advanced the count
from 1 to 2, then 2 to 3. The spectator caught up each time.

The spectator joins **after** GPU recovery because a second viewer revokes
the link. This exercises sequential faults and reconnects. The fault runs
did not cover physical keyboard delivery, switching tabs or full managed
images.

### Delayed keyboard focus

At `813ef5c` Intel reproduced the lost first Return with the manager
delayed 1.25 seconds, as in the earlier 1.3 second run. Frames kept
changing with zero lines. Local managed writers now allow two seconds
after startup for the manager to assign focus. Direct viewers retain
one second. Neither deadline resets on scene changes. The GUI test
covers expiry after focus removal and replacement. The server test
switches keyboard surfaces and rejects a Return from the prior epoch.

At `63aef7a` a 1.25 second delay passed, but a 2.40 second delay
reproduced the loss. The server rejected the press and release before
the first layout selected a keyboard target. The [managed smoke](../tools/bench/smoke-managed-recovery.sh)
now delays the private tab manager by 2.40 seconds alongside the 1.1 second
writer delay. With the server change, Intel and NVIDIA each passed both
faults, all three immediate Returns and both spectator catch-ups.

The window deadlines are unchanged. During the initial epoch the server
can retain one unmodified Return for up to one second from the press.
The writer's validated bootstrap lease must already identify a root.
Only the original manager's first focus assignment to that exact creation
generation can receive the tap. The server checks native focus, writer
rights and visibility again and sends a balanced press and release.
It discards the tap on conflicting keyboard input, blur, replacement,
disconnect or expiry. It never transfers the tap to another connection.

The [server pressure test](../tests/test_server_pressure.c) checks the
key pair, stale epoch, conflicting input, generation, manager, expiry and
disconnect. An offscreen software run with a 3.60 second manager delay
discarded the expired Return. Disconnecting another writer before focus
and attaching with a 1.25 second delay produced only the fresh Return.

At `35bebdc` a private software offscreen probe counted every key-down
in the same application across attaches. With 1.1 seconds of viewer
initialization delay, manager delays of 1.25, 2.40 and 2.75 seconds each
produced exactly one Return. A 3.60 second delay produced none. At 2.40
seconds a conflicting letter after Return, loss and regain of native
focus, and an attach without input each produced zero keys. Two early
Returns produced one tap. Disconnecting 100 ms after window show left
the count unchanged. A new attach at 1.25 seconds added exactly one.
The GUI and server tests independently covered replacement focus and
rejected stale input. All 17 Xvfb `smoke-tabs` cases passed separately.

### Producer stalls

Private Intel offscreen probes on `cc895eb` stopped the bridge for five
seconds. Neither the joining spectator nor a replacement writer got a
frame. On resume, an F4 already sent by the disconnected writer reached
the app. Check application state before repeating input. Killing the
stopped bridge left the replacement open without a frame during the
remaining observation. Restarting a failed session can lose unsaved work.

Follow-up Intel checks at `cc895eb` and `63aef7a` confirmed that the
named session survived producer termination. A new launch with the same
name returned `EEXIST`. Relaunching into the existing session restored
GPU frames in the waiting viewer. Only fresh F4 input reached the new
application. This cannot restore the terminated application's edits.

In a separate run, F4 reached the app during 92 consecutive read failures.
Frames recovered when reads resumed. An independent session accepted
input and produced 255–275 frames during each fault. These tests leave
permanent stalls, blocked driver calls and prolonged queue pressure open.
The visibility deadline cannot force a producer to repair an image.

## Native regression review

At `7671fd67eea413253b5ecb2cc28ff0d6249fe5af` both integration branches
were present with no unresolved conflicts. The native CLI, 29 executables
and generator checks passed with `make -j2 test test-gen GHOSTTY="$PWD/build/ghostty-vt"`.
Leave `SDL_VIDEO_DRIVER` unset so the GUI fixture can select its dummy
driver. Forcing offscreen prevented that selection on the first attempt.
An isolated Intel offscreen attach also delivered the first Return with
the combined 1.1 second viewer and 350 ms manager delays.

At `35bebdc` the same native CLI, 29 executables and generator checks
passed again. A read-only `git apply --check` of the tracked local main
diff against this branch failed in two places on 21 December. Both
`server/n2t_server.c` changes add desktop state after the hover target.
Preserve the scroll stop flags alongside the bootstrap fields. Both
`tests/test_gui.c` changes add checks after hidden window creation.
Keep the scroll wire and focus tests. Include main's two new Wayland
scroll files when validating the combined build. The branch results
above exclude main's local changes.

## Follow-up verification

At `3be56b9` the waiting screen stayed visible through a stalled join
and a rejected first upload on Intel and NVIDIA. The first valid image
matched all 2,073,600 content pixels in each case. Independent replay
detected six earlier blank or stale presentations and eight one-bit
corruptions. At `bae9d42` an explicit draw-list clear again displayed
the intended background. The GUI regression distinguishes this from
missing content.

A private build combined `bae9d42` with 25 local main files. Both
integration directions matched the same 386 source hashes. The tests
passed 32 direct reconnects, all three delayed Returns, expiry,
disconnect, native scroll and gestures, four managed GPU fault cases
and four full-image checks. ASan and UBSan passed native scroll, GUI,
Wayland, server, pressure, client SDK, scene/session and sharing with
leak detection disabled. These focused results exclude full-suite
sanitizer coverage.

The [read-only fixture](../tests/native/readonly.cpp) raced window
mapping after the first frame acknowledgement. Waiting for both fixed
all four resize cases. Checking the exact UTF-8 clipboard MIME sent by
the GUI fixed the controller case. All five cases passed three times
on this branch at `922504a` and once against the combined binaries,
including the assertion that the spectator sent no input.

## Outstanding evidence

- Physical scanout, touchpad delivery and leak detection remain unverified.
- The [device matrix](gpu-coverage.md) covers 24 earlier standalone sessions
  and 18 genuine cross-device rejections. Hiding devices covers startup.
  Simulated context loss leaves the driver usable. Live device loss,
  partial driver writes, AMD, older drivers, discrete-unavailable suspend
  and sustained hybrid use remain open.

## Final independent endurance review

The observer's raw files matched the [baseline report](endurance.md#baseline-results)
captures byte for byte. Both harnesses printed their final PASS. The strict
checker and the variant accepting positive focus counts both exited 1.
They check service status before parsing terminal steps. The GPU and
monitor exited 0. The terminal exited 1 after PASS while removing the
Neovim AppImage mount. This fails the clean-exit requirement.

| Baseline `169ffcb` | Active seconds | Independent raw checks |
| --- | ---: | --- |
| Intel offscreen | 28,854.951 | 96 ordered starts paired with 96 completions, 13–22 new markers per check |
| Direct Xvfb terminal | 28,960.148 | 1,000 ordered steps, edits 0–1,000, one Return press and release and the expected pixel per step |

Each GPU pair spanned a distinct hold of at least 300 seconds. In 47
rounds the tail read followed the count by exactly one raw frame. Every
such frame matched and preceded the next round or recovery. The last
completion counted 2,062 changes, the paused viewer reached 2,066 and
the full log including recovery held 2,303. The spectator's first marker
matched the paused image. The terminal harness checked the original
spectator window and final pixel within 90 ms. This color repeats every
256 steps.

Running the strict terminal parser independently failed first at step
201. Steps 201, 263, 481, 484, 805 and 897 each had two focus pairs.
The harness accepts positive counts. Separate X11 traces suggest a
fixture race, but the original events cannot establish the cause.

Times end at the pre-spectator stamps. No recorded external pause,
frozen group or unexpected stopped task required subtraction. Monotonic
time excludes suspend. Sampling began 105 and 90 seconds after launch
respectively and can miss brief pauses. From minutes 5–30 to the final
25 minutes, median descriptor counts held steady for both servers,
bridge, viewer, marker, terminal plugin, stopped reader and editor.
Swap limits RSS conclusions. GPU memory was unmeasured.

The independent cgroup observer logged two undated `ENODEV` errors
while seeking event files. This is consistent with group removal, but
continuous event coverage cannot be established. The ten-second sampler
had no errors before recovery. Both raw snapshots and all three exit
records survived. The service journal confirms terminal status 1.

Repeat both workloads on the integrated revision with clean teardown
and detailed focus events. Keep the strict criteria. Intel idle holds
and brief bursts leave continuous hybrid playback unverified.

## Baseline endurance checkpoint at 13:19 CET

**Incomplete on `169ffcb`.** Both strict checkers returned **FAIL**
(exit 1). Only step 201 had two X11 focus-outs and two focus-ins.
All 255 steps had one Return press and release, the correct edit and
the expected pixel (`7fff00` at 201). Raw edits ran from 0 to 255.
The running harness requires positive focus counts. Its compatible
checker returned PENDING (exit 2). Keep the original strict verdict.

In separate faster-polling traces, three of 48 baseline reconnects and
one of 48 at `b72b47e` showed extra X11 focus pairs with ordinary SDL
and Neovim callbacks. Forced cycles reached Neovim. A fixture race is
plausible, but step 201 lacks event details and callback records.

Intel had 502 changing frames and 24 paired completions from 25 starts.
Every pair spanned at least 300 seconds and 12 new frames. Rounds 1,
2, 3, 6, 8, 14, 15, 19, 20, 21, 23 and 24 logged the immediately
following raw frame because the harness reads count and tail separately.

Through 728 samples per workload, GPU and terminal active time reached
7,379.934 and 7,365.436 seconds respectively. No observed external
pauses or suspend required exclusions. Sampling began 105 and 90 seconds
after launch and can miss brief pauses. Comparing minutes 5–30 to the
latest 150 samples, median descriptors held steady. Median RSS stayed
flat for both servers, bridge, viewer, marker and stopped reader.
The terminal plugin fell from 5,792 to 5,476 KiB and embedded Neovim
rose from 12,318 to 13,140 KiB as edits accumulated. GPU memory was
not measured.

Both workloads and their monitor were active. Evidence was still missing
for both final PASS messages, spectator catch-up, final GPU fault
recovery and clean service exits. Require all 1,000 steps, 96 paired rounds and 28,800
active seconds per workload through the pre-spectator timestamps after
excluding external pauses.

Repeat both endurance workloads on the integrated revision. The baseline
predates the writer visibility changes and expanded GPU probes. Its GPU
workload alternates idle holds and short bursts. It cannot establish
sustained hybrid playback.

## Direct reconnect focus trace

On `4552119`, reducing viewer discovery polling from 10 ms to 100 µs in
a private [refocus probe](../tools/bench/smoke-refocus.sh) exposed 24 double
pairs in 128 reconnects. In all 24 the X input focus was initially the root.
With the pointer over the newly mapped writer, assigning explicit writer
focus produced a `NotifyPointer` out and `NotifyAncestor` in at the same
X request serial. The reader round trip then produced two `NotifyNonlinear`
events. An Xvfb test with two plain windows reproduced this sequence.
Two other reconnects started with no focus and counted an extra gain.
SDL recorded gain, loss, gain and one Return press and release in every
case. The original six failures lack traces to attribute them individually.

The harness now establishes and verifies writer focus before the reader
round trip. It counts every writer focus event from subscription through
the pixel check and requires exactly one out and one in. SDL must also
report gain, loss, gain across the writer's full lifetime. Adding a second
reader round trip failed the X11 check. Forcing a trip to root before
subscription failed the SDL check despite correct X11 counts and edits.

Two isolated 64-step runs with extracted Neovim passed, as did 128
faster-polling reconnects including 14 observed root starts. Each step
had the exact X11 and SDL sequence, one edit and the expected pixel.
The stopped spectator caught up in all three runs. These short checks left long-term stability unresolved.
