# n2t roadmap

## Immediate priorities

The maintainer lifted the temporary feature freeze at `46ce240`. See the [stabilization status](docs/stabilization.md) for validation results and remaining limitations.

### 1. Improve automatic remote H.264 selection

- [x] [PR #2](https://github.com/hugoocoto/n2t/pull/2) merged. The [pressure check](server/n2t_server.c) now admits sustained partial motion when exact delivery falls behind. Diagnostics distinguish ineligible frames from narrow, partial and broad motion. `age` is diagnostic only.
- [x] Add [selection tests](tests/test_server_pressure.c) for partial and full-screen motion on fast and constrained links. Replay Balatro over SSH and confirm [encode and presentation](docs/pipelines.md#optional-remote-h264). Keep text and static content exact and verify exact recovery after motion stops or the helper fails.

### 2. Make plugins easy to install and build

- [x] Start with the [video helper](video/README.md). Bundle plugins by default where supported and cleared for distribution.
- [x] Build and install the video helper from bundled source with `n2t install video` without a checkout or manual cache copying.
- [x] Preserve the installed video helper across launcher upgrades. Verify discovery on fresh installs and upgrades with [local viewer and OpenSSH server probes](tests/test_binary_install.sh).
- [x] Add [native CLI tests](tests/native/cli_video.sh) for bundled and user video helper discovery before and after successful and failed installs.
- [x] Run the full native CLI suite on an unrestricted host. Passed on `debian`.

## Linux desktop recovery

Managed Linux desktops now try GPU delivery for the standard Wayland bridge and a compatible local writer. Keep raster fallback, the `N2T_GPU_LINK=0` override and explicit opt-in for standalone peers. Prioritize recovery over further performance tuning.

Limit each run to **30 minutes including recovery and cleanup**. Review the
[recovery audit](docs/recovery-audit.md), [endurance history](docs/endurance.md)
and [hardware gaps](docs/gpu-coverage.md) when assessing release readiness.

Use the [desktop checklist](docs/expected-behavior.md) for regressions.
Include results in a [GitHub pull request against `main`](CONTRIBUTING.md#submit-a-change).

### Completed validation

- [x] Verify multi-character UTF-8 commits and AltGr symbols in a live GTK 4 X11 application. All 48 full-buffer comparisons matched exactly across Arch and Debian as the keyboard layout switched from Spanish to German and back to Spanish.
- [x] Exhaust the finite pool of spare X11 keycodes. On `debian` with Xvfb, exhausting all 19 spares logged a warning and dropped U+4E13 and U+4E14. Reusing a spare and typing a mapped key both worked.
- [x] Rerun the full headless suites on a host with unrestricted Unix sockets and peer credentials. Passed on `debian`.
- [x] Verify default DMA-BUF delivery from the Wayland bridge to the local writer on Intel UHD and NVIDIA RTX 2050. In managed sessions, frames continued changing during raster fallback after an injected release failure. GPU delivery resumed in 1.146 s on Intel and 1.141 s on NVIDIA. No physical GPU reset was tested.

## Work after stabilization

### Code size and simplification reviews

- [x] Record the [component baseline](docs/code-size.md) at `169ffcb`. Production totaled 43,725 handwritten LOC across 137 files. The picker accounted for 3,623 LOC including `picker_ui.inc`.
- [ ] Review duplicate logic across server, CLI, GUI and plugins. Count net savings across libraries and callers and keep error handling and coverage intact.
- [ ] Compare the picker in refactored C, C++17 and Odin or Zig. Keep the C ABI, run the same [unit](tests/test_picker.c) and [integration](tests/native/picker.cpp) tests and count bindings and shared helpers. Compare maintainability, build time, binary size and runtime.

### Local games and mixed viewers

The [local graphics measurements](docs/research.md#local-games-and-mixed-viewers)
favor scheduled GPU delivery. In 30 fixed-rate pairs median response fell
from 109.1 to 31.8 ms, while idle p99 gaps grew from 71.3 to 83.8 ms.

1. Trace startup stalls separately from settled playback. Match browser submissions, Wayland commits, GPU releases and presents. Measure marker overhead before changing pacing.
2. Check failed imports and raster uploads on real drivers through expose, partial repair and retry. Compare [renderer tests](tests/test_gui.c) and [integrated recovery](docs/recovery-review.md#final-integration).
3. Measure hybrid power use and return to idle, suspend without the discrete card and Kdenlive launch. Verify physical response in Balatro and Helium.
4. Compare independent spectator delivery with shared replay. Check paused joins, stalled readers and CPU versus bandwidth limits. Preserve local input latency and exact recovery.

### Remote video priorities

**Target 60 distinct presentations per second during continuous 1080p motion over two-host SSH.**
The [22 December trials](docs/remote-game-streaming.md#what-the-current-h264-experiments-test)
measured five-second windows before presentation. The [four RGB minute runs](docs/remote-game-benchmark.md#host-source-timing-and-four-rgb-minute-runs)
measured after SDL presentation and reached 43.33–44.23 fps. Keep the timing modes separate.

1. Fix source pacing for the 60 fps target. Compare fixed 60 Hz input with live ticks, surface updates and bridge submissions over matching windows.
2. Trace each frame through encode, credit, SSH, decode and present. Compare adaptive, early and [timed overlap](docs/remote-game-benchmark.md#timed-adaptive-wake). Sweep 1/2/3/4/6 credits on fixed replay and stop when frame age rises.
3. Profile GPU copies and test direct capture and import with color, synchronization and fallback checks.
4. Compare NVENC P1 and P4 at matched quality and traffic. Check encode tails, packet sizes, PSNR and pan fidelity.
5. Repeat [GOP 60 versus on-demand IDRs](docs/remote-game-benchmark.md#software-gop-60-versus-on-demand-idrs) on SSH hardware. Measure repair traffic and delay after reset and verify exact fallback.
6. Apply the [validation gates](docs/remote-game-streaming.md#experiment-order-and-decision-gates) before tuning constrained links or changing transport. Preserve SSH and lossless replay.

Report missed 16.67 ms slots, longest streak, rolling one-second minimum,
p95/p99 gaps, holds, frame age and input tails. Separate startup, idle and
recovery. Verify scanout independently. The [existing probe](docs/remote-game-benchmark.md#ssh-video-probe)
checks 57 distinct fps in each of ten trials and cannot establish sustained 60 fps.

**Optional future research (low priority)**

- Compare concurrent 5 s and 60 s SSH hardware video benchmarks under changing network conditions. Verify overlap and repeat each run in isolation to distinguish shared CPU, GPU and network contention from link changes.
- Extend item 5 on SSH hardware runs by comparing infinite GOP with on-demand IDRs against GOP 60. Measure sustained FPS, bandwidth, frame time spikes and recovery after a decoder reset.

### M7.1 physical and network checks

- [x] Verify the [Foot profile](contrib/foot.lua) on the original Hyprland desktop. The 29 px font, 15 × 37 cells, sampled Gogh colors, selection and block cursor matched. Typing hid the pointer and motion restored it. A separate Xvfb check verified all 16 palette colors. Injecting Ctrl+Space then `c` through SDL opened and focused tab 2 with either Ctrl key. Return canceled the stop prompt with both sessions and the selected tab intact. Confirming with `y` stopped only the selected session and restored focus to the original tab. Physical Ctrl actuation remains unverified.

- [ ] Repeat the red/green full-screen workload with a physical key actuator and display sensor or high-speed camera. Record refresh rate, input and display timestamps, first key after idle and median and p95 over the same six warmups and 20 retained keys. Check camera frame alignment and uncertainty using [Friston and Steed](https://veiv.cs.ucl.ac.uk/people/students/105-publications/publications-2014/408-measuring-latency-in-virtual-environments.html). Xvfb stops at framebuffer readback.

- [x] Verify two-host SSH reconnection from Arch to Debian over a Wi-Fi LAN. Mean RTT was 4.289 ms across 30 pings (trial means 3.945–4.535 ms). Both viewers reconnected in all three trials. After the proxy restored connectivity, terminal content returned in 561.76–658.55 ms for the writer and 555.39–1,043.25 ms for the spectator. Session IDs, launch IDs and shell PIDs stayed unchanged. The spectator stayed read-only and the writer could still send input.

- [x] Restore the writer's tabs and active selection on SSH reconnect. Both `work` and `mnt` survived all three Arch-to-Debian LAN retests after a 600 ms interruption, including one with the spectator capped at 8 KiB/s. The writer's first command reached the still-active `mnt` shell, and both tabs accepted input after switching. Session IDs, launch IDs and shell PIDs matched across reconnects. The spectator reconnected and rejected input. After connectivity returned, terminal content recovered in 844.72–904.86 ms for the writer and 886.00–1,472.13 ms for the spectator. Mean RTT was 17.350 ms across 30 pings.

- [ ] On a real WAN SSH host, open a terminal, add a second viewer, interrupt and restore connectivity, then check session identity, tab state, read-only behavior and continued input. Record path, RTT, recovery time and each viewer's traffic. Repeat with a slow peer. LAN and local namespace tests do not establish WAN reachability or recovery.

For shipped desktop behavior and configuration see the [guide](docs/guide.md) and [display pipelines](docs/pipelines.md).

### Desktop features

- [x] **Terminal activity.** When tools support OSC 7501, show status badges in tabs and let users filter the overview to jobs that need attention.
- [x] **Terminal automation.** Let authorized scripts read terminal output with `n2t capture`, wait for a condition with `n2t wait`, get a command’s exit status with `n2t run --wait`, and follow session changes with `n2t events --json`. Support a `--json` flag on every command output intended for scripting.
- [x] **Remote file drop and image paste.** On an explicit drop or paste, confirm the SSH destination, upload the file or screenshot to a private temporary directory and insert its shell-quoted path. Limit transfer size and clean up temporary files.
- [x] **Cross-host session search.** Show local sessions immediately and search only SSH hosts the user opts into. Label results by host and keep the picker responsive when a host is offline.
- [x] **Text selection auto-scroll.** Scroll automatically when the user drags at or beyond the top or bottom of the viewport. Keep the original selection anchor and extend the selection through newly revealed text without restarting the drag.
- [x] **Capabilities inspection.** Add `n2t capabilities` to report protocol/wire capabilities (such as `DRAW_ZSTD`, `SHM`, `COMPOSE` and `DESKTOP_OUTPUT`) and runtime graphics/video support (GPU/EGL/DMA-BUF link and H.264 encode/decode). Add `n2t capabilities check <host>` to compare what is available between client and remote host, and support `--json` output for scripting.
- [x] **Pop out tab to a new GUI window.** Add a GUI command (complementing `Leader+Shift+d`) that detaches the active tab and opens it in a new GUI window while keeping the remaining tabs in the original window. Support both writable and read-only tabs.
- [x] **TUI viewer (`n2t-tui`).** Add a terminal-based viewer plugin (`--viewer tui`, advertising `DRAW_LIST` without `RASTER_TILE`) that renders draw-list apps such as terminals over ANSI/truecolor and displays a clear error/placeholder when viewing graphical surfaces.

- [x] **Desktop entry.** `n2t install desktop` installs the desktop entry and
  icon for the current user. The SDL viewer and connect picker both report
  `n2t` for Wayland `app_id` and X11 `WM_CLASS`. On the live Hyprland desktop,
  both native Wayland windows also reported `n2t` for `class` and `initialClass`.
- [ ] **Follow mode.** Decide whether to support it. Define consent,
  privacy, input authority and how either participant can exit.
- [ ] **Animations.** Once core functionality is complete, consider optional
  Lua-controlled transitions for Overview, group switches and dialogs.

## Research priorities

Use the [research proposals and comparison protocol](docs/research.md) for
methods and sources. Start with idle input through SDL, ACK and presentation.
Then test background redraw contention, stalled previews, clipboard focus
races and synchronized terminal updates. Keep speculative echo offline.
Measure loss before evaluating QUIC, and scroll traffic before adding CopyRect.

- [ ] Investigate and reduce per-frame CPU usage in `n2t-sdl`: reports show about
  40% CPU at 60 FPS during active terminal updates despite 0 FPS idle. Check for
  full-screen redraws, uncached glyph rendering and software renderer fallback.

Compare [Runara](https://github.com/cococry/runara) batching and damage handling
against the existing GUI with paired frame time and CPU/GPU measurements.

## Cross-platform support and packaging

- [x] **Simpler README install.** Shorten the [README quick start](README.md#quick-start) to a one-line `curl`, `chmod` and `./n2t` command without the `sha256sum` step; keep the checksummed verification instructions in the [guide](docs/guide.md#quick-start).
- [ ] Build and run the headless suites on native macOS and BSD. Verify [Unix peer credentials](server/n2t_server.c). Document gaps or add equivalents for Linux terminal cwd, pidfd and subreaper support.
- [x] Add [CI coverage](.github/workflows/ci.yml) for Linux arm64, FreeBSD 15.1, Termux and macOS portable, terminal, GUI and picker tests.
- [ ] Extend macOS CI to the desktop.
- [ ] Check x86_64 to arm64 SSH interoperability. Audit atomic memory ordering and plain `char` signedness on arm64.
- [ ] Verify both [source packages](docs/guide.md#packaging) and repeat [clean installation tests](tests/test_m7_3_install.sh) before publication. Check library relocation and add signed, notarized macOS app bundles.
- [ ] Automatically select matching prebuilt Ghostty libraries for Linux, Android and macOS. Verify checksums before use and keep source builds available. Compare optional plugins and vendoring for build time and archive size.
- [ ] Defer Windows client work. Before a port, settle host path encoding, shell arguments and OpenSSH behavior. Support Windows builds without GNU Make or pkg-config. Keep the server on POSIX.

## Android viewer (alpha)

- [x] **Alpha native Android viewer (`android/`).** Kotlin + NDK `libn2t` (`arm64-v8a`), Dark Mirror theme and icon, Keystore-encrypted host profiles, standalone session picker, built-in `n2t pair` TUI/GUI with 1-scan SSH key enrollment, embedded SSH (`n2t bridge` and `n2t desktop-stdio`), logical DPI scaling, pinch-to-zoom/pan, Trackpad mode, auto-reconnect, and mobile gesture engine.
- [x] **Gesture-first navigation instead of buttons.** Replace navigation buttons with fluid mobile gestures for opening tabs, switching tabs, opening the Overview, and navigating a gesture-based session tree, keeping the UI simple and pleasant on mobile.
- [x] **Replace all Leader commands with direct gestures or easy-to-click buttons.** Eliminate needing `Leader` (`Ctrl+Space`) key chords on mobile so every workspace action is reachable through a direct gesture or an easy-to-tap button.
- [x] **Allow screenshots in viewer sessions.** Restrict `FLAG_SECURE` to credential/pairing screens instead of blocking screenshots across the entire app (`MainActivity.kt`).
- [x] **Preserve system keyboard layout, suggestions and autocorrection.** Remove `TYPE_TEXT_VARIATION_VISIBLE_PASSWORD` / `TYPE_TEXT_FLAG_NO_SUGGESTIONS` from `ViewerSurface.onCreateInputConnection` and support IME composing/replacement cleanly so the user's normal keyboard layout, suggestions, and autocorrection work when enabled on the device.
- [ ] **Measure and reduce key-to-screen typing latency.** Profile end-to-end keystroke-to-presentation delay on Android (IME -> JNI -> JSch socket / `TCP_NODELAY` -> `socketpair` -> SSH -> `n2t desktop-stdio` -> `FRAME_COMMIT` -> `SurfaceView`) to separate SSH network RTT from viewer/pump overhead and eliminate unnecessary buffering or polling delay.
- [ ] **Graphical app keyboard input on Android.** From the mobile viewer, keyboard input is not read when connected to a graphical app such as Helium running alongside the server on an Arch Linux laptop; touch input works as expected. Fix keyboard delivery for graphical apps while preserving touch input.
- [x] **Trackpad pointer arrow cursor and in-app bug report.** Replace the placeholder circle cursor in Trackpad mode with a classic pointer arrow (hotspot at tip) and add a privacy-safe in-app bug report mirroring `n2t --report`.
