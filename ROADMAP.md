# What this app is:

`n2t` is a high-performance, networked, event-based, plugin-driven graphical environment.

A lightweight C server (`n2t-server`) manages persistent plugin sessions, surfaces, and layout/composition trees. Independent plugin clients—written in any language and running either on the same machine or across remote machines—connect to the server, subscribe to input/lifecycle events, and emit hybrid rendering updates. Multiplatform GUI clients (`n2t-gui`) connect to the server to render surfaces locally with **multiplayer screen sharing by default**.

## Architectural Decisions

These are design goals and historical milestones. See the [v0.2 checklist](RELEASE.md) for current integration work and [v0.1.0 stabilization](#v010-stabilization) for the earlier Linux release scope.

- **Core implementation language:** C99/C11 for `n2t-server`, `libn2t`, and `n2t-gui`.
- **Reused personal libraries (vendored into `thirdparty/`):**
  - `flag.h` (`~/code/flag.h`) — CLI flag parsing.
  - `conf.h` (`~/code/conf.h`) — Lua configuration loader.
  - `cum.h` (`~/code/cum.h`) — dynamic arrays and C utility macros.
  - `fstr.h` (`~/code/find`) — fast immutable strings and bit-parallel/Gotoh fuzzy matching (used by the C picker and launcher plugins).
  - `@preview/wired-ieee:1.0.1` (`~/code/wired-ieee`) — Typst template for the architectural decisions paper.
  - `@preview/teletype-rfc:0.1.0` (`~/code/rfc-typst`) — Typst template for the wire protocol RFC.
  - Gogh / base16 palette (`~/code/base16`) — default theme.
- **Hybrid rendering model:**
  - **Vector / text / cell-grid draw commands** for terminals, editors, and UI widgets — tiny bandwidth, crisp client-side GPU HiDPI rendering.
  - **Dirty-rect tiled raster surfaces** for pixel content (images, PDF, CEF web viewer). Producers can pass local shared-memory descriptors or send raw, LZ4 or Zstd tiles. The server copies damaged pixels and delivers raw RGBA8 tiles to viewers.
- **Wire protocol:** Wayland-inspired 12-byte aligned little-endian binary framing, a declarative schema (`protocol/n2t.json`), a code generator (`tools/n2t-gen`), a C SDK (`libn2t`), and generated C, Python and Zig bindings.
- **Multiplatform & multiprotocol GUI client (`n2t-gui`):** C + **SDL3** (`SDL_MAIN_USE_CALLBACKS` for Wayland, X11, macOS, Windows, and Emscripten/WASM compatibility) + GPU rendering + glyph atlas (FreeType/HarfBuzz/`SDL3_ttf`).
- **Transports:**
  - Local Unix domain sockets (+ `memfd`/shm fast-path).
  - SSH stdio transport (`ssh host n2t-bridge`) with zero extra auth setup.
  - Encrypted/authenticated TCP (`libsodium`/Noise or TLS) — works natively over Tailscale/WireGuard/LAN.
  - RFC 6455 WebSocket upgrade on the C server so WASM browser clients speak the exact same binary protocol.
  - Optional `tsnet` Tailscale sidecar adapter later (`contrib/n2t-tsnet`) without pulling a Go runtime into the C server.
- **Windowing & composition:**
  - **Native app tabs:** The CLI coordinates one SDL window with a viewer lease per app tab. Switching tabs attaches the viewer to the selected app while the other sessions keep running. Each tab has independent persistence and shows one app at a time without pane splits.
  - **In-server composition:** Plugins can compose child surfaces for compound apps. The layout plugin supports splits independently of the managed tab workflow.
- **Screen sharing by default:** Multiplayer input by default (all attached clients can interact, with `--read-only` spectator mode) and configurable resize policies (`active-client`, `min`, `fixed-scaled`).
- **Terminal engine:** Pin `ghostty-org/ghostty` (MIT) as a git submodule (`thirdparty/ghostty`) and build `libghostty-vt` via Zig (`-Demit-lib-vt`) behind a clean `vt_backend.h` interface.
- **Research & Typst documentation:** For every major design problem, search and cite relevant systems/academic papers and record the rationale, alternatives, and benchmarks in:
  - `docs/paper/n2t-paper.typ` (IEEE format via `wired-ieee`)
  - `docs/rfc/n2t-protocol.typ` (IETF RFC format via `teletype-rfc`)

## Planned Repository Layout

```text
n2t/
├── Makefile
├── protocol/           # n2t.json schema + generated C/multi-lang protocol specs
├── tools/              # n2t CLI, schema code generator & dev utilities
├── thirdparty/         # flag.h, conf.h, cum.h, fstr.h, ghostty (submodule)
├── libn2t/             # Core C library: framing, draw lists, transport, plugin SDK
├── server/             # n2t-server: event loop, sessions, surfaces, composition, sharing
├── gui/                # n2t-gui: SDL3 desktop + WASM client & hybrid renderer
├── plugins/            # First-party plugins (term, picker, image, imgui, layout, nvim, ...)
├── contrib/            # Optional adapters (e.g. n2t-tsnet Tailscale sidecar)
├── tests/              # Unit, integration, protocol, and benchmark suites
└── docs/
    ├── paper/          # Typst IEEE technical decisions paper + refs.bib
    └── rfc/            # Typst RFC wire protocol specification
```

## Development Workflow

1. Pick one (or 2–3 file-disjoint) todo item(s) below.
2. Run separate `codex exec -s workspace-write` sessions per todo, using only the `job1` and `job2` Codex accounts for workers:
   - **Session 1 (Implement):** Implement the scoped todo cleanly.
   - **Session 2 (Test):** Write and run unit/integration tests verifying the behavior.
   - **Session 3 (Review):** Independent code review; if issues are found, run a focused fix session and re-verify.
3. Perform a brief orchestrator verification, record any research citations in the Typst paper/RFC, mark the todo done, and add follow-up todos as needed.

---

# Todo:

## Phase 0 — Foundation, Vendors, Research & Protocol Schema

- [x] **P0.1 Repo scaffold & vendored personal libraries**: Create directory structure, root `Makefile` (with `all`, `test`, `clean`, strict `-Wall -Wextra` flags, sanitizer targets), and vendor `flag.h`, `conf.h`, `cum.h`, and `fstr.h` into `thirdparty/` with clear attribution/licenses + smoke tests verifying they compile cleanly together.
- [x] **P0.2 Protocol schema & code generator**: Design `protocol/n2t.json` (12-byte little-endian header, handshake/capabilities, surface lifecycle, vector/text/cell-grid draw commands, raster tile/shm updates, input/clipboard/focus/resize/custom events, composition ops) and build `tools/n2t-gen` to generate C headers/codecs (`protocol/n2t_proto.h`, `protocol/n2t_proto.c`).
- [x] **P0.3 Literature research & Typst docs scaffold**: Search and synthesize foundational papers (Plan 9 `/dev/draw` & Rio, X11/Wayland/Waypipe, THINC/RFB/VNC, Mosh/SSP, WebRender/immediate-vs-retained UI, Noise Protocol / SSH / QUIC) and initialize `docs/paper/n2t-paper.typ` (`wired-ieee`), `docs/paper/refs.bib`, and `docs/rfc/n2t-protocol.typ` (`teletype-rfc`), verifying both compile with `typst compile`.

## Phase 1 — `libn2t` Core: Framing, Draw Lists & Transports

- [x] **P1.1 Binary framing & draw-command builder**: Implement `libn2t` stream framing (partial read/write ring buffers, length validation, opcode dispatch), packed draw-command list builder/iterator (`FILL_RECT`, `ROUNDED_RECT`, `LINE`, `CELL_GRID_DELTA`, `TEXT_RUN`, `BLIT_SURFACE`, `CLIP`), and LZ4/Zstd payload compression helpers.
- [x] **P1.2 Local & SSH transports**: Implement transport abstraction (`n2t_transport`) supporting Unix domain sockets with `SCM_RIGHTS` `memfd`/POSIX shm FD passing, raw TCP sockets, and SSH stdio bridge (`n2t-bridge` / `ssh host n2t-bridge`).
- [x] **P1.3 Encrypted TCP & WebSocket transport**: Implement authenticated encryption over TCP (`libsodium` / Noise-style handshake + ChaCha20-Poly1305) and an RFC 6455 binary WebSocket server upgrade/framer so WASM clients share the exact same wire frames.

## Phase 2 — `n2t-server` Core

- [x] **P2.1 Server event loop & connection lifecycle**: Implement `n2t-server` (`epoll`/`poll` non-blocking loop), `flag.h` CLI, `conf.h` Lua configuration, listener multiplexing (Unix + TCP + WebSocket), handshake, and clean client/plugin disconnect handling.
- [x] **P2.2 Persistent sessions, surfaces & composition tree**: Implement persistent surface & session state (survives GUI disconnect/reconnect), retained latest draw-list + raster-tile cache for instant re-attach, and hierarchical surface composition (parent plugins embedding/positioning child surfaces).
- [x] **P2.3 Multiplayer screen sharing & event routing**: Implement multi-client attach to the same surface, multiplayer input fan-in + `--read-only` spectator mode, configurable viewport resize policies (`active-client`, `min`, `fixed-scaled`), focus/clipboard routing, and server-side custom event pub/sub between plugins (e.g., cwd/nvim sync).

## Phase 3 — Multiplatform `n2t-gui` Client (C + SDL3 + WASM)

- [x] **P3.1 SDL3 shell & input pipeline**: Implement `n2t-gui` using SDL3 (`SDL_MAIN_USE_CALLBACKS`), `flag.h` CLI (`--connect`, `--surface`, `--read-only`, `--resize-policy`), `conf.h` config, HiDPI scaling, keyboard/mouse/scroll/IME/clipboard translation to `n2t` events, and Gogh/base16 default palette.
- [x] **P3.2 Hybrid renderer (vector/text/grid + raster tiles/shm)**: Implement GPU-accelerated rendering of all `n2t` draw commands, font loading & glyph atlas (FreeType/HarfBuzz or `SDL3_ttf`), dirty-rect raster texture uploads, and zero-copy local shm/memfd mapping.
- [x] **P3.3 WASM build target & browser loader**: Wire Emscripten/WASM target in `Makefile` (`gui/wasm/`), WebSocket transport adapter for browser builds, and minimal HTML/JS host page (compiled and verified once `emcc` is available).

## Phase 4 — Plugin SDK, `libghostty-vt` Terminal & Picker

- [x] **P4.1 Plugin SDK (`libn2t` C API + multi-language codegen)**: Expose a minimal ergonomic plugin API in `libn2t`, extend `tools/n2t-gen` to emit zero-dependency Python & Zig plugin bindings, and build two tiny demo plugins (C + Python) proving remote/multi-language operation.
- [x] **P4.2 Vendor `libghostty-vt` & VT backend interface**: Add `ghostty-org/ghostty` (MIT) as a pinned git submodule in `thirdparty/ghostty`, wire `zig build -Demit-lib-vt` into the build system, and wrap it behind a clean `plugins/term/vt_backend.h` interface with unit tests.
- [x] **P4.3 `n2t-term` terminal plugin**: Build the networked terminal plugin (PTY spawning, `libghostty-vt` emulation, incremental cell-grid delta emission, cursor/selection/scrollback, mouse/keyboard/focus/OSC52 clipboard, truecolor + Gogh theme, full persistence across GUI detach/reattach).
- [x] **P4.4 `n2t-picker` generic fuzzy picker plugin**: Build a reusable, fast fuzzy-picker plugin backed by Hugo's `fstr.h` (keyboard navigation, live fuzzy scoring, customizable preview pane, returns selected item + modifier action over events).
- [x] **P4.5 Terminal workspace (v0.1 milestone).** The v0.2 workflow moves tabs, the session tree and detach into the shared CLI and SDL viewer. See the [v0.2 checklist](RELEASE.md).

## Phase 5 — Core Utility & Composition Plugins

- [x] **P5.1 `n2t-image` image viewer**: Early raster-surface testbed loading images and streaming via local shm / compressed dirty tiles with pan & zoom.
- [x] **P5.2 `libn2t_ui` immediate-mode GUI helper**: Small reusable C immediate-mode UI library (flex boxes, buttons, text inputs, scrollable lists, modals) emitting `n2t` draw commands.
- [x] **P5.3 `n2t-layout` composable layout orchestrator**: `eqnx`-style declarative/dynamic layout plugin (splits, tabs, floating popups, nested plugin composition).
- [x] **P5.4 `n2t-launcher`**: Fuzzy launcher (`fstr.h`) for configured commands. The v0.2 CLI and session picker provide managed launch, list, attach and detach.

## Phase 6 — Flagship Application Plugins

- [x] **P6.1 `n2t-nvim` Neovim client**: Embed Neovim via MsgPack-RPC and render with `n2t` cell-grid and text commands. The plugin can subscribe to cwd events.
- [x] **P6.2 `n2t-pdf` PDF & live Typst viewer**: Render PDF pages as tiled raster surfaces with smooth zoom/scroll and file-watch live reload (usable to preview `docs/paper/n2t-paper.pdf`).
- [x] **P6.3 `n2t-files` remote file manager**: Fast remote-capable file explorer with keyboard nav, fuzzy filter (`fstr.h`), and raster file previews.
- [x] **P6.4 `n2t-monitor` remote system/cluster monitor**: Lightweight remote telemetry plugin streaming vector sparklines and CPU/RAM/network graphs over minimal bandwidth.
- [x] **P6.5 `n2t-board` multiplayer whiteboard**: Collaborative vector/freehand canvas showcasing default multi-client screen sharing with live concurrent cursors.
- [x] **P6.6 `n2t-web` CEF web viewer**: Off-screen Chromium Embedded Framework plugin streaming dirty-rect raster tiles / local shm frames with input forwarding.

## Phase 7 — Remote Mesh Adapter, Benchmarks & Final Typst Publications

- [x] **P7.1 Optional Tailscale `tsnet` sidecar (`contrib/n2t-tsnet`)**: Small standalone Go bridge exposing a local `n2t-server` socket directly onto a Tailscale tailnet without adding Go to the C core.
- [x] **P7.2 End-to-end benchmarks**: Measure local Unix+shm frame latency, SSH/WAN bandwidth (terminal scroll, Neovim, raster tiles) vs baseline approaches, and memory/CPU overhead; export plots/tables into `docs/paper/`.
- [x] **P7.3 Finalize Typst paper & protocol RFC**: Complete all architectural decision sections, citations, diagrams, and benchmark analysis in `docs/paper/n2t-paper.typ` and `docs/rfc/n2t-protocol.typ`, and compile final PDFs.

### Phase 6 and 7 verification

- `make test smoke` covers the C suites and live PDF reload, file previews, host telemetry, independent whiteboard strokes and Neovim redraws. The monitor reports one Linux host per plugin.
- `make smoke-web` checks sandboxed CEF painting and clicks over tiles and shared memory.
- `make tsnet test-tsnet` builds the optional sidecar and tests local relaying. Live tailnet access remains unverified.
- [Benchmark instructions](tools/bench/README.md) cover Unix, emulated WAN and OpenSSH. The [results](docs/paper/bench-results/) include 54 runs of 30 measured actions. `make docs` builds the [paper](docs/paper/n2t-paper.pdf) and [protocol draft](docs/rfc/n2t-protocol.pdf) under `build/docs`.

## v0.2 handoff — 15 December 2026

Start with the open verification items below. See the [release checklist](RELEASE.md) for individual checks. The v0.1 results farther down are historical.

### Implemented and tested

- [x] **Unified CLI and lifetimes.** Server autostart, launch, list, attach, pin, unpin, stop and shutdown. A named terminal persists by default. Normal last-viewer close, explicit detach, crash grace, expiry and reattachment passed isolated lifecycle tests.
- [x] **Universal tabs.** Replaced the standalone mux with independent app sessions in one SDL window. X11 tests covered same-window switching, detach and restore, and mixed terminal and Files tabs. Per-launch identities prevent a replacement session from inheriting a stale tab.
- [x] **Picker and continue.** Compact fuzzy search modeled on zrun, Running list and Tree previews. Both `-c` and `--continue` restore a live group or relaunch a closed temporary app with its arguments and working directory. Explicitly stopped apps stay stopped. History is host-specific and lasts for the runtime directory’s lifetime.
- [x] **Terminal input.** Reproduced `:q!` becoming `:qq1!` in terminal Neovim. Fixed duplicate physical-key and committed-text delivery. Verified with real Neovim under Xvfb.
- [x] **Network path.** Sparse damage, negotiated adaptive Zstd and remote replay through Unix bridges. All three bridge replay modes reconstructed identical pixels. Real OpenSSH with isolated local endpoints passed headless launch, list, preview, attach, detach, path and persistence checks.
- [x] **Integration checkpoint.** 24 native suites, 5 CLI smoke cases, 7 picker cases and 3 tab cases passed. The local v0.2 candidate passed checksum verification and isolated build and plugin smoke checks. All 15 native executables and CLI support files were staged.

### Verify before publishing v0.2

- [ ] **Final artifact.** Freeze source edits, run `make dist`, verify the SHA-256 file in `build/dist/`, extract into a fresh directory, and run `make -j4 programs test smoke` there. Retest the exact artifact if any sources or tests change during packaging. Record its checksum and results in RELEASE.md.
- [ ] **Desktop and tabs.** Nested Qt Wayland passed two-terminal creation, next/previous and numbered switching in one window. Mixed apps and detach/restore still need Wayland coverage. Rerun `make smoke-tabs smoke-tabs-wayland` after changes. Confirm B1 on the original Hyprland desktop. Check prefix feedback, numbered and next/previous tabs, duplicate selection, Shift+C for a separate window, app exit, confirmed stop and restoring surviving tabs after detach.
- [ ] **Read-only GUI.** Verify that a real SDL viewer cannot inject keyboard, paste, pointer or scroll events. Confirm the controlling viewer still works. Protocol-level read-only attachment already passed.
- [ ] **Remote GUI.** Test Leader+D through SSH, reconnect, and confirm that another host or a read-only attachment opens a separate window. Exercise the optional tsnet bridge on a live tailnet when available.
- [ ] **Recent worker changes.** Review terminal HID handling, SDK address fallback and queued-input fairness, server cropping and slow-viewer behavior. Rerun focused sanitizer checks and verify frame hashes, ACKs and latency under congestion against a fixed baseline.

### After the open checks

- [ ] **Research-led improvements.** Search primary papers on remote display scheduling, damage coalescing and interactive latency. For each proposal, identify a measured n2t problem first. Compare both network legs, connection readiness, p50/p95 input latency, CPU, memory and frame correctness. Record rejected approaches as well as improvements.
- [ ] **Thesis and RFC.** Review the four `docs/paper/review-bs*.typ` supplements, integrate verified decisions and citations into the thesis, reconcile protocol claims with the code and rebuild both PDFs with `make docs`. Keep historical measurements separate from new results.

## v0.2 app sessions

The [quick start](README.md#v02-quick-start) covers the picker, keyboard shortcuts, persistence and SSH. The [release checklist](RELEASE.md#v02-release-checklist) tracks CLI, picker and viewer integration. The supervisor owns each managed app process. The CLI holds a viewer lease for every tab and explicitly detaching a window pins its sessions. Reattaching restores surviving tabs in their saved order. A new session that reuses a stopped app’s name and ID stays out of the group.

The optional CEF browser joins the same workflow through `n2t web URL` or the picker. See [web setup](plugins/web/README.md) for sandbox requirements.

Run `make smoke-cli smoke-picker smoke-tabs smoke-terminal` to check the session lifecycle, picker previews, tab shortcuts and terminal input. The GUI checks use Xvfb.

## v0.1.0 stabilization

The [local Linux source release](RELEASE.md#n2t-v010-release-candidate) targets protocol 1.0 and the C, Python and Zig bindings. Sessions live in server memory. Viewer detach preserves a running producer's surfaces. Producer disconnect destroys them.

- [x] **Native SDK and transport.** Check the exact HELLO_ACK role, capability limits and commit flags. Enforce one n2t frame per WebSocket binary message and bound fragments during reassembly. Peek at the HTTP upgrade response in chunks with socket `MSG_PEEK` and consume through the header terminator so trailing frames stay visible to `poll()`. Check input between queued writes. Linux SSH cleanup can wake on child exit via pidfd.
- [x] **Retained rendering.** Stage split draw lists and raster writes together until commit. Clear stale pixels on resize. Read contiguous shared-memory damage as one range and preserve staging on read failure. Send bounded raster damage to caught-up viewers with a valid acknowledged base. Keep full snapshots for attachment and catch-up.
- [x] **Terminal and mux.** Use Ghostty's focus and bracketed paste modes. Suppress text paired with consumed prefix commands, including unbound keys and HID usage zero. B1 remains open on the affected desktop.
- [x] **Pre-release verification.** The extracted preview passed the local C and GUI checks, and the sidecar retry was confirmed by `/tmp/n2t-ts-release-ok`. The final archive rerun is pending. Live tailnet access and the original B1 desktop still need verification.

### Evidence and measurements

- `/tmp/n2t-dist-pre.log` records 24 passing C suites, CEF painting and clicks over tiles and shared memory, and five passing terminal smoke cases each on X11 and nested Wayland. The initial sidecar build failed during Go VCS stamping. The sidecar build and local tests passed in an isolated `/tmp` copy with `-buildvcs=false`.
- `/tmp/n2t-san-4.log` records nine passing ASan/UBSan suites, including SDK, WebSocket, transport, scene and server checks. The focused reviews had sandbox restrictions and ran with leak detection disabled where reported.
- `/tmp/n2t-legacy2.log` and `/tmp/n2t-ssh2.log` record 12 local and emulated WAN cases and six OpenSSH WAN cases, respectively. Each case measured three actions in one trial. Both runs wrote JSON, Typst and PDF results under `/tmp`.
- Focused reviews reported no regressions. Raster replay covered ACKs, skipped updates, stale dimensions, concurrent viewers and reconnects (`/tmp/n2t-perf1damage.result`). The SDK review verified `poll()` readiness for a coalesced first WebSocket message, split headers, pipes, timeouts and write backpressure, with TCP loopback and descriptor passing blocked by the sandbox (`/tmp/n2t-perf2latency.result`). The UI review covered mixed raster and draw commits, Ghostty focus and paste, and HID-zero prefix handling (`/tmp/n2t-st4-ui.result`).

The [architecture thesis](docs/paper/n2t-paper.typ) records design decisions and tradeoffs separately from the [wire specification](docs/rfc/n2t-protocol.typ). P7.2 remains historical evidence from before stabilization. The newer comparisons use a saved local source baseline that already includes earlier fixes.

- [Two-leg benchmark](tools/bench/PATHBENCH.md) — `pathbench.py` compares two C servers with headless peers, checks reconstructed pixels and text, and records readiness, directional stream bytes and input-to-commit latency. See the [release measurements](RELEASE.md#local-measurements).
- [SDK microbenchmark](tools/bench/sdkbench.c) — isolates a preloaded WebSocket upgrade and delivery of a ready key event with and without queued output. These local operations exclude DNS, network setup and display latency.

## Errors/Bugs/Issues

Run `make smoke-terminal` for the X11 GUI regressions. Run `make smoke-terminal-wayland` for the same checks through SDL's Wayland backend. Both use a private Xvfb display, xauth, libXtst, ImageMagick, the SDL software renderer, a local server, and a scripted PTY shell. The Wayland target also needs Qt 6's `qml6` and Qt Wayland Compositor.

- [ ] **B1 — New-tab shortcut on the affected desktop.** Confirm `Ctrl+Space`, then `c` on the original Hyprland desktop. The v0.1 mux shortcut passed X11 and nested Wayland checks with both Ctrl keys. For v0.2, new terminal tabs passed on X11 and nested Qt Wayland under Xvfb. Separate windows (`Shift+c`) have X11 coverage only.
- [x] **B2 — Mux tree picker (v0.1).** Covered by the historical mux unit and GUI tests. The v0.2 session tree and preview are tracked in the release checklist.
- [x] **B3 — Terminal output disappears.** Reproduced with `ls` followed by Enter. The GUI and server retain the latest draw list, so sending only changed rows lost earlier output. The standalone terminal now sends a complete visible grid when the view changes. Regression tests verify retained rows, idle frames, and GUI reattachment.
- [x] **B4 — Neovim loses unchanged cells.** Each redraw now includes the full grid. The live editor test checks all 480 cells after typing.
- [x] **B5 — Raster updates race viewport shrink.** Scene tests cover stale tiles and shared-memory damage through the next commit.
- [x] **B6 — Whiteboard strokes interfere.** Separate pens track each viewer. Tests cover interleaved drags, disconnects and focus loss in composed surfaces.

## Configuration migration

- [ ] Import my tmux and foot settings into n2t. Review my dotfiles for other relevant configurations to import, map compatible settings to n2t, and document unsupported options.
