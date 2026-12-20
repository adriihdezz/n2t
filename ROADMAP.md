# n2t roadmap

## Active work

- [x] Update `smoke-tabs`, `smoke-picker`, `smoke-ssh-cli` and `smoke-viewer-close`
  for Protocol 1.2. Check [desktop behavior](docs/expected-behavior.md)
  without relying on legacy window titles.
- [x] Implement dynamic desktop window titles in
  [destination.cpp](tools/cli/native/destination.cpp). Check title changes
  when switching tabs and renaming the focused session.

### M7.1 physical and network checks

- [ ] On the original Hyprland desktop load the [Foot profile](contrib/foot.lua). Check the 29 px font and 15 × 37 cells, Gogh colors, selection, block cursor and pointer hiding and restoration. Try each physical Ctrl key with Space then `c`. Check focus, Return to cancel the stop prompt with both sessions intact, then `y` to stop only the selected session.

- [ ] Repeat the red/green full-screen workload with a physical key actuator and display sensor or high-speed camera. Record refresh rate, input and display timestamps, first key after idle and median and p95 over the same six warmups and 20 retained keys. Xvfb stops at framebuffer readback.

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
