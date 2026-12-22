# n2t roadmap

## Temporary feature freeze

Managed Linux desktops now try GPU delivery for the standard Wayland bridge and a compatible local writer. Keep raster fallback, the `N2T_GPU_LINK=0` override and explicit opt-in for standalone peers. Prioritize recovery over further performance tuning.

### Stabilization checkpoint — 21 December 2026

Keep the feature freeze. The [current recovery status](docs/stabilization.md) supersedes earlier run plans. Limit each test run to **30 minutes including recovery and cleanup**.

- [x] **Verified integration.** On `bd12b7e`, 32 immediate Return reconnects passed. A separate capped repeat passed three terminal reconnects, two offscreen Intel holds, recovery and cleanup.
- [x] **Managed recovery and frame integrity.** The [earlier integration](docs/recovery-review.md#final-integration) preserved the draft, first Return and spectator catch-up through import and release faults on Intel and NVIDIA. Full images matched on repair, partial updates, retry and resume.

### Earlier [recovery audit](docs/recovery-audit.md)

- [x] **Frame recovery.** A joining viewer waits for the matching GPU link to retire after repair. The first marker matched the paused image after a one-second bridge stall and a failed read. A permanently stalled producer can still delay the first frame indefinitely.
- [x] **Reconnects.** Two [direct viewer runs](tools/bench/smoke-refocus.sh) of 1,000 reconnects each preserved the Neovim process, unsaved edits, first Return and expected pixels. The stopped spectator caught up on resume.
- [x] **Repeated suites.** The native CLI, 29 test executables and generator checks passed three consecutive times. Fixed races in the terminal interrupt and CLI exit fixtures. The terminal test also passed 100 consecutive runs.
- [x] **Sanitizers.** The native CLI and 29 executables passed twice under ASan and UBSan. Leak detection was disabled because the sandbox blocked process inspection.
- [x] **GPU fallback.** Intel and NVIDIA passed [managed default, opt-out and software checks](tools/bench/smoke-gpu-default.sh) and [injected allocation, import and release failures](tools/bench/smoke-gpu.sh). Also verified descriptor exhaustion, cross-device rejection and a build without DMA-BUF. Physical VRAM exhaustion remains untested.
- [x] **Physical suspend and resume.** One hybrid laptop sleep cycle passed. The desktop and terminal processes survived, and the Intel offscreen session resumed changing frames.

### Remaining stabilization work

- [ ] **Resource stability.** The baseline workloads finished but failed strict verification. The later eight-hour attempt was cancelled. Use bounded runs to check memory, descriptors, spectator catch-up and clean exits. Long-term leaks remain unverified.
- [ ] **Hardware coverage.** Repeat the integrated fault checks on NVIDIA. Test AMD, older drivers, physical scanout, device loss, VRAM exhaustion, suspend with the discrete GPU unavailable and sustained hybrid use. Verify forced raster on each setup.

Review these results before lifting the freeze or tagging a release candidate.

## Active work

- [x] Make private P7.2 builds find their configured Ghostty library without exporting a global library path. Verify live terminal and Neovim replay and corruption checks.
- [x] Isolate P7.2 from the launching desktop's grid, theme and live configuration. Check all original pixel hashes under conflicting inherited settings.

- [x] Update `smoke-tabs`, `smoke-picker`, `smoke-ssh-cli` and `smoke-viewer-close`
  for Protocol 1.2. Check [desktop behavior](docs/expected-behavior.md)
  without relying on legacy window titles.
- [x] Implement dynamic desktop window titles in
  [destination.cpp](tools/cli/native/destination.cpp). Check title changes
  when switching tabs and renaming the focused session.

### Code size and simplification reviews

- [ ] **Lines of code (LOC).** Record a reproducible count by component, separating handwritten production code, tests, benchmarks, examples, generated files and dependencies.
- [ ] **Reduce LOC while preserving functionality.** Review how the server, CLI, GUI and plugins could simplify control flow, consolidate duplicated logic into shared functions and move common functionality into libraries such as [libn2t](libn2t/). Look for existing library APIs that can replace custom implementations. For each proposal, estimate net LOC saved across the library and all callers, and identify tests to verify that current behavior, error handling and coverage are preserved.
- [ ] **Compare languages on the [picker plugin](plugins/picker/).** Use the current implementation as a baseline. Compare refactored C with shared utilities, C++17 with standard containers and RAII, and either Odin or Zig. Keep the public C ABI, behavior and error handling intact. Run the same [unit](tests/test_picker.c) and [integration](tests/native/picker.cpp) tests for each version. Count net handwritten LOC including bindings and shared helpers, treating `picker_ui.inc` as C. Compare readability, maintenance effort, build time, binary size and runtime performance before recommending any selective migration.

### Local games and mixed viewers

See [graphics research and decision criteria](docs/research.md#local-games-and-mixed-viewers). Keep the existing raster path available throughout.

- [x] Measure local key-to-pixel p50/p95 and frame gaps alone and with a read-only SSH viewer. Check that the spectator actually receives new frames. Repeat with a stalled spectator.
- [x] Compare full-frame GPU transfer with readback and upload on the same accelerated SDL renderer. Validate color, orientation and reuse before changing the protocol.
- [x] Pass one GPU allocation between processes in the [offscreen probe](tools/bench/README.md#gpu-transfer-experiment). Check slot release and pixel correctness on Intel and NVIDIA.
- [x] Bound remote spectator compression batches. Verify local p95, spectator progress and recovery after a stall.
- [x] Deliver one dedicated DMA-BUF to one trusted local viewer behind `N2T_GPU_LINK=1`. Measure [live 1080p input](docs/paper/bench-results/live-gpu.json), check paused spectator joins, continued playback and recovery.
- [x] Preserve the next GPU frame deadline after an early input redraw. Compare [Helium response and frame gaps](docs/paper/bench-results/gpu-pacing.json) with full cooldown.

#### Playback measurement and spectator correctness

- [x] Schedule Helium input independently of frame arrivals and responses. Record failed trials and use matching windows across paths. See [Open Versus Closed](https://www.usenix.org/legacy/event/nsdi06/tech/full_papers/schroeder/schroeder_html/).
- [x] Defer initial replay during GPU revocation until the producer confirms repair. Verify the first delivered pixels through the [SDK](tests/test_client_sdk.c) and cover idle links and disconnects in [server tests](tests/test_server_pressure.c).
- [x] Skip the repair wait when the [server](server/n2t_server.c) still holds the unsent producer descriptor. [Test blocked delivery](tests/test_server_pressure.c) and preserve any pending repair.
- [x] Check the first spectator image and require fresh evidence of GPU recovery after disconnect in the [live smoke test](tools/bench/smoke-gpu.sh).
- [x] Reject duplicate or skipped GPU sequences and changes to the base or rectangle. Reset packet state for each new link.
- [x] Trace buffer commits, both GPU waits, slot release and SDL presentation. Check event ordering and measure how often one slot blocks a 16 ms interval.
- [x] Archive raw events, activations and failures for 30 alternating raster/GPU pairs. Retain the [earlier response-dependent workload](docs/paper/bench-results/gpu-final.json) as a historical baseline.

The [30 fixed-rate pairs](docs/paper/bench-results/gpu-fixed.json) favored GPU for median response (109.1 → 31.8 ms) and input-period p95 marker gaps (38.0 → 34.7 ms). Idle p99 went the other way (71.3 → 83.8 ms). Track this regression during rollout. The [547-frame trace](docs/paper/bench-results/gpu-trace.json) showed a 13.77 ms median wait from buffer retention to copy start. Only the first copy through release exceeded 16 ms.

#### Hybrid GPU selection and recovery

- [x] Support app-only offload for discovered Linux desktop entries requesting a non-default GPU. Check explicit favorites, missing helpers and argument preservation. Document [per-app selection](docs/guide.md) for Intel and NVIDIA.
- [x] Verify Balatro renderer strings on Intel integrated graphics and NVIDIA PRIME with an offscreen viewer and ordinary raster delivery.
- [x] Revoke the link when the writer disconnects. Test a producer delayed past 500 ms and the first fresh spectator snapshot after recovery.
- [x] Defer GPU offers while raster delivery is pending. Check [credit pressure](tests/test_server_pressure.c) after the spectator disconnects.
- [x] Apply cached Wayland updates when inherited synchronization ends and preserve frame callback order under [software backpressure](tests/test_wl.c).
- [x] Preserve paused pixels through a transient read failure and defer hidden callbacks until resume. Verify on Intel and NVIDIA with [live smoke](tools/bench/smoke-gpu.sh).
- [x] Keep the last complete GPU image through rejected copies and retry committed pixels and commands together in software tests.
- [ ] Verify on real drivers that failed imports and raster uploads preserve the last complete frame through expose, partial repair and retry. Compare with [renderer tests](tests/test_gui.c).
- [x] Fix NVIDIA RGB to RGBA copy failures using an ES3 framebuffer blit. Verify offscreen playback and recovery on both Intel and NVIDIA.
- [x] Exercise failed import and missing slot release in [live playback](tools/bench/smoke-gpu.sh). Require changing raster frames and a new activation after each fault.
- [x] Relaunch an app on Intel → NVIDIA PRIME → Intel with one Intel viewer. Confirm raster motion through six real cross-device rejections. Exercise three injected failures in the [hybrid smoke test](tools/bench/smoke-hybrid.sh).
- [x] Verify physical suspend and resume on a hybrid laptop with a live Intel GPU session and the desktop running.
- [ ] Check long sessions, power use and return to idle on a physical hybrid laptop. Repeat suspend with the discrete card unavailable. Test the launcher with a working Kdenlive installation.

#### Next graphics experiments, in priority order

- [x] Compare immediate GPU copy against scheduled delivery in [30 pairs](docs/paper/bench-results/gpu-immediate.json). Keep scheduled delivery for now. Immediate copy improved p95 response from 64.3 to 54.8 ms but raised median response from 31.0 to 34.4 ms and idle p99 gaps from 73.3 to 77.2 ms.
- [x] Keep the 16 ms scheduler. In [four traced Intel pairs](docs/paper/bench-results/gpu-absolute.json), [absolute 60 Hz deadlines](tools/bench/absolute-gpu.patch) raised median key response from 32.6 to 48.4 ms and p95 from 68.0 to 77.7 ms. Idle p95 gaps stayed near 34 ms.
- [x] Compare the first four seconds with seconds 8–12 in [three Intel Helium trials](docs/paper/bench-results/gpu-startup.json) without input. The longest viewer gaps were 90–138 ms near one second and 35–54 ms in the later window.
- [x] Match markers to GPU sequences and SDL presentations in [three startup traces](docs/paper/bench-results/gpu-startup-trace.json). Each peak included one repeated marker, then 72–83 ms from release receipt to the bridge commit timestamp of the next copied buffer. The changed pixel followed that commit in 4–5 ms.
- [ ] **Startup stalls.** Align clocks and trace browser submissions, Wayland dispatch and all bridge commits, including buffers skipped before GPU copy. Collect decode and compositor timing to distinguish client pacing from dispatch or buffer selection before changing pacing. Keep [startup measurements](tools/bench/README.md#helium-startup-without-input) separate from longer settled runs.

- [x] **Late repair.** Wait for the producer to retire the matching GPU link after repair. Check stale retirements, unused links and a stalled bridge with a paused spectator join.
- [ ] **Measurement overhead.** Compare marker readback with passive presentation timestamps using the same playback and key schedule. Count capture calls, GPU copies and fallbacks during the measured interval separately from startup. Check other key rates and randomized phases against the 250 ms cadence.
- [ ] **Frame pacing.** Trace video callbacks, Wayland commits, GPU copies, releases and presentation. Compare fixed and refresh-aligned scheduling using [LoopTailor](https://www.usenix.org/conference/nsdi25/presentation/li-yang). Measure uninterrupted playback and playback with input separately. Keep changes that reduce p95 gaps without increasing p95 input latency.
- [ ] **Asynchronous GPU synchronization.** The diagnostic run measured p95 waits of 2.17 ms on the bridge and 1.95 ms on the viewer. If waits dominate on other devices, test [EGL native fences](https://registry.khronos.org/EGL/extensions/ANDROID/EGL_ANDROID_native_fence_sync.txt) for copy completion and slot release. Try a second slot only if reuse stalls persist. Reject stale pixels or increased frame age. Retain synchronous and raster fallbacks.
- [ ] **Real applications and hardware.** Repeat on local Balatro and YouTube in Helium at 1080p60. Use the physical measurement procedure below for input-to-photon timing. Verify raster recovery on unsupported hardware, resize, popups and device loss.
- [ ] **Independent spectator delivery.** Keep local GPU presentation active while a read-only SSH viewer joins. Capture only when the spectator has credit. Keep its sequence and acknowledgments independent of the GPU base and invalidate old captures on resize or revocation. Compare local p95 input, compression time and remote frame age with shared raster replay before adding a worker. Verify the first image on paused joins, continued motion and recovery after a reader stall.
- [ ] **Slow receivers.** Compare a CPU-limited SSH viewer with a bandwidth-limited one. Record decoder or tile processing time, ACK delay and queue depth before tuning spectator cadence, following [AFR](https://www.usenix.org/conference/nsdi23/presentation/meng).
- [x] Measure [H.264 over SSH](docs/remote-game-benchmark.md#n2t-backed-ssh-results) with CPU x264 and hardware VA-API decode. Standalone matched 59/60 at 42.5/70.5 ms median/p95. Two n2t-backed batches each matched 60/60 at 112.5/141.8 and 111.0/136.6 ms. The adapter uses existing local SHM replay and input plus private SSH framing. No n2t wire edits or production video support follow from this probe.
- [x] **Optional Linux H.264 replay.** The [selector](docs/guide.md#optional-linux-h264-replay) requires three broad changes less than 350 ms apart with exact replay blocked on the last two. Coalesce updates, reference acknowledged video and repair exactly. After decode failure, allow one fresh IDR retry per view on renewed pressure after repair and a three-second backoff. In [three matched local pairs](docs/remote-game-benchmark.md#production-gui-at-the-remote-game-input-cadence), software video reduced input p95 to 206–225 ms from 378–477 ms with lossless replay. All six runs matched the final pixels.
- [x] **Local codec interoperability.** All [nine production helper pairs](docs/remote-game-benchmark.md#local-hardware-interoperability) passed capture and replay on the RTX 2050, Intel iHD and CPU. The server and GUI presented 180/180 inputs and restored exact pixels on every route. Reproduce with `make bench-video-pairs` and `make bench-gui-video-pairs`.
- [x] **Local SSH replay.** Ten [production loopback trials](docs/remote-game-benchmark.md#production-ssh-loopback) verified 756 NVIDIA presentations and 200/200 inputs. Test injected hardware transitions with `make test-video-fallback`.
- [x] **[Debian capture and laptop replay](docs/remote-game-benchmark.md#debian-capture-and-laptop-replay).** On 22 December 2026, Debian encoded 1080p at 70.26 fps with NVIDIA. All three laptop decoders passed the pan check. Replay p95 ranged from 31.035 to 35.680 ms, above the 16.67 ms budget. Live 60 fps remains unverified.
- [x] **Opaque replay and Wayland composition.** [Negotiated RGB8](docs/remote-game-benchmark.md#local-opaque-replay-comparison) saved about 10% of tile bytes on two 1080p images with exact reconstruction. [Single-surface composition](docs/remote-game-benchmark.md#local-wayland-composition-at-19201080) saved 23–67% of CPU time in isolated tests.

### Remote video priorities

**Sustain 60 distinct, correctly presented frames per second during continuous 1080p motion over two-host SSH.** A peak or session average can hide freezes. The [22 December SSH trials](docs/remote-game-streaming.md#what-the-current-h264-experiments-test) reached 53.2 distinct fps with adaptive RGBA. In two follow-up pairs adaptive reached 51.4/51.8 and early 56.0/52.0. All 80 follow-up inputs matched, but source rates varied from 54.2 to 57.4 surfaces/s across full sessions. The five-second marker windows ended at readback before presentation.

**Proposed measurements.** Match source IDs to successful GUI presents and, where available, display feedback. Count each fresh ID once. Report on-time fps against 16.67 ms presentation slots, worst rolling one-second fps, missed slots and longest miss streak, p95/p99 gaps, maximum hold and frame age over minutes of settled motion. Separate startup, idle and recovery. Verify scanout independently. The [existing probe](docs/remote-game-benchmark.md#ssh-video-probe) requires at least 57 distinct fps in each of ten trials alongside its input, codec and traffic checks. It does not enforce these proposed metrics.

**Validate every step.** Alternate baseline and candidate at matched quality and byte budget. Keep failures, raw traces, backend choices, CPU/GPU cost, directional traffic and exact pixel checks. Start on wired LAN with lossless and production video controls. Repeat on Wi-Fi and 40 ms RTT / 20 Mbit/s, using [30 pairs per finalist and profile](docs/remote-game-streaming.md#experiment-order-and-decision-gates). Reject input loss, stale pixels, broken fallback, spectator interference or ordinary app regressions at any rank.

1. **Stabilize source pacing.** Compare a fixed 60 Hz feed with live game ticks, surface updates, Wayland commits and bridge submissions over identical windows. Trace skipped ticks, callback waits, composition and readback overhead. Fix source gaps before attributing missing frames to the codec.
2. **Schedule the pipeline against presentation deadlines.** Trace capture, conversion, encode, credit, SSH, decode, upload and present by ID. Compare adaptive and [early overlap](docs/remote-game-benchmark.md#experimental-2-ms-lead) with a timed wakeup independent of new commits. Test decoder wakeups separately. Sweep 1/2/3/4/6 credits on fixed replay. Bound bytes and frames per viewer, replace stale pending work before encode and preserve reference ACKs and independent input delivery. Stop increasing depth when age rises.
3. **Keep buffers GPU-resident.** Profile copies first. Compare direct capture into encoder surfaces, then decoder surface import into the renderer against staged upload. Check synchronization, reuse, color, HUD edges and software fallback under game load.
4. **Compare NVENC P1 against default P4.** Use the [preset probe](docs/remote-game-benchmark.md#calibrate-the-viewer-decoder) with identical input, decoder and renderer. Compare encode tails, packet sizes, PSNR and pan fidelity. Confirm any gain in live cadence at matched quality before changing production.
5. **Reduce keyframe spikes and verify recovery.** Correlate IDR size and encode time with queue age and holds. In [two short local software pairs](docs/remote-game-benchmark.md#software-gop-60-versus-on-demand-idrs), on-demand IDRs reduced three IDRs to one per run and raised video fps slightly, but input p95 rose in both pairs. Repeat GOP 60 versus on-demand on hardware over SSH. Measure repair bytes and delay. Restart broken chains with fresh configuration and IDR. Require a full authorized lossless snapshot before fallback deltas.
6. **Expand validation before rollout.** Test mixed nightly builds, malformed frames, stalled spectators, resize, revocation, paused reconnect, missing codecs and physical driver failure during motion. Repeat with real games, static content, terminal controls and other resolutions. Compare Sunshine/Moonlight under matched conditions.
7. **Tune input latency as a secondary guardrail.** Track misses and matched p50/p95/p99 from step one. Among equally stable candidates, test earlier Wayland input flushing and measure physical response separately. Preserve cadence and check latency tails even when median response improves.
8. **Adapt to constrained links.** After mixed playback tests, tune motion selection and [per-frame bandwidth budgeting](https://www.usenix.org/conference/nsdi18/presentation/fouladi) against queue age, compute and repair cost. Compare negotiated low-delay video with SSH raster at varying limits. Preserve scene state and exact replay for static content and unsupported peers.
9. **Revisit transport last.** If loss still causes late frames, compare identical paced traces over SSH, WebRTC and QUIC before live WAN trials. Keep SSH-only operation available.

### M7.1 physical and network checks

- [ ] On the original Hyprland desktop load the [Foot profile](contrib/foot.lua). Check the 29 px font and 15 × 37 cells, Gogh colors, selection, block cursor and pointer hiding and restoration. Try each physical Ctrl key with Space then `c`. Check focus, Return to cancel the stop prompt with both sessions intact, then `y` to stop only the selected session.

- [ ] Repeat the red/green full-screen workload with a physical key actuator and display sensor or high-speed camera. Record refresh rate, input and display timestamps, first key after idle and median and p95 over the same six warmups and 20 retained keys. Check camera frame alignment and uncertainty using [Friston and Steed](https://veiv.cs.ucl.ac.uk/people/students/105-publications/publications-2014/408-measuring-latency-in-virtual-environments.html). Xvfb stops at framebuffer readback.

- [ ] On a real WAN SSH host, open a terminal, add a second viewer, interrupt and restore connectivity, then check session identity, tab state, read-only behavior and continued input. Record path, RTT, recovery time and each viewer's traffic. Repeat with a slow peer. Local namespaces do not establish production reachability or recovery.

### Known issues

- [x] **Terminal italics.** The [renderer](gui/n2t_gui_render.c) uses matching italic and bold-italic faces from the configured family and synthesizes missing styles.
- [x] **Multi-viewer shared tab resizing.** Fixed the fallback for `fixed`. The active viewer still controls sizing by default. To change the policy from `active`, set `Config.server.default_resize_policy` to `"min"` or `"fixed"` in `config.lua`.
- [x] **Multi-viewer mismatched font sizes.** Startup preserves the grid measured from the font, and shared surfaces now scale per viewer with aspect-preserving nearest-neighbor rendering and mapped pointer/scroll coordinates.
- [x] **Local web scrolling and hover latency.** Raised CEF to 60 fps, fixed the event pump stall on hover and key input, coalesced GUI pointer moves, and added negotiated immutable shared-memory raster replay between `n2t-server` and local Unix `n2t-gui` viewers.
- [x] **Firefox inside and outside n2t.** Both bridges disable Firefox D-Bus remote control by default. The [Firefox examples](docs/guide.md#wayland-apps-and-favorites) use a dedicated profile to avoid lock conflicts.
- [x] **Helium / Chromium web pages killing `n2t`.** Copy partial-width RGBA damage row by row to avoid SDL 3.4.22 reading past SHM and overwriting margins.
- [x] **Single-instance desktop apps stacking in one tab.** Added opt-in `reuse = true` on `apps.<name>` favorites in `cli.lua` so launching an already-open favorite focuses/reuses its live managed session instead of spawning a second overlapping window, plus documented `--user-data-dir` profile isolation in [docs/guide.md](docs/guide.md).

### Desktop features

- [ ] **Terminal activity.** When tools support OSC 7501, show status badges in tabs and let users filter the overview to jobs that need attention.
- [ ] **Terminal automation.** Let authorized scripts read terminal output with `n2t capture`, wait for a condition with `n2t wait`, get a command’s exit status with `n2t run --wait`, and follow session changes with `n2t events --json`.
- [ ] **Remote file drop and image paste.** On an explicit drop or paste, confirm the SSH destination, upload the file or screenshot to a private temporary directory and insert its shell-quoted path. Limit transfer size and clean up temporary files.
- [ ] **Cross-host session search.** Show local sessions immediately and search only SSH hosts the user opts into. Label results by host and keep the picker responsive when a host is offline.

- [x] **Wayland app bridge (`n2t-wl`).** Run `wl_shm` apps in persistent tabs with exact damage forwarding to `RASTER_TILE`.
- [x] **Wayland GPU / DMA-BUF support (`n2t-wl`).** `zwp_linux_dmabuf_v1` v4 + headless GBM/EGL/GLESv2 readback with automatic `wl_shm` / `--software` fallback (verified with real GBM buffers and Alacritty on Mesa Intel OpenGL 4.6).
- [x] **Legacy X11-only app bridge (`n2t-x11`).** Standalone `Xvfb` (`:100+`) + `XDamage` + `XShm` + `XTest` bridge (`449` LOC C11), selectable per-favorite via `backend = "x11"` in `cli.lua`.
- [x] **Background app throttling / pausing.** Unfocused Wayland and X11 apps default to 2 fps. Set `background_fps` per app to `0` to pause frames or `false` to opt out.
- [x] **Default config generation.** Use `n2t config path` to locate `cli.lua`, `n2t config default` to preview defaults and `n2t config init` to write them.
- [x] **Mouse tab switching and reordering.** Click tabs to switch or drag and drop them to reorder.
- [x] **Pinch-to-zoom gestures.** With SDL 3.4+, the viewer forwards touchpad pinches as Ctrl+scroll for apps that support zooming.
- [x] **Terminal mouse selection/copy and keyboard scrolling.** Allow selecting and copying text from the terminal screen with the mouse, and scrolling terminal history with keyboard shortcuts.
- [ ] **Follow mode.** Decide whether to support it. Define consent,
  privacy, input authority and how either participant can exit.
- [ ] **Animations.** Once core functionality is complete, consider optional
  Lua-controlled transitions for Overview, group switches and dialogs.
- [x] **Logging and crash reports.** Write bounded, rotated server, GUI and plugin logs to `$XDG_STATE_HOME/n2t/n2t.log` (capturing detached daemon and plugin `stderr` instead of discarding to `/dev/null`), and record fatal crash signals (`SIGSEGV`, `SIGABRT`, `SIGBUS`, `SIGFPE`, `SIGILL`) to `crash.log` via an async-signal-safe handler that survives Landlock sandboxing and rotation.

## Research-driven improvements (proposed)

Follow the [research proposals and comparison protocol](docs/research.md). Start with tracing. Alternate baseline and prototype for 30 paired launches per profile, reporting raw samples, median, p95 and failures. Keep Unix and unshaped SSH controls. Confirm promising results on a real WAN and physical display.

### End-to-End Interactive Round-Trip Latency (`client -> server -> app -> server -> client`)

- [x] **Check** — Survey and read systems literature on ultra-low-latency interactive pipelines (e.g. [Mosh (USENIX ATC '12)](https://www.usenix.org/conference/atc12/technical-sessions/presentation/winstein), [The Tail at Scale (CACM '13)](https://research.google/pubs/the-tail-at-scale/), [THINC (SOSP '05)](https://www.cs.columbia.edu/~nieh/pubs/sosp2005_thinc.pdf), [Salsify (NSDI '18)](https://www.usenix.org/conference/nsdi18/presentation/fouladi), and Linux IPC / event-loop / display-pacing studies) and break down per-hop latency across `client -> server -> app -> server -> client` (input capture, socket/IPC wakeup, PTY/app redraw, server composition/compression, transport framing, and viewer presentation) with p50/p95/p99 timestamps.
- [ ] **Proposal** — Apply the highest-leverage studied techniques to the measured bottleneck hops (e.g. eliminating redundant poll/wakeup hops, `TCP_NODELAY`/write coalescing, phase-locked presentation, zero-copy local IPC/SHM, prefix-delta compression, and safe client-side speculation), validating each change with paired 30-run before/after p50/p95/p99 measurements.

### Visibility-Aware Background Pacing & Occluded Surface Suspension

- [ ] **Benchmark** — Measure focused typing latency (p50/p95/p99) over bandwidth-limited SSH with a quiet background tab, then with continuous redraws and rapid title changes. Record background frame delivery and queue depth.
- [ ] **Proposal** — If the benchmark shows contention, prioritize focused updates and coalesce redundant title changes. Repeat the benchmark and verify that background tabs still make progress and deliver their final titles.
- [x] **Check** — Research how Wayland compositors (`xdg_toplevel` `suspended` state, `wl_surface.frame` backpressure, `wp_presentation` feedback) and remote desktop servers pace occluded, preview-only and unfocused-but-visible GPU/X11 apps. Measure host GPU/CPU load and DMA-BUF readback overhead with multiple background games/apps running while only one tab is visible (with and without Overview open).
- [x] **Proposal** — Distinguish three surface visibility states from `n2t-server` to producers (`n2t-wl`, `n2t-x11`, `n2t-web`): **visible & focused** (full rate), **visible / preview-only** (throttled `bg_fps`, e.g. 2 fps), and **hidden / 0 viewers** (0 fps paused + Wayland `xdg_toplevel` `suspended` hint where supported), eliminating idle GPU readbacks without stalling visible unfocused tabs.

### [X-Trace: A Pervasive Network Tracing Framework](https://www.usenix.org/legacy/events/nsdi07/tech/full_papers/fonseca/fonseca.pdf)

- [x] **Check** — Trace SSH starts, manager requests, destination work, first commit and first usable picker frame with opaque trial IDs. Separate framed and encrypted bytes.
- [ ] **Proposal** — Trace idle input through SDL, ACK and presentation. If complete frames wait, present at the next desktop boundary and compare visible p95, CPU and throughput with tracing off.

### [Network File System (NFS) Version 4 Minor Version 1 Protocol](https://www.rfc-editor.org/rfc/rfc8881.html#section-16.2)

- [x] **Check** — [tabs.cpp](tools/cli/native/tabs.cpp) already combines startup requests. Count remaining `_rpc` exchanges before `_view` for All, Running and Overview with fresh and reused SSH connections.
- [x] **Proposal** — Compare the existing combined request with separate start and present requests. Verify All starts once and Running reuses the returned window. Preserve scoped viewing and old peers. Test partial failure and lost replies for duplicate leases and orphan windows.

### [Zstandard Prefix-Dictionary Delta (RFC 8878)](https://www.rfc-editor.org/rfc/rfc8878) & [VCDIFF (RFC 3284)](https://www.rfc-editor.org/rfc/rfc3284.html)

- [x] **Check** — Replay typing, scrolling, filtering and resize. Compare `ZSTD_CCtx_refPrefix` (zero new deps, already linked) and VCDIFF against the smaller of raw DRAW and standalone Zstd, including p95, CPU and memory.
- [x] **Proposal** — Only if beneficial, negotiate prefix-delta against the exact acknowledged surface and attachment. Retain the full scene and resend it on resize, reconnect or uncertain state.

### [Salsify: Low-Latency Network Video through Tighter Integration between a Video Codec and a Transport Protocol](https://www.usenix.org/conference/nsdi18/presentation/fouladi)

- [ ] **Check** — Stall one viewer during animated previews and typing. Record queue depth, ACK intervals, preview age and visible key latency for both viewers.
- [x] **Proposal** — Defer unsent previews above one interval of estimated drain time. Keep the newest complete state, preserve foreground and partially written frames, and reject starvation, hash differences or slower fast viewers.

### [Capsicum: Practical Capabilities for UNIX](https://www.usenix.org/conference/usenixsecurity10/capsicum-practical-capabilities-unix)

- [x] **Check** — Give an external Overview only LIST, WATCH and preview VIEW. Revoke during queued delivery, replace the launch and reconnect. Verify isolation across two desktops.
- [x] **Proposal** — If direct checks need excess authority, bind a restricted reference to the connection, desktop, launch and operations. Recheck rights at delivery and compare state and restart costs.

### [Design of the EROS Trusted Window System](https://www.usenix.org/conference/13th-usenix-security-symposium/design-eros-trusted-window-system)

- [ ] **Check** — Use distinct clipboard markers on two viewers. Check modal, focus, reconnect and delayed-reply races for exactly one delivery to the intended writer.
- [ ] **Proposal** — Compare committed text with bounded UTF-8 paste authorized once per gesture, launch and focus generation. Reject stale focus and test multiline and IME duplication before adding wire operations.

### [Tolerating Latency in Replicated State Machines Through Client Speculation](https://www.usenix.org/conference/nsdi-09/tolerating-latency-replicated-state-machines-through-client-speculation)

- [ ] **Check** — Replay synthetic input offline, including no-echo prompts, composition, shortcuts, focus loss and concurrent writers. Count wrong characters and potential savings.
- [ ] **Proposal** — Prepare eligible glyphs off-screen only. Reveal on matching authoritative draws and discard on mismatch, focus change or disconnect. Exclude sensitive or unknown contexts, never replay input and compare CPU cost with presentation gains.

### [Synchronized Output (DEC Private Mode 2026)](https://gist.github.com/christianparpart/d8a62cc1ab659194337d73e399004036)

- [ ] **Check** — Measure commit counts and torn frames during rapid Neovim/TUI redraws over Unix and delayed SSH.
- [x] **Proposal** — Gate `n2t_client_frame_commit` in [plugins/term/main.c](plugins/term/main.c) while mode 2026 is active (with a 20–50 ms safety timeout) to eliminate torn TUI frames and cut redundant SSH commits.

### [QUIC (RFC 9000)](https://www.rfc-editor.org/rfc/rfc9000) & [Unreliable Datagrams (RFC 9221)](https://www.rfc-editor.org/rfc/rfc9221)

- [ ] **Check** — Measure foreground typing p95 under 1–3% packet loss while Overview previews or raster apps stream over TCP/SSH.
- [ ] **Proposal** — Evaluate a QUIC transport sidecar separating control/input, foreground draw lists and replaceable preview datagrams, enabling 0-RTT Wi-Fi/roaming recovery while keeping SSH stdio as fallback.

### [Landlock LSM: Unprivileged Access Control](https://www.kernel.org/doc/html/latest/userspace-api/landlock.html)

- [x] **Check** — Audit post-startup filesystem and network access required by `n2t-image`, `n2t-pdf`, `n2t-tabs`, `n2t-picker` and `n2t-commands`.
- [x] **Proposal** — Add an unprivileged Landlock self-sandboxing helper in `libn2t` that works even without user namespaces, complementing `bwrap`.

### [Qubes OS GUI Virtualization Architecture](https://www.qubes-os.org/doc/gui/)

- [x] **Check** — Audit how `n2t-tabs` and `n2t-picker` visually distinguish local, remote SSH and read-only surfaces.
- [x] **Proposal** — Render compositor-owned host/trust-domain color badges on the tab strip and Overview headers to prevent remote UI spoofing.

### [Wayland `wp_presentation`](https://wayland.app/protocols/presentation-time) & [THINC](https://www.cs.columbia.edu/~nieh/pubs/sosp2005_thinc.pdf) / [RFB CopyRect (RFC 6143)](https://www.rfc-editor.org/rfc/rfc6143)

- [ ] **Check** — Capture `wp_presentation` scanout timestamps on physical Hyprland to close the after-`SDL_RenderPresent` blind spot, and compare scroll bandwidth on `n2t-pdf`/`n2t-web` with and without `CopyRect`.
- [ ] **Proposal** — If scroll bandwidth dominates WAN traffic, add bounded `CopyRect` blits for raster surfaces with full-tile fallback on resize.

### [Runara](https://github.com/cococry/runara) and Other [cococry](https://github.com/cococry) Performance Projects

- [ ] **Check** — Research [Runara](https://github.com/cococry/runara) and other performance-focused repositories by [cococry](https://github.com/cococry) to study their 2D UI rendering, batching, glyph/atlas management, damage/redraw efficiency, GPU submission, and low-overhead C/systems techniques.
- [ ] **Proposal** — Apply the highest-leverage 2D UI and rendering optimizations to [gui/n2t_gui_render.c](gui/n2t_gui_render.c) and [plugins/imgui/](plugins/imgui/), validating frame time and CPU/GPU gains with paired before/after benchmarks.

## Cross-platform support and packaging

### macOS and BSD

- [x] **macOS and BSD build and startup.** Replace `/proc/self/exe` in [main.cpp](tools/cli/native/main.cpp), guard `<sys/prctl.h>` and `PR_SET_PDEATHSIG` in [support.cpp](tools/cli/native/support.cpp), and use libsodium `randombytes_buf` instead of `getrandom` in [n2t_client.c](libn2t/n2t_client.c). Add fallbacks for `accept4`, `pipe2`, `MSG_NOSIGNAL` and `SOCK_CLOEXEC`/`SOCK_NONBLOCK`, which macOS lacks. Check `setlocale("C.UTF-8")`. Replace `-lutil`, `-Wl,--wrap` and the hardcoded `.so` with per-platform link settings.
- [ ] **Peer credentials outside Linux.** Verify the implemented [Unix peer credential](server/n2t_server.c) checks on native BSD and macOS hosts.
- [x] **Socket location.** Move the six copies of the `XDG_RUNTIME_DIR` → `/tmp/n2t-UID.sock` fallback (server, SDK, GUI, bridge, [CLI manager](tools/cli/native/manager.cpp) and [Lua](protocol/n2t_proto.lua)) into one place. Prefer per-user `$TMPDIR` on macOS and respect the 104-byte `sun_path` limit on macOS and BSD.
- [ ] **Linux-only features.** Live terminal cwd (`/proc/PID/cwd`), pidfd exit tracking and `PR_SET_CHILD_SUBREAPER` compile out elsewhere. Add equivalents (`proc_pidinfo`, `kqueue` `EVFILT_PROC`, `procctl`) or document the gaps.

### Windows (very future — POSIX-only for now)

- [ ] **Windows client-only port (very future).** Keep the codebase POSIX-only (Linux, macOS, BSD, Android/Termux) for the foreseeable future. Later, if needed, add a small internal OS shim in `libn2t` (~300–500 LOC) for native `n2t-gui.exe` (SDL3) and `n2t-term.exe` (ConPTY) connecting over SSH/TCP to a Linux/macOS/WSL2 `n2t-server` — avoiding a native Windows server port.
- [ ] **Cross-platform protocol semantics (very future).** The wire encoding is already platform-neutral. When Windows clients are added, decide whether paths, working directories and commands are opaque host-owned strings or normalized, handle Windows drive letters/separators/UTF-16, and check Windows OpenSSH remote shell semantics.

### Distribution and CI

- [x] Update the [archive inputs](tools/dist.sh) for the consolidated documentation.
  Verify both [source packages](docs/guide.md#packaging) and repeat the
  [clean installation tests](tests/test_m7_3_install.sh) before publication.
- [ ] **Prebuilt `libghostty-vt` release artifacts.** Cross-compile `libghostty-vt` in [.github/workflows/release.yml](.github/workflows/release.yml) for common targets (`x86_64-linux-gnu`, `aarch64-linux-gnu`, `aarch64-linux-android`, macOS) and publish tarballs with `.sha256` checksums. Teach the launcher in [tools/dist.sh](tools/dist.sh) to detect the host platform, fetch and verify the matching prebuilt `libghostty-vt` (or use a system `libghostty-vt` package when present), and pass `GHOSTTY=...` to skip Zig compilation—falling back to building from source only when no prebuilt matches.
- [ ] **Reduce source-build dependencies.** Investigate ways to cut down the external packages required to build `n2t` from source—comparing vendoring/bundling lightweight dependencies alongside the source (while keeping archive size and compile times reasonable), making heavy plugin dependencies optional, and shipping prebuilt artifacts for large ones.
- [ ] **Packaging and distribution.** Verify library relocation across platforms, including macOS `@rpath`. Vendor or statically link dependencies that distros rarely ship (Zig 0.17.x, SDL3, CEF). Add macOS app bundles, codesigning and notarization, and a Windows build without GNU Make or pkg-config.
- [ ] **Architectures and CI.** Extend the [macOS core and portable tests](.github/workflows/ci.yml) to the terminal and desktop. Add FreeBSD and native arm64 coverage. Run the tests currently compiled in the Termux container. Test an x86_64 client against an arm64 server over SSH. Check `stdatomic` memory orders and plain-`char` signedness on aarch64.
