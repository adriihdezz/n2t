# What this app is:

`n2t` is a high-performance, networked, event-based, plugin-driven graphical environment.

A lightweight C server (`n2t-server`) manages persistent plugin sessions, surfaces, and layout/composition trees. Independent plugin clients—written in any language and running either on the same machine or across remote machines—connect to the server, subscribe to input/lifecycle events, and emit hybrid rendering updates. Multiplatform GUI clients (`n2t-gui`) connect to the server to render surfaces locally with **multiplayer screen sharing by default**.

## Architectural Decisions

These are design goals and historical milestones. See the [v0.2 checklist](#v02-release-checklist) for past archive verification and [v0.1.0 stabilization](#v010-stabilization) for the earlier Linux release scope.

**Missing release files, 16 December 2026.** Both tarballs passed checksum checks before `build/dist` disappeared. Neither archive nor its checksum file is currently available here. The v0.2.0 digest below survives in this record. No v0.1.0 digest was recovered. All eight local v0.2.0 test captures differed from the recorded hash. Seek independent backups of both pairs before publication. See [recovery and cleanup](docs/packaging.md#release-recovery-and-cleanup).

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
- **Wire protocol:** Wayland-inspired 12-byte aligned little-endian binary framing, a declarative schema (`protocol/n2t.json`), a code generator (`tools/n2t-gen`), a C SDK (`libn2t`), and generated C, Lua and Zig bindings.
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

- [x] **P4.1 Plugin SDK (`libn2t` C API + multi-language codegen)**: Expose a minimal ergonomic plugin API in `libn2t`, extend `tools/n2t-gen` to emit Lua and Zig wire codecs, and build two tiny demo plugins (C + Lua) proving remote/multi-language operation.
- [x] **P4.2 Vendor `libghostty-vt` & VT backend interface**: Add `ghostty-org/ghostty` (MIT) as a pinned git submodule in `thirdparty/ghostty`, wire `zig build -Demit-lib-vt` into the build system, and wrap it behind a clean `plugins/term/vt_backend.h` interface with unit tests.
- [x] **P4.3 `n2t-term` terminal plugin**: Build the networked terminal plugin (PTY spawning, `libghostty-vt` emulation, incremental cell-grid delta emission, cursor/selection/scrollback, mouse/keyboard/focus/OSC52 clipboard, truecolor + Gogh theme, full persistence across GUI detach/reattach).
- [x] **P4.4 `n2t-picker` generic fuzzy picker plugin**: Build a reusable, fast fuzzy-picker plugin backed by Hugo's `fstr.h` (keyboard navigation, live fuzzy scoring, customizable preview pane, returns selected item + modifier action over events).
- [x] **P4.5 Terminal workspace (v0.1 milestone).** The v0.2 workflow moves tabs, the session tree and detach into the shared CLI and SDL viewer. See the [v0.2 checklist](#v02-release-checklist).

## Phase 5 — Core Utility & Composition Plugins

- [x] **P5.1 `n2t-image` image viewer**: Early raster-surface testbed loading images and streaming via local shm / compressed dirty tiles with pan & zoom.
- [x] **P5.2 `libn2t_ui` immediate-mode GUI helper**: Small reusable C immediate-mode UI library (flex boxes, buttons, text inputs, scrollable lists, modals) emitting `n2t` draw commands.
- [x] **P5.3 `n2t-layout` composable layout orchestrator**: `eqnx`-style declarative/dynamic layout plugin (splits, tabs, floating popups, nested plugin composition).
- [x] **P5.4 `n2t-launcher`**: Fuzzy launcher (`fstr.h`) for configured commands. The v0.2 CLI and session picker provide managed launch, list, attach and detach.

## Phase 6 — Flagship Application Plugins

- [x] **P6.1 `n2t-nvim` Neovim client**: Embed Neovim via MsgPack-RPC and render with `n2t` cell-grid and text commands. The plugin can subscribe to cwd events.
- [x] **P6.2 `n2t-pdf` PDF & live Typst viewer**: Render PDF pages as tiled raster surfaces with smooth zoom/scroll and file-watch live reload (usable to preview `docs/paper/n2t-paper.pdf`).
- [x] **P6.3 `n2t-files` remote file manager**: Fast remote-capable file explorer with keyboard nav, fuzzy filter (`fstr.h`), and raster file previews.
- [x] **P6.4 System monitor.** Retired in B13.
- [x] **P6.5 `n2t-board` multiplayer whiteboard**: Collaborative vector/freehand canvas showcasing default multi-client screen sharing with live concurrent cursors.
- [x] **P6.6 `n2t-web` CEF web viewer**: Off-screen Chromium Embedded Framework plugin streaming dirty-rect raster tiles / local shm frames with input forwarding.

## Phase 7 — Remote Mesh Adapter, Benchmarks & Final Typst Publications

- [x] **P7.1 Optional Tailscale `tsnet` sidecar (`contrib/n2t-tsnet`)**: Small standalone Go bridge exposing a local `n2t-server` socket directly onto a Tailscale tailnet without adding Go to the C core.
- [x] **P7.2 End-to-end benchmarks**: Measure local Unix+shm frame latency, SSH/WAN bandwidth (terminal scroll, Neovim, raster tiles) vs baseline approaches, and memory/CPU overhead; export plots/tables into `docs/paper/`.
- [x] **P7.3 Finalize Typst paper & protocol RFC**: Complete all architectural decision sections, citations, diagrams, and benchmark analysis in `docs/paper/n2t-paper.typ` and `docs/rfc/n2t-protocol.typ`, and compile final PDFs.

### Phase 6 and 7 verification

- `make test smoke` covers the C suites and live PDF reload, file previews, independent whiteboard strokes and Neovim redraws.
- `make smoke-web` checks sandboxed CEF painting and clicks over tiles and shared memory.
- `make tsnet test-tsnet` builds the optional sidecar and tests local relaying. Live tailnet access remains unverified.
- [Benchmark instructions](tools/bench/README.md) cover Unix, emulated WAN and OpenSSH. The [results](docs/paper/bench-results/) include 54 runs of 30 measured actions. `make docs` builds the [paper](docs/paper/n2t-paper.pdf) and [protocol draft](docs/rfc/n2t-protocol.pdf) under `build/docs`.

## v0.3 working tree — 16 December 2026

The [thesis](docs/paper/n2t-paper.pdf) records the workloads and limits. These changes are unreleased.

- [x] **Interactive SSH login.** [`n2t connect`](docs/guide.md#persistence-and-ssh) opens a local SDL login window and lets OpenSSH request confirmation or a masked answer before opening the remote picker. Management and display channels reuse a private socket for the exact destination. Run [`make smoke-connect`](tests/native/connect.cpp) with Xvfb and a local OpenSSH server executable.
- [x] **Managed SSH reconnect.** An active tab keeps its lease and window, drops queued input and checks the original launch before reattaching. Up to four retries follow reported transport loss. [Local OpenSSH tests](tests/native/ssh_cli.cpp) cover writer and spectator recovery, replacement rejection, cancellation, deferred release and manual reattachment after exhaustion. [Tab navigation](tools/cli/native/test_cli.cpp) now ignores failed remote lookups during recovery. In a stalled Tree trial, detach dropped from 15.15 to 2.11 seconds. The [two-second lookup timeout](docs/guide.md#persistence-and-ssh) can affect slow hosts. Silent outages still depend on SSH detecting failure.
- [x] **Terminal grid validation.** Skip unused fields while retaining length and UTF-8 checks in the [draw validator](libn2t/n2t_draw.c). In two series of nine paired trials with dense 120 × 40 ASCII grids on pipes, median server CPU per commit fell from 118.80 to 108.90 µs and from 123.55 to 112.49 µs with one viewer. Three-viewer results varied more (222.30 to 218.65 µs and 232.19 to 222.71 µs). [Framing tests](tests/test_framing.c) now check the cell layout against the generated decoder.
- [x] **Key to visible pixel.** [`make bench-visible`](tools/bench/native/README.md#terminal-key-to-visible-pixel) measures XTEST to Xvfb readback. For full-terminal color changes, three runs of 100 keys each gave per-run medians of 11.81–28.11 ms over Unix and 15.23–30.13 ms over local SSH. The direct Xlib control varied from 0.30 to 0.76 ms. Run order and host variation preclude a stable SSH cost estimate.
- [x] **Viewer experiments.** Kept the one-millisecond sleep. Socket polling saved a median 0.311 ms across 1,600 matched key pairs but raised visible p95 in six of eight runs, including every local SSH run. In a separate X11 software test, disabling SDL framebuffer acceleration improved p95 in four pairs and the median in only two.
- [x] **Idle terminal.** On software Xvfb, one managed viewer used 3.35–4.31% of one core and two together used 6.72–7.03%. The [native probe](tools/bench/native/README.md#terminal-key-to-visible-pixel) now measures one local viewer with `build/bench/visible idle`. Separate trials rejected both longer waits after quiet periods. A 4 ms socket poll delayed first-key dispatch and a 2 ms SDL wait delayed unsolicited SSH output.
- [x] **Viewer startup.** In six warm-cache attaches per setting on Xvfb, median time to visible content was 466 ms at defaults and 487 ms with `SDL_RENDER_DRIVER=software`. Also setting `SDL_FRAMEBUFFER_ACCELERATION=0` reduced it to 172 ms but prevented startup on nested Wayland. Both displays used llvmpipe. Keep the viewer defaults.
- [x] **Launch failures.** The [supervisor](tools/cli/native/manager.cpp) can wake on plugin exit while preserving the 80 ms startup check. Across 12 pairs, median failure time for `/bin/false` fell from 91.06 to 13.74 ms. Successful detached launches stayed near 140 ms. Accepting the first frame incorrectly admitted 36 of 36 short-lived launches.
- [x] **SSH sharing.** The [OpenSSH regression](tests/native/ssh_cli.cpp) verifies management and viewer channels over one persistent master. Both attach roles received frames after removal of the fixture key. After master shutdown both paths failed authentication without that key. The [guide](docs/guide.md#persistence-and-ssh) describes optional sharing. Interactive passwords and idle expiry remain untested here.
- [x] **Benchmark baseline.** The [reconstruction patch](tools/bench/baseline.patch) now reverses both grid validation and SSH transport changes. Run `bash tools/bench/build-pair.sh` from the current tree. Any alternate input must match this patch, including the optimized validator and SSH control path support. Two builds matched the original 35-file pin and produced byte-identical manifests, servers, pipe servers and SDK archives for each role.
- [x] **Source capture.** [Packaging checks](docs/packaging.md) cover untracked sources, generated bindings, native benchmarks and pinned Ghostty. `make dist` writes `n2t-snapshot.tar.gz` and `n2t-snapshot.tar.gz.sha256` under `DIST_DIR` (default `build/dist`) and refuses to replace either. The archive extracts into `n2t-snapshot/`.
- [x] **Private beta.** [`make package`](docs/packaging.md#private-beta-zip) creates `build/n2t-source.zip`. [Collaborators](COLLABORATORS.md) fetch pinned Ghostty separately and send patches by email against the identified ZIP.
- [x] **Cleanup scope.** The old recipe selected all of `build` and `tests/bin` even with overrides. Simulated removal now selects listed outputs in the configured directories and excludes `dist`. The cause of the missing archives remains unknown.
- [ ] Before publication, review source tracking and the Ghostty pin, assign a fresh release version and repeat the manifest and checksum checks. Measure recovery and key latency on a real network and physical display.

## v0.2 handoff — 15 December 2026

The [release checklist](#v02-release-checklist) records the frozen Tk build and outstanding publication checks. The current checkout uses the native picker.

### App sessions

The [quick start](docs/guide.md#quick-start) covers the picker, keyboard shortcuts, persistence and SSH. A managed SDL window groups independent app sessions as tabs. Each tab has its own persistence setting. Only the active app renders and receives input while the others keep running. The supervisor owns each managed app process. The CLI holds a viewer lease for every tab and explicitly detaching a window pins its sessions. Reattaching restores surviving tabs in their saved order. Per-launch identities prevent stale tabs. A new session that reuses a stopped app’s name and ID stays out of the group.

The optional CEF browser joins the same workflow through `n2t web URL` or the picker. See [web setup](plugins/web/README.md) for sandbox requirements.

Run `make smoke-cli smoke-picker smoke-tabs smoke-terminal` to check the session lifecycle, picker previews, tab shortcuts and terminal input. The GUI checks use Xvfb.

### After the frozen v0.2 archive

- [x] **Local tsnet reconnect.** The [loopback-only test](contrib/n2t-tsnet/README.md#local-integration-test) passed three consecutive runs with two temporary nodes and local control and DERP servers. Both connections negotiated capabilities and exchanged ping/pong. Client IDs 1 and 2 shared a single server slot in succession after half-close and EOF. Production authentication, access rules and replay payloads remain untested.
- [x] **Native tools and Lua bindings.** The CLI, local manager, tab coordinator and benchmark drivers build as native programs. The Lua schema generator also produces a Lua codec for the second demo and headless tests. See [verification](docs/guide.md#development-and-verification).

- [x] **Shared native text grid.** [Immediate-mode controls](plugins/imgui/n2t_ui.h) and [grid helpers](plugins/imgui/n2t_grid.h) use the terminal profile. Neovim, picker lists, Tree, app labels and the tab strip previously mixed independent cell defaults, row-based font estimates and per-app font selection. The active tab now changes background without adding brackets. See the [architecture thesis](docs/paper/n2t-paper.pdf) for layout and reattachment limits.
  - [x] Under Xvfb with software rendering, compared terminal, Neovim, tabs, All, Running and both Tree views at the defaults (16 px, 10 × 20) and with the local Iosevka NFM profile (29 px, 15 × 37). Switching from terminal to Neovim and back reused the tab glyph texture. Selection moved without shifting the labels.
- [x] **Tree previews and cursor contrast.** Both Tree views scale a cached native rendering. The terminal draws an opaque block cursor with contrasting text and restores the previous cell on movement. See the [preview](tests/native/picker.cpp) and [VT](tests/test_vt_backend.c) checks.
- [x] **Native picker.** C handles the SDL3 window, n2t rendering and fuzzy search with `picker_core.c` and `fstr.h`. The native CLI supplies a grouped session snapshot and dispatches actions. F5 refreshes the list. Only Tree streams live read-only previews through the n2t renderer.
- [x] **[Native picker verification](tests/native/picker.cpp).** Under Xvfb, all eight `smoke-picker` cases passed with Tkinter and Pycairo imports blocked, covering navigation, launch, attach and local Tree previews. A separate F5 check showed a terminal created after the picker opened. `smoke-ssh-cli` verified live Tree previews over SSH using local pipes.
- [x] **Thesis and RFC audit.** Reviewed all four supplements, reconciled implementation claims and citations, and rebuilt both PDFs. They matched the installed copies. All 49 wire layouts and 77 local links checked out. Historical measurements remain separate from synthetic results.
- [x] **Research-led improvements.** With a delayed ACK for the exact prior frame, replay only the changed region. Skipping a frame still requires a full snapshot. In the [shaped TCP experiment](docs/paper/bench-results/deferred-ack.json), viewer traffic fell from 196,706 to 3,170 bytes per update and median latency from 195 to 40 ms. See [reproduction steps](tools/bench/PATHBENCH.md).

## v0.2 (frozen archive)

### v0.2 release checklist

The archive shipped the Python CLI and Tk picker. The picker results here apply only to that version. See the [native picker checks](#after-the-frozen-v02-archive) for current behavior.

- [x] **Integration checkpoint.** 24 native suites, 5 CLI smoke cases, 7 picker cases and 3 tab cases passed. Verified the SHA-256 checksum and extracted the local `n2t-0.2.0.tar.gz` candidate under `/tmp`. With isolated `BUILD_DIR` and `TEST_DIR` and the existing pinned Ghostty VT build, `make -sj4 programs test smoke` passed. Checked the staged CLI, Python and Lua files and 15 native executables.
- [x] Server autostart and launch passed. A named terminal persists by default. Verified bare `n2t`, [app argument mapping](tools/cli/native/test_cli.cpp), terminal working directory, text and JSON lists, attach by name and read-only by ID, pin/unpin/toggle, stop, server start/status/stop and shutdown. [CLI smoke tests](tests/native/cli.cpp) covered normal close, viewer loss and crash grace, reattach during grace, expiry, detach and persistence defaults.
- [x] **Continue.** Both `-c` and `--continue` restore a live group or relaunch a closed temporary app with its arguments and working directory. Explicitly stopped apps stay stopped. History is host-specific and lasts for the runtime directory’s lifetime.
- [x] **Terminal input.** Reproduced `:q!` becoming `:qq1!` in terminal Neovim. Fixed duplicate physical-key and committed-text delivery. Verified with real Neovim under Xvfb.
- [x] **Network path.** Sparse damage, negotiated adaptive Zstd and remote replay through Unix bridges. All three bridge replay modes reconstructed identical pixels.
- [x] The [SDL read-only test](tests/native/readonly.cpp) passed under Xvfb. The spectator acknowledged frames without sending keyboard, clipboard, pointer or scroll events. The controller delivered keys, clicks, drags and scrolling in both directions.
- [x] Fixed Ctrl+Shift+V forwarding the shortcut without the clipboard text. Three isolated reruns verified exact bracketed paste bytes at the writable PTY and zero spectator input or clipboard requests. GUI and terminal unit tests passed.
- [x] Verified the Tk picker under Xvfb. The compact zrun-style All and Running lists have no preview. All ranks fuzzy matches across apps and sessions. Running lists sessions only. Enter launches or attaches. Tree groups sessions and shows live previews without adding a viewer. Also checked title search, saved groups and Ctrl+P.
  - [x] Additional isolated checks covered ↑/↓ and Ctrl+J/K, required argument prompts, Ctrl+N named terminal launch, local Terminal and Files folder choosers, Esc to return and both Ctrl+Delete confirmation choices.
- [x] The standalone mux gave way to universal tabs. [Tab tests](tests/native/tabs.cpp) via `make smoke-tabs smoke-tabs-wayland` passed six cases on X11 and five on nested Qt Wayland, with one X11-only named-close skip. Verified Terminal and Files in one window, active titles and highlights, prefix feedback, numbered and next/previous switching, input routing, duplicate selection, Shift+C for a separate window, app exit, confirmed stop and restoring surviving tabs after detach.
- [x] [Local OpenSSH tests](tests/native/ssh_cli.cpp) passed headless launch, list, picker preview, attach, detach, remote paths and persistence. Two SDL runs verified Leader+D, framebuffer restore on reconnect, a separate read-only window despite an inherited tab socket and persistence after both windows closed.
- [x] Two SSH aliases with session ID 1 opened separate SDL windows. Closing one preserved the other viewer. Tested only with a local SSH fixture under Xvfb.
- [x] Both `make smoke-readonly` and `make smoke-ssh-cli` passed independently with three tests and no skips. To rerun the viewer checks under private Xvfb from the repository root, use

  ```sh
  d=$(mktemp -d /tmp/n2t-check.XXXXXXXX) || exit 1
  XDG_RUNTIME_DIR="$d" make BUILD_DIR="$d/build" TEST_DIR="$d/tests" GHOSTTY="$PWD/build/ghostty-vt" \
    smoke-tabs smoke-tabs-wayland smoke-readonly smoke-ssh-cli
  ```

- [x] Reviewed terminal HID, SDK address fallback and input fairness, server cropping and slow viewers. Seven ASan/UBSan suites, both wrapped SDK checks and 5,000 fairness trials passed after correcting benchmark drain timing.
- [x] Regenerated `tools/bench/baseline.patch` against the unchanged SHA-256 pin. Two isolated runs of `xvfb-run -a bash tools/bench/build-pair.sh` produced byte-identical server, pipe-server and library builds for each role.
- [x] Frame hashes and ACK traffic matched across 33 blocked-viewer frames. Shaped raster median fell from 184.4 to 28.5 ms. Congested burst-echo p95 was essentially unchanged at 1,614 vs 1,615 ms.
- [x] **Historical verification.** At freeze time `build/dist/n2t-0.2.0.tar.gz` passed `sha256sum -c`. SHA-256 was `24f84e8fc59de108a1e4ac0e480ce361ea69e317e9249ca9f2c14dd717eddecb`.
  - A fresh extraction passed `make -sj4 programs test smoke` under Xvfb with private runtime, build and test directories and the existing pinned Ghostty VT library. All 24 test executables and six plugin smoke cases passed. Checked 16 staged executables, five support files and both generated PDFs.
  - `bash tools/bench/build-pair.sh` matched the pinned baseline manifest and built both versions of the server, pipe-server and library.
  - This workspace entry is the external verification record. The archive retains the pending checklist because embedding its own digest would change the archive.

#### Verify before publishing v0.2

- [ ] Recheck the [B1 shortcut](#errorsbugsissues) on the original Hyprland desktop.
- [x] Verify file and folder dialogs on nested Qt Wayland under Xvfb. The [picker](plugins/picker/window.c) now initializes the path pointer on cancellation. The GTK portal and Zenity returned exact paths on selection and left the form editable after Escape. [`make smoke-picker`](tests/native/picker.cpp) exercises cancellation with a Zenity stand-in on X11.
- [ ] Exercise the tsnet bridge on a live tailnet.
- [x] Verify TCP replay under packet loss. [`make smoke-network-loss`](tests/native/network_loss.sh) uses Linux network namespaces and netem on private loopback. Three runs at 1% loss recorded 493, 483 and 552 drops, with zero in each control. Raw and Zstd replay passed pixel and wire checks throughout. WAN responsiveness and recovery from WAN outages remain untested.

### v0.2 limits

- Managed tabs target the native SDL viewer on Linux. Each window uses one host and one visible app at a time, with no pane splits. The separate layout app can compose surfaces.
- Persistence is in memory. Detach preserves live apps, and a saved tab group can only refer to sessions that still exist. Server shutdown clears managed sessions and their surfaces.
- The optional CEF web app requires a matching CEF runtime and a working Chromium sandbox. The Go sidecar has separate dependencies. Live tailnet access remains pending. [CEF viewer](plugins/web/README.md) · [Go sidecar](contrib/n2t-tsnet/README.md)

## v0.1.0 stabilization

This local Linux v0.1.0 source release candidate includes the session server, SDL viewer,
terminal and multiplexer, application plugins, C SDK, and protocol 1.0 bindings
for C, Python and Zig.

### Build from source

Use GNU Make, a C compiler, pkg-config, Zig (tested with 0.17.1), and development
packages for Lua, LZ4, Zstd, libsodium, SDL3, SDL3_ttf, libpng, Poppler GLib and
Cairo. The archive includes [Ghostty](https://github.com/ghostty-org/ghostty/tree/ebb232093749521599599e4f9455b6cad84d7ac8)
at revision `ebb2320` with its license. Zig may download build dependencies on
first use. Keep the build directory in place because the terminal locates its
shared library there.

```sh
sha256sum -c n2t-0.1.0.tar.gz.sha256
tar -xzf n2t-0.1.0.tar.gz
cd n2t-0.1.0
make -j4 programs
make test
```

For the archived v0.1.0 integration suite, install Neovim, Python 3 and Typst. For the current tree, use the [native verification instructions](docs/guide.md#development-and-verification). See
[verification](#phase-6-and-7-verification) for optional checks.
The [CEF viewer](plugins/web/README.md) and [Go sidecar](contrib/n2t-tsnet/README.md)
have separate dependencies.

The commands above require a trusted copy of the original release and checksum.
For a new source capture, use the [packaging instructions](docs/packaging.md)
with a fresh output directory. The working tree has changed since v0.1.0.

### Release candidate checks

- [x] **Native SDK and transport.** Check the exact HELLO_ACK role, capability limits and commit flags. Enforce one n2t frame per WebSocket binary message and bound fragments during reassembly. Peek at the HTTP upgrade response in chunks with socket `MSG_PEEK` and consume through the header terminator so trailing frames stay visible to `poll()`. Check input between queued writes. Linux SSH cleanup can wake on child exit via pidfd. The handshake order and SSH authentication are unchanged.
- [x] **Retained rendering.** Stage split draw lists and raster writes together until commit. Clear stale pixels on resize. Read contiguous shared-memory damage as one range and preserve staging on read failure. Send bounded raster damage to caught-up viewers with a valid acknowledged base and no outstanding commits. Keep full snapshots for attachment, deferred delivery and missing bases. The wire format remains 1.0.
- [x] **Terminal and mux.** Use Ghostty's focus and bracketed paste modes. Suppress text paired with consumed prefix commands, including unbound keys and HID usage zero. B1 remains open on the affected desktop.
- [x] **Pre-release verification.** The extracted preview passed the local C, GUI, plugin smoke, CEF and Zig protocol checks, and the sidecar retry was confirmed by `/tmp/n2t-ts-release-ok`.

### Evidence and measurements

- `/tmp/n2t-dist-pre.log` records 24 passing C suites, CEF painting and clicks over tiles and shared memory, and five passing terminal smoke cases each on X11 and nested Wayland. The initial sidecar build failed during Go VCS stamping. The sidecar build and local tests passed in an isolated `/tmp` copy with `-buildvcs=false`.
- `/tmp/n2t-san-4.log` records nine passing ASan/UBSan suites, including SDK, WebSocket, transport, scene and server checks. Focused sanitizer runs skipped some socket cases. The focused reviews had sandbox restrictions and ran with leak detection disabled where reported.
- `/tmp/n2t-legacy2.log` and `/tmp/n2t-ssh2.log` record 12 local and emulated WAN cases and six OpenSSH WAN cases, respectively. Each case measured three actions in one trial. Both runs wrote JSON, Typst and PDF results under `/tmp`.
- Focused reviews reported no regressions. Raster replay covered ACKs, skipped updates, stale dimensions, concurrent viewers and reconnects (`/tmp/n2t-perf1damage.result`). The SDK review verified `poll()` readiness for a coalesced first WebSocket message, split headers, pipes, timeouts and write backpressure, with TCP loopback and descriptor passing blocked by the sandbox (`/tmp/n2t-perf2latency.result`). The UI review covered mixed raster and draw commits, Ghostty focus and paste, and HID-zero prefix handling (`/tmp/n2t-st4-ui.result`).

The [architecture thesis](docs/paper/n2t-paper.typ) records design decisions and tradeoffs separately from the [wire specification](docs/rfc/n2t-protocol.typ). P7.2 remains historical evidence from before stabilization. The newer comparisons use a saved local source baseline that already includes earlier fixes.

### Local measurements

The [two-leg benchmark](tools/bench/PATHBENCH.md) (`build/bench/pathbench`) records readiness, directional stream bytes and input-to-commit latency across two C servers with headless peers. It compared a saved
stabilization baseline with the damage-aware server. The
[baseline instructions](tools/bench/baseline.md) reproduce both builds from
the unpacked source archive. A headless viewer acknowledged each 32 × 24
update on a 256 × 192 raster before the next input. Each case measured 30
interactions after three warm-ups.

| Input to decoded commit, median / p95 | Baseline | Damage replay |
| --- | ---: | ---: |
| Local TCP proxies | 5.25 / 8.41 ms | 2.55 / 4.73 ms |
| Shaped TCP proxies | 187.83 / 189.42 ms | 31.88 / 33.38 ms |

Each shaped leg had 10 ms simulated RTT and 10 Mbit/s per direction.
Server-to-viewer bytes per raster response fell from 196,666 to 3,130.
Plugin-to-server traffic stayed at 3,130 bytes. Reconstructed frames
and the separate UTF-8 text response matched across cases.
[Raw samples](docs/paper/bench-results/pathbench.json) cover one host
and exclude display presentation.

The [SDK microbenchmark](tools/bench/native/sdkbench.cpp) uses [sdkbench.c](tools/bench/sdkbench.c) and excludes display latency. It used preloaded Unix
stream socket pairs for the first three cases and two pipes for the fourth.
Both [recorded runs](docs/paper/bench-results/sdkbench.json) had 500
successful trials per case per build, with `writev` capped at 1,024 bytes.

| Median time (µs) | Run 1 before → after | Run 2 before → after |
| --- | ---: | ---: |
| WebSocket upgrade exchange | 285.717 → 10.191 | 249.8835 → 12.4465 |
| Key delivery, 65,535 text bytes queued | 237.5525 → 6.9415 | 212.736 → 8.322 |
| Key delivery, empty queue | 2.308 → 1.55 | 1.976 → 1.8835 |
| Key delivery over pipes, 65,535 text bytes queued | 178.2505 → 5.9485 | 156.7175 → 7.2415 |

Upgrade timing covered sending the request through verifying the accept
value, excluding DNS, TCP setup, HTTP request generation and network delay.
Key timing covered one SDK step with a 10 ms timeout through `poll_frame`.
With text queued, the updated SDK delivered the key while output remained
pending on both transports. The peer never drained output, and the benchmark
discarded pending data after timing.

### Known limitations

- Sessions are in memory. Detaching a viewer keeps the producer running,
  but disconnecting the producer destroys its surfaces.
- The browser receive adapter does not enforce one n2t frame per WebSocket
  message. The built-in WebSocket listener is plaintext and unauthenticated.
- The sidecar was tested with local connections. A live tailnet remains untested.
- The earlier [P7.2 measurements](tools/bench/README.md) predate stabilization.
  Their emulated WAN results describe those builds and workloads.

## Errors/Bugs/Issues

Run `make smoke-terminal` for the X11 GUI regressions. Run `make smoke-terminal-wayland` for the same checks through SDL's Wayland backend. Both use a private Xvfb display, xauth, libXtst, ImageMagick, the SDL software renderer, a local server, and a scripted PTY shell. The Wayland target also needs Qt 6's `qml6` and Qt Wayland Compositor.

- **B1 — New-tab shortcut on the affected desktop.** Confirm `Ctrl+Space`, then `c` on the original Hyprland desktop. Try `--prefix C-b` if needed. The v0.1 mux shortcut passed X11 and nested Wayland checks with both Ctrl keys. For v0.2, new terminal tabs passed on X11 and nested Qt Wayland under Xvfb. Separate windows (`Shift+c`) also passed on both backends. On Hyprland 0.57.2 at scale 1, targeted shortcuts to an inactive workspace produced a Wayland keyboard leave between the prefix and `c`. This resets the prefix, so the focused desktop check remains open.
- [x] **B2 — Mux tree picker (v0.1).** Covered by the historical mux unit and GUI tests. The v0.2 session tree and preview are tracked in the [release checklist](#v02-release-checklist).
- [x] **B3 — Terminal output disappears.** Reproduced with `ls` followed by Enter. The GUI and server retain the latest draw list, so sending only changed rows lost earlier output. The standalone terminal now sends a complete visible grid when the view changes. Regression tests verify retained rows, idle frames, and GUI reattachment.
- [x] **B4 — Neovim loses unchanged cells.** Each redraw now includes the full grid. The live editor test checks all 480 cells after typing.
- [x] **B5 — Raster updates race viewport shrink.** Scene tests cover stale tiles and shared-memory damage through the next commit.
- [x] **B6 — Whiteboard strokes interfere.** Separate pens track each viewer. Tests cover interleaved drags, disconnects and focus loss in composed surfaces.

- [x] **B7 — Web browser scroll lag.** The [web plugin](plugins/web/README.md#scroll-updates) skips unchanged tiles, merges adjacent damage and services CEF more frequently during wheel input. [Live CEF checks](tests/smoke_web.lua) cover scrolling both ways with shared memory and tile uploads.
  - A local Xvfb run used a 960 × 640 viewport, a 384 px scrolling gradient with fixed margins and a Unix socket viewer. Across 16 bursts per build and mode (12 ticks per burst, 16 ms apart), median time to the first viewer commit fell from 66.5 to 29.9 ms with shared memory. Tile results varied more between runs (pooled medians 33.7 and 31.2 ms). Frame intervals stayed near 32–33 ms. These measurements exclude SDL presentation and SSH.
  - [ ] Investigate `stack smashing detected` on stderr in longer CEF runs. Reproduced even on an idle loopback page on both builds. Plugin and server parents exited normally. A 65-second idle hold after the loopback click and scroll checks produced two warnings in each of the tile and shared-memory runs. Both modes displayed the expected colors. Identify the emitting process and recheck scrolling on the affected desktop.
- [x] **B8 — Web addresses without a scheme.** The web plugin opens `example.com` as `https://example.com` and preserves explicit HTTP and HTTPS URLs. A managed launch against a loopback listener confirmed a TLS ClientHello for a bare host and port.
- [x] **B9 — Session tree in a tab.** Leader+S opens Tree as a temporary last tab in the current viewer. Esc restores the previous app. The coordinator keeps app leases and checks launch identity before acting on a selection. The standalone `n2t picker --tree` still opens its own window.
  - [x] List only existing sessions and tabs. Enter switches to the selected session. Tree omits app launch entries and disables Ctrl+N.
  - [x] Move up and down with ↑/↓ or `k`/`j`. Collapse and expand groups with ←/→ or `h`/`l`.
  - [x] [Tab tests](tests/native/tabs.cpp) verified one top-level window on X11 and nested Qt Wayland. A separate X11 check using the [local OpenSSH fixture](tests/native/ssh_cli.cpp) opened Tree in the attached window, verified the preview and unchanged viewer count, then returned to the session with Enter.
- [x] **B10 — Stop confirmation.** Leader+X draws a confirmation in the viewer while SDL keeps processing events. Cancel is the default. [Tab checks](tests/native/tabs.cpp) exercise cancellation, repaint and confirmed stop, including an X11 window-manager ping while the prompt is open. The original desktop warning still needs a direct recheck.

- [x] **B11 — Launch every app without arguments.** Verified all ten managed apps start without content arguments. Image, PDF, Web and Layout prompt in the app tab. Supplied arguments open directly. [Plugin smoke tests](tests/smoke_plugins.lua) cover bad inputs, retries and direct launches. [Browser checks](tests/smoke_web.lua) exercise both URL entry and direct startup.

- [x] **B12 — Folder-to-terminal shortcut.** [Leader+F](docs/guide.md#folder-terminals) opens a native fuzzy picker on the active host. The default roots match the tmux script. The manager reuses terminals by canonical launch directory and disambiguates aliases. [CLI tests](tools/cli/native/test_cli.cpp) cover configured roots and collisions. Xvfb checks cover cancellation, tab reuse and [remote working directories](tests/native/ssh_cli.cpp).

- [x] **B13 — Retire the system monitor.** Removed the plugin, CLI command, picker and launcher entries, and build targets. The native CLI tests now exercise remote sessions with Whiteboard. See [configuration migration](docs/guide.md#persistence-and-ssh).
- [x] **B14 — Redesign Files using `../eyff` as a reference.** [Files](docs/guide.md#files) searches basenames in expanded branches and previews directories, text and images beside the tree. [Unit tests](tests/test_files.c) cover Unicode matching, navigation, preview changes and tile limits. The OpenSSH fixture checks remote filtering and the displayed image.

## Configuration migration

- [x] **Bold terminal text.** The renderer looks for a matching bold face alongside a configured `-Regular.ttf` or `-Regular.otf` file. [GUI tests](tests/test_gui.c) compare styled cells with the bold face and verify neighboring regular cells. Synthetic bold remains the fallback.
- [x] Verify managed [Foot profile](contrib/foot.lua) settings. At 29 px, Iosevka NFM measures 15 × 37 px per cell. The managed terminal receives the grid, zero scrollback and selection colors. The viewer receives the font and pointer settings. New windows clear inherited settings omitted from the current profile.
- [x] [`make smoke-tabs-wayland`](tests/native/tabs.cpp) checked white text on a green selection in the Foot profile’s 15 × 37 cells, then opened a tab with right Ctrl+Space followed by `c` on nested Qt Wayland. Separate checks covered the Gogh palette, block cursor and pointer hiding and restoration.
- [x] [`make smoke-hyprland`](tests/test_hyprland_headless.sh) verified 15 × 37 red and green cells and focused Ctrl+Space then `c` without keyboard leave on Hyprland 0.57.2 under headless labwc at scale 1. Separate checks at 1280 × 720 covered both Ctrl keys, all 16 Gogh swatches, white text on green selection, the block cursor and pointer hiding and restoration.
- [ ] Confirm the Foot profile and physical keyboard on the original Hyprland desktop. OSC 52 writes follow the existing clipboard policy. URL highlighting and OSC 52 reads remain unmatched.
- [x] Import compatible tmux settings. The [sample](contrib/tmux.lua) maps the prefix and folder roots. The [guide](docs/guide.md#tmux-settings) covers the Foot profile, desktop and editor settings, and unsupported options.
