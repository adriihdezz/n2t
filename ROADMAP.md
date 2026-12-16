# n2t

n2t is a networked graphical environment where independent programs can feel as integrated as the apps shipped with it. A developer should be able to add an application, replace the picker or write a viewer in any language using published protocols, without editing the core.

In the target design, one `n2t` command provides the CLI and headless server. A replaceable viewer captures input and renders the result. The server routes events to applications, maintains independent desktops and composes drawing updates. Over SSH the destination host supplies the apps, desktop components and shortcuts. People can share an app without sharing their tab switches, searches or dialogs.

Read the **[product vision](docs/product.md)** for the intended experience, component responsibilities, examples and open decisions. The **[user guide](docs/guide.md)** documents the current build.

## Product migration

This is the forward plan. The v0.3 working tree and earlier phases below record implementation history. The steps here are open until their completion checks pass. They do not change the contents or release claims of any existing archive.

**Start here.** Address [S1](#security-fix-first) first. Then establish the baseline in M0 and prove M1 with one independently developed app. Keep the existing desktop usable while replacing its dependencies one at a time. Each step should leave a working local and SSH path.

### M0 — Establish the baseline

- [ ] **M0.1 Record the boundaries.** Trace a local launch and an SSH launch from [command dispatch](tools/cli/native/command.cpp) through the [supervisor](tools/cli/native/manager.cpp), [tab coordinator](tools/cli/native/tabs.cpp), [viewer](gui/main.c) and [server](server/n2t_server.c). List app-specific branches, private messages, inherited settings and file paths. Assign each to a public operation, a plugin or a temporary compatibility path.
- [ ] **M0.2 Capture regressions and cost.** Run the current unit, plugin, picker, tab, read-only, multiplayer and SSH suites. Record startup, search, first preview, tab switch, key-to-frame time, bytes and idle cost locally and over a delayed connection. Mark unmeasured cases. Keep the same workloads for M7.

### M1 — Discover an independent application

- [ ] **M1.1 Specify discovery.** Define the standard and user plugin directories, roles, IDs, compatibility, explicit overrides and conflict reporting. Prefer a single executable that describes itself. Resolve trust, bounded discovery and failure handling before running descriptors. Document when a manifest is needed. Distinguish installed apps from live sessions.
- [ ] **M1.2 Replace the fixed catalog.** Give the target host one catalog for CLI dispatch, help, [picker forms](tools/cli/native/picker.cpp) and launch validation. Replace the compiled `programs` list and app-name checks in [Lua configuration](tools/cli/n2t_config.lua) incrementally. Preserve core commands, argument boundaries, Unicode paths and current launch defaults. Refresh on install and removal.
- [ ] **M1.3 Prove discovery outside the tree.** Ship a small independent app in another language. Install it on the server only. Verify local and SSH launch, help, picker visibility, missing arguments, a duplicate ID and a broken neighbor. Remove it and confirm new launch choices disappear while its running session remains usable. No change to a core source file should be required for this app.

### M2 — Separate the headless core from the viewer

- [ ] **M2.1 Provide one entry point.** Reuse the server implementation behind `n2t server` and preserve start, status, stop and local autostart. Keep the service independent of viewer lifetime. Make the core buildable and runnable without SDL, a display, Ghostty, CEF or desktop plugin dependencies.
- [ ] **M2.2 Resolve the viewer locally.** Have `n2t gui` launch the configured viewer through the public viewer role. Keep bare `n2t` convenient. Explain how to select a viewer if none is present. Audit the bridge, connection helper, relative executable lookup and library paths. Preserve existing entry points until their callers and SSH deployments can migrate.
- [ ] **M2.3 Verify the split.** Start a clean server with no graphics libraries installed. Connect from a second machine, exit the viewer, check service status and reconnect. Repeat with an optional application missing. Verify that only its own features are unavailable.

### M3 — Make session management public

- [ ] **M3.1 Define the public operations.** Specify catalog queries, launch readiness and errors, list and watch, attach and release, rename, persistence, stop and continuation. Define ownership, access checks, stable launch identity, request correlation and behavior after a disconnect. Decide which capabilities each role needs before giving plugins access to other sessions.
- [ ] **M3.2 Implement and negotiate.** Reuse the [schema](protocol/n2t.json), [generator](tools/n2t-gen), [SDK](libn2t/n2t_client.h) and existing supervisor behavior. Document changes in the [wire draft](docs/rfc/n2t-protocol.typ). Test C, Lua and Zig interoperability, older peers, invalid messages and unsupported operations. Keep direct surface clients working.
- [ ] **M3.3 Move management to the destination.** Migrate CLI and desktop callers off private, app-specific management paths. Keep leases for hidden tabs, early launch failures, read-only access, identity checks and deferred SSH release. Exercise stale names, reused IDs, reconnect, failed pinning and app exit with two viewers.

### M4 — Compose an independent desktop for each viewer

- [ ] **M4.1 Add server-owned desktop state.** Separate a desktop's output, focus, visible placements, input capture and overlays from shared session content. Define public requests for desktop components. Prototype an alternative layout to decide which focus and placement rules belong in a replaceable manager.
- [ ] **M4.2 Present independent sessions together.** [Current scene embedding](server/n2t_scene.c) requires a common session. Add a desktop view of permitted surfaces across sessions while retaining the existing ownership checks. Reuse committed frames and damage. Previews must neither resize an app nor acquire focus or an interactive lease.
- [ ] **M4.3 Route input through the server.** Test layered hit testing, capture, clipping, scale, fixed canvases, resize policies, keyboard focus, IME and focus loss. Two viewers sharing one app must observe the same app updates while switching tabs and opening private overlays independently. Repeat with a spectator and a slow viewer.

### M5 — Move desktop behavior into replaceable plugins

- [ ] **M5.1 Move commands and help.** Publish contextual command IDs, descriptions, availability and default bindings. Implement [Lua mappings](#configuration-migration) on the destination host. Generate Leader+? from effective commands. Move prefix handling, modal input and stop confirmation out of the viewer. Test remapping, conflicts, search, key repeats, paired text and read-only restrictions.
- [ ] **M5.2 Move the picker and Overview.** Reuse [picker logic](plugins/picker/picker_core.c) and the catalog. Replace [SDL-local picker interactions](plugins/picker/window.c) with server-hosted components using public input, drawing, launch and preview operations. Preserve All, Running, Folders, launch forms, live previews and Esc returning to the same window. Demonstrate a substitute picker independently.
- [ ] **M5.3 Move tab management.** Preserve ordering, group transfers, pin markers, rename, detach, confirmation, hidden sessions and restoration. Move window coordination out of the local CLI. Verify the [current tab workflows](tests/native/tabs.cpp) with stock and replacement components. Restart one component without terminating the user's apps.

### M6 — Prove interchangeability and retire private paths

- [ ] **M6.1 Reduce the viewer to presentation and input.** Remove application catalogs, tab packets, picker linkage, command dispatch and app-name checks from the default viewer once each has a tested replacement. Keep generic platform integration, transport, drawing, acknowledgements and recovery. Verify that a remote desktop uses only the destination's catalog, shortcuts and settings.
- [ ] **M6.2 Run three external implementations.** Build an app, a desktop component and a second viewer from published materials outside the repository. Open the new app, invoke help, preview it, share it, switch tabs and reconnect through both viewers. Require no private headers, SDL-specific desktop logic or core edits.
- [ ] **M6.3 Retire compatibility code.** Inventory remaining consumers of old executables, private sockets, environment variables and hardcoded app defaults. Document migration and mixed-version behavior. Remove each obsolete path only after its replacement passes the relevant tests.

### M7 — Validate daily use and distribution

- [ ] **M7.1 Daily-drive the result.** Recheck the [original Hyprland desktop](#configuration-migration), SSH recovery, physical key-to-display latency and live tailnet. Compare M0 measurements, including slow links and concurrent viewers. Record regressions and retest after fixes.
- [ ] **M7.2 Decide the last-close policy after daily use.** Preserve today's behavior during migration. Record normal close, explicit detach, process loss, reconnection and continuation separately. Decide what should persist and update the guide and tests together. Keep optional follow mode separate from default independent desktops.
- [ ] **M7.3 Ship and verify clean installations.** Test a headless core, a standard desktop bundle and a user-added plugin in relocated directories. Check optional libraries, notices, public developer materials and source capture. Repeat the external demonstrations against the packaged build. Update [packaging](docs/packaging.md), the [guide](docs/guide.md), the paper and the protocol draft with verified results.

## Architectural Decisions

This section records the original design and implementation milestones. The [product migration](#product-migration) supersedes the earlier division of desktop work between the CLI and viewer. See the [v0.2 checklist](#v02-release-checklist) for past archive verification and [v0.1.0 stabilization](#v010-stabilization) for the earlier Linux release scope.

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

This layout describes the existing source tree. Runtime plugin discovery and distribution are tracked in M1, M2 and M7.

```text
n2t/
├── Makefile
├── protocol/           # n2t.json schema + generated C/multi-lang protocol specs
├── tools/              # n2t CLI, schema code generator & dev utilities
├── thirdparty/         # flag.h, conf.h, cum.h, fstr.h, utf8proc, ghostty (submodule)
├── libn2t/             # Core C library: framing, draw lists, transport, plugin SDK
├── server/             # n2t-server: event loop, sessions, surfaces, composition, sharing
├── gui/                # n2t-gui: SDL3 desktop + WASM client & hybrid renderer
├── plugins/            # First-party plugins (term, picker, image, imgui, layout, nvim, ...)
├── contrib/            # Optional adapters (e.g. n2t-tsnet Tailscale sidecar)
├── tests/              # Unit, integration, protocol, and benchmark suites
└── docs/
    ├── product.md      # Intended user experience and component responsibilities
    ├── paper/          # Typst IEEE technical decisions paper + refs.bib
    └── rfc/            # Typst RFC wire protocol specification
```

## Development Workflow

1. Pick one open item from the [product migration](#product-migration) or the remaining issue lists. For parallel work, choose two or three items that touch separate files.
2. Run separate `codex exec -s workspace-write` sessions per todo, using only the `job1` and `job2` Codex accounts for workers:
   - **Session 1 (Implement):** Implement the scoped todo cleanly.
   - **Session 2 (Test):** Write and run unit/integration tests verifying the behavior.
   - **Session 3 (Review):** Independent code review; if issues are found, run a focused fix session and re-verify.
3. Perform a brief orchestrator verification, record any research citations in the Typst paper/RFC, mark the todo done, and add follow-up todos as needed.

---

# Implementation history and remaining issues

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
- [x] **P3.3 WASM build target & browser loader**: Wire Emscripten/WASM target in `Makefile` (`gui/wasm/`), WebSocket transport adapter for browser builds, and minimal HTML/JS host page (verified in headless Chromium).

## Phase 4 — Plugin SDK, `libghostty-vt` Terminal & Picker

- [x] **P4.1 Plugin SDK (`libn2t` C API + multi-language codegen)**: Expose a minimal ergonomic plugin API in `libn2t`, extend `tools/n2t-gen` to emit Lua and Zig wire codecs, and build two tiny demo plugins (C + Lua) proving remote/multi-language operation.
- [x] **P4.2 Vendor `libghostty-vt` & VT backend interface**. Use the Git submodule for `ghostty-org/ghostty` (MIT) at the pinned revision in `thirdparty/ghostty`, wire `zig build -Demit-lib-vt` into the build system, and wrap it behind a clean `plugins/term/vt_backend.h` interface with unit tests.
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

- [x] **Niri-style session overview.** [Session Overview](docs/guide.md#tabs-and-picker) replaces the Tree list with groups in rows and live tab previews side by side in the same window. Arrows or hjkl move the focus border between cards, Enter opens the focused tab, and Esc returns to the previous app. The viewport limits live read-only previews to nine visible cards and reuses the existing grouped snapshot, search and session actions. The [picker tests](tests/native/picker.cpp) cover scrolling, double-click selection and saved groups under Xvfb. The [tab tests](tests/native/tabs.cpp) cover live updates, navigation and session actions under Xvfb and nested Qt Wayland. The [OpenSSH tests](tests/native/ssh_cli.cpp) verified live previews and same-window return with Esc and Enter.

- [x] **Overview editing and shortcut help.** [Overview controls](docs/guide.md#tabs-and-picker) move tabs with Shift+hjkl, jump with g/G, rename with r, toggle ◆ persistence with p, detach with d and confirm stop with x. Leader+Shift+d detaches one tab. Leader+? shows the [shared mappings](libn2t/n2t_keys.h) and [native picker commands](gui/n2t_gui_leader.h) for the current app. Folder terminals preserve dots.

- [x] **UTF-8 across the CLI, viewer and plugin menus.** [Local](tests/native/cli.cpp) and [SSH](tests/native/ssh_cli.cpp) sessions preserve Unicode names and folder paths. [Editing](tests/test_picker.c) and [paste](tests/native/picker.cpp) keep combining marks and joined emoji together. Tab labels and prompts clip by display cells. Files and the native picker match equivalent accented spellings without changing paths. The [renderer](tests/test_gui.c) uses the bundled [utf8proc](thirdparty/README.md#unicode) tables for text layout. Native font fallback uses Fontconfig when available. Browser glyph coverage depends on the bundled font.

- [x] **Picker search.** All, Running and Folders accept search text immediately. The Launcher plugin, Files and Session Overview start in navigation mode. Press `/` to search. While search is open, printable keys including hjkl and / enter text. Esc clears the search and returns to navigation. Ctrl+N moves down and Ctrl+P moves up. In the native picker, Ctrl+Shift+P toggles persistence. Enter launches an app with defaults. Backspace opens its launch settings when the query is empty and deletes text while editing.

- [x] **Keep overview focus centered.** Keep the selected preview at the same center point across horizontal and vertical moves, including at the ends. Show roughly one third of each available neighboring preview on the corresponding edge. Leave missing directions empty. Keep the session total in the corner. Preserve live updates, keyboard navigation, search, click and double-click. Picker and tab tests passed on X11 and nested Wayland, including uneven groups. The nine-preview limit remains.

- [x] **Terminal cell seams.** Render solid and partial blocks to cell boundaries and extend continuous box strokes. On the 15 × 37 Iosevka profile, a full block now fills 555 pixels instead of 490. Adjacent horizontal and vertical lines meet at full brightness.

- [x] **Overview navigation and preview startup.** The header shows the selected group and total sessions. The selected tab index and partial previews indicate neighboring tabs. Visible cards start read-only connections immediately and can display a ready local replay in the first frame. The viewer keeps at most nine live previews. In ten alternating pairs after warmup under Xvfb with SDL software rendering and one detached local terminal, median time from launching `n2t picker --overview` to the first captured terminal preview fell from 657 to 191 ms. Median viewer RSS at that capture fell from 120 to 19 MiB. These measurements include the X11 software framebuffer change and exclude SSH and hardware rendering.

### Application lifetimes

- [x] **One window from picker to app.** Bare `n2t` starts the [SDL viewer](gui/main.c) with All. Choosing an app keeps the window and viewer process. After a successful choice, the coordinator releases the launcher tab before dismissing the picker. A late surface-close message identifies the old session so it cannot close the selected app. The leader followed by Space, w or f opens All, Running or Folders in a temporary tab. The leader followed by s opens Session Overview. Esc returns to the previous app. The [coordinator](tools/cli/native/tabs.cpp) keeps the tab leases, prefix and read-only state. [Picker tests](tests/native/picker.cpp) and [tab tests](tests/native/tabs.cpp) verified window continuity under Xvfb and nested Qt Wayland.

- [x] **Keep folder names independent of pinning.** The [folder picker](tools/cli/native/picker.cpp) preserves a reused terminal’s pin state. New terminals follow the configured `term` defaults, temporary locally and persistent over SSH. Explicit names and SSH launches still default to persistent. Pin or detach before closing a temporary local folder terminal to keep shell jobs running.
- [x] **Distinguish close, detach and viewer loss.** The supervisor stops a temporary app on the last normal close. Deliberate detach pins the window’s apps. Only close and detach record the viewer’s exit in `--continue` history. A managed GUI killed by `SIGTERM` counts as viewer loss. Once the supervisor detects the last viewer’s loss, `n2t list --json` reports the temporary app’s reconnect countdown as `expires_in` (`--timeout`, default 30 seconds). The X11 two-tab tests passed for normal close, GUI SIGTERM and coordinator loss. [Supervisor](tools/cli/native/manager.cpp), [tab tests](tests/native/tabs.cpp)
- [x] **Guard read-only viewer shortcuts.** Read-only viewers ignore the persistence, stop and detach shortcuts and can close normally. Headless, X11, nested Qt Wayland and local OpenSSH checks passed, including after an SSH reconnect. [SDL shortcut tests](tests/gui_leader.c)
- [x] **Preserve continuation history on deferred SSH close.** Queued close and detach releases carry the history context, prefix and read-only setting. Replay still releases a surviving lease if history was written since the lease opened and preserves that newer entry. An expired lease cannot save history on replay. The mock-SSH metadata and native CLI replay and history ordering checks passed. [Supervisor](tools/cli/native/manager.cpp), [CLI tests](tools/cli/native/test_cli.cpp)
- [x] **Verify opt-in SSH viewer loss recovery.** With [`N2T_SSH_LEASES=1`](docs/guide.md#persistence-and-ssh), the client confirms and renews negotiated leases without replaying acquisitions. In the [local OpenSSH test](tests/native/ssh_cli.cpp), killing the coordinator let the hidden terminal expire without another management request. The active terminal reattached to the same launch during its longer grace period. With renewal off, a temporary terminal on a single SSH channel accepted input after 50 seconds idle. All five compatibility cases passed, including legacy clients, helpers and managers. Default and legacy connections still need explicit release. Without spare SSH channels, renewal can fail and a temporary app can stop after lease expiry and reconnect grace. Live network and physical desktop checks remain open.

### Implementation and measurements

- [x] **Interactive SSH login.** [`n2t connect`](docs/guide.md#persistence-and-ssh) keeps invalid login text editable and blocks submission until corrected. It lets OpenSSH request confirmation or a masked answer before opening the remote picker. Management and display channels reuse a private socket for the exact destination. Run [`make smoke-connect`](tests/native/connect.cpp) with Xvfb and a local OpenSSH server executable.
- [x] **Managed SSH reconnect.** An active tab keeps its lease and window, drops queued input and checks the original launch before reattaching. Up to four retries follow reported transport loss. [Local OpenSSH tests](tests/native/ssh_cli.cpp) cover writer and spectator recovery, replacement rejection, cancellation, deferred release and manual reattachment after exhaustion. [Tab navigation](tools/cli/native/test_cli.cpp) now ignores failed remote lookups during recovery. In a stalled Tree trial, detach dropped from 15.15 to 2.11 seconds. The [two-second lookup timeout](docs/guide.md#persistence-and-ssh) can affect slow hosts. Silent outages still depend on SSH detecting failure. `make smoke-ssh-loss` drops all loopback packets in a private network namespace and verifies recovery with OpenSSH keepalives, including input suppression on the reconnect screen.
- [x] **Terminal grid validation.** Skip unused fields while retaining length and UTF-8 checks in the [draw validator](libn2t/n2t_draw.c). In two series of nine paired trials with dense 120 × 40 ASCII grids on pipes, median server CPU per commit fell from 118.80 to 108.90 µs and from 123.55 to 112.49 µs with one viewer. Three-viewer results varied more (222.30 to 218.65 µs and 232.19 to 222.71 µs). [Framing tests](tests/test_framing.c) now check the cell layout against the generated decoder.
- [x] **Key to visible pixel.** [`make bench-visible`](tools/bench/native/README.md#terminal-key-to-visible-pixel) measures XTEST to Xvfb readback. For full-terminal color changes, three runs of 100 keys each gave per-run medians of 11.81–28.11 ms over Unix and 15.23–30.13 ms over local SSH. The direct Xlib control varied from 0.30 to 0.76 ms. Run order and host variation preclude a stable SSH cost estimate.
- [x] **Viewer experiments.** Kept the one-millisecond sleep. Socket polling saved a median 0.311 ms across 1,600 matched key pairs but raised visible p95 in six of eight runs, including every local SSH run. In a separate X11 software test, disabling SDL framebuffer acceleration improved p95 in four pairs and the median in only two.
- [x] **Idle terminal.** On software Xvfb, one managed viewer used 3.35–4.31% of one core and two together used 6.72–7.03%. The [native probe](tools/bench/native/README.md#terminal-key-to-visible-pixel) now measures one local viewer with `build/bench/visible idle`. The probe reports the first key after its long idle period separately as `first_key_ms`. Separate trials rejected both longer waits after quiet periods. A 4 ms socket poll delayed first-key dispatch and a 2 ms SDL wait delayed unsolicited SSH output.
- [x] **Viewer startup.** In six warm-cache attaches per setting on Xvfb, median time to visible content was 466 ms at defaults and 487 ms with `SDL_RENDER_DRIVER=software`. Also setting `SDL_FRAMEBUFFER_ACCELERATION=0` reduced it to 172 ms but prevented startup on nested Wayland. Both displays used llvmpipe. Keep the viewer defaults.
- [x] **Launch failures.** The [supervisor](tools/cli/native/manager.cpp) waits for the first post-exec frame on the terminal’s own surface, then watches for early exit for 80 ms. Four delayed attempts to run a missing shell all reported failure. The [server](server/n2t_server.c) reclaims newly allocated rooms after launch rollback once attachments and surfaces are gone. Rooms with retained surfaces count as occupied. [CLI tests](tests/native/cli.cpp) cover the session limit and retained room identity.
- [x] **SSH sharing.** The [OpenSSH regression](tests/native/ssh_cli.cpp) verifies management and viewer channels over one persistent master. Both attach roles received frames after removal of the fixture key. After master shutdown both paths failed authentication without that key. The [guide](docs/guide.md#persistence-and-ssh) describes optional sharing. A separate local test waited for a two-second idle master to expire and verified that the next session listing opened a new connection. Interactive passwords remain untested here.
- [x] **Remote draw compression.** The [protocol draft](docs/rfc/n2t-protocol.pdf) defines opt-in Zstd replay for viewers and spectators. In a 64 × 24 terminal on loopback TCP, mean downstream bytes per populated echo fell from 11,390 to 1,067 and four-line scroll from 15,363 to 1,449. The initial per-viewer implementation raised median server CPU per populated echo from 135 to 237 µs with one viewer. Prompt and legacy traffic stayed unchanged.
- [x] **Broadcast cost.** The server now tries Zstd once for eligible peers in the same commit. In a separate prototype comparison against per-viewer encoding, median server CPU per populated echo fell from 476 to 339 µs with two TCP viewers and from 1,490 to 819 µs with eight. Viewer bytes matched. Deferred replay and late joins encode independently.
- [x] **Populated echo latency.** With 10 Mbit/s and 20 ms delay each way on the viewer TCP connection, draw compression reduced median key-to-decoded-commit time from 50.451 to 42.007 ms. Unshaped loopback rose from 0.497 to 0.632 ms (150 keys per setting and profile). An integrated repeat gave 50.752 to 43.169 ms shaped and 1.436 to 1.838 ms unshaped with identical decoded data. See the [native benchmark](tools/bench/native/README.md) and [paper](docs/paper/n2t-paper.pdf). These timings exclude SSH and display.
- [x] **SSH typing with draw compression.** On software Xvfb with local OpenSSH at 10 Mbit/s and 20 ms delay each way, median key-to-cursor time improved in all four pairs. Three saved about 7.5 ms and one saved 46.6 ms. Mean draw payload fell from 11,157 to 1,083 bytes. All 1,024 screen captures matched by edit state. Unshaped medians varied by about 40 ms in both directions.
- [x] **SSH timing breakdown.** All 128 unshaped edits reached decoded draw within 6.63 ms. Median SDL flush and presentation took 19.85 ms for fast edits and 56.77 ms for slow ones on software Xvfb. Unix sockets reproduced the delay. On the shaped path Zstd saved 8.47 ms from bridge output to SSH receipt. Pinning the GUI thread worsened p95.
- [x] **Raster allocation failure.** The initial retry freed drained output buffers over 2 MiB on scene staging `ENOMEM`. A 46 MiB pipe trial reclaimed 12 MiB and completed 200 commits without evicting viewers. Routine trimming raised CPU in all 12 repeated-burst pairs. The [server](server/n2t_server.c) now accounts for direct compressed staging, decode scratch and SHM damage. A resize discards deferred pixels and still releases the SHM buffer.
- [x] **Stalled raster viewers.** The server estimates the next allocation and retries when a stale image is freed. After 250 ms it can disconnect all holders of one stale image if every holder has been write-blocked for 250 ms. Unresolved pressure can still disconnect the producer at the one-second deadline. The [regression](tests/test_server_pressure.c) controls allocation failures and the clock.
  - Under a 30 MiB address-space limit on Linux pipes, four viewers stopped reading on successive full-frame updates. The previous server lost the producer on update six at 832 × 832 and update four at 1024 × 1024. The final server delivered ten pixel-checked commits to a responsive spectator in all 12 runs (two sizes, two pause patterns, three repeats). With no resumption it disconnected one stalled peer at 832 × 832 and two at 1024 × 1024. When the first viewer resumed 83 ms into update six, it received correct pixels on commits 1, 5 and 10 at both sizes.
- [x] **Interaction measurements.** Local software Xvfb showed a 30.88 ms p95 for 256 Bash edits and 31.35 ms for 256 screen erases. In ten paired OpenSSH trials, connection sharing improved repeat listings and close times without a consistent first-frame gain. These experiments predate draw compression.
- [x] **SSH compatibility.** Private OpenSSH and Xvfb checks covered live Tree preview, reattach and read-only viewing. A frozen beta server or beta receiving stack kept draw lists raw. Current endpoints compressed with either terminal version. All 24 decoded lists matched their respective initial or updated state.
- [x] **Folder picker regression.** After intermittent selection timeouts, the [test](tests/native/picker.cpp) explicitly focuses the viewer and waits for cancellation, the named folder window and shell input before reuse. All 22 focused repeats and 13 picker cases passed on Xvfb. The original timeout’s cause remains uncertain.
- [x] **Benchmark baseline.** The [reconstruction patch](tools/bench/baseline.patch) also reverses raster recovery, draw compression and the generated capability header. Run `bash tools/bench/build-pair.sh` from the current tree. Use the private beta’s own script and patch with its extracted source. Server-only builds exclude UI and Unicode sources. Two current builds matched the original 35-file pin and produced byte-identical manifests, servers, pipe servers and SDK archives for each role.
- [x] **Source capture.** [Packaging checks](docs/packaging.md) cover untracked sources, generated bindings, native benchmarks and pinned Ghostty. `make dist` writes `n2t-snapshot.tar.gz` and `n2t-snapshot.tar.gz.sha256` under `DIST_DIR` (default `build/dist`) and refuses to replace either. The archive extracts into `n2t-snapshot/`.
- [x] **Private beta.** Keep `build/n2t-source.zip` frozen at the [verified beta digest](docs/packaging.md#private-beta-zip). It predates draw compression. Use `make package BUILD_DIR=build/candidate` for current sources. [Collaborators](COLLABORATORS.md) identify their exact ZIP by SHA-256.
- [x] **Cleanup scope.** The old recipe selected all of `build` and `tests/bin` even with overrides. Simulated removal now selects listed outputs in the configured directories and excludes `dist`. The cause of the missing archives remains unknown.
- [x] **Source tracking and Ghostty pin.** Added the 224 missing project files to the Git index. [Submodule metadata](.gitmodules) and the gitlink pin Ghostty at `ebb232093749521599599e4f9455b6cad84d7ac8`. The full snapshot includes the pinned source. Private ZIP recipients fetch it separately.
- [x] **Fixed-size sessions.** The [viewer](gui/main.c) fits a fixed canvas into the content area and maps input back to surface coordinates. The [Xvfb regression](tests/native/readonly.cpp) verified pixels, terminal mouse reports, wheel input, margin suppression and drag release on focus loss. It covers both server and viewer fixed modes alongside active and minimum sizing. See the [usage guide](docs/guide.md#fixed-size-sessions).
- [x] **Browser message boundaries.** The [adapter](gui/wasm/n2t_wasm_ws.c) rejects incomplete and concatenated frames before queuing them. The [native tests](tests/test_gui.c) cover both cases, descriptor rejection and consecutive valid messages. [Build instructions](gui/wasm/README.md) use `make wasm`.
- [x] **Isolated network tests.** Two [local tsnet nodes](contrib/n2t-tsnet/README.md#local-integration-test) verified every byte of a retained 32 × 32 RGBA tile through the sidecar, first with Zstd replay and then raw after reconnect. A separate TCP test verified both viewers over three rounds each with and without 1% emulated loss. The loss run recorded 529 drops and 629 retransmitted segments.
- [x] **Local verification.** The 25 native test executables include the SDL leader regression. Native CLI policy, protocol generation, live plugin, CEF, X11, nested Qt Wayland, local OpenSSH, benchmark replay and isolated tsnet checks passed. Headless Hyprland also passed with temporary copies of `labwc` and `wtype` in the isolated compositor environment.
- [ ] **Before publication.** [v0.3.0](docs/packaging.md#planned-release) is unreleased. Real-network recovery and physical key-to-display latency are deferred beyond the local verification pass.
- [x] **Browser viewer.** Built with Emscripten 7.0.5 and [static wasm32 dependencies](gui/wasm/README.md). In headless Chromium 158 with SwiftShader, the live demo changed color after a click and a keypress. A read-only reload replayed the retained frame and sent no pointer event on click.
- [x] **Optimize compilation where possible.** Make now includes only existing dependency files. Two checks of `make -j4` for the server and GUI, image and files tests measured five-run warm-cache medians. No-op builds fell from 156 to 126 ms and 161 to 127 ms. One-source edits fell from 356 to 317 ms and 363 to 324 ms, rebuilding one object and relinking the server. Clean builds took 9.47 s in one check and 9.04 s before versus 8.29 s after in the other. Single runs under concurrent load cannot establish a clean-build speedup. Compile and link commands matched. A header edit rebuilt two dependent objects and a flag change rebuilt all 29. All three tests passed. The full suite was not run.
- [x] **Source line count.** `make cloc` normalizes `BUILD_DIR` and `TEST_DIR` before excluding them. The checkout and extracted source ZIP counted the same 201 files, including tests and the protocol schema. Default, relative, absolute and `..` paths excluded build and test outputs. Dependency fixtures and generated protocol bindings stayed out.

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
- The v0.1 browser receive adapter accepted split or combined frames. The v0.3 adapter checks the message boundary. The built-in WebSocket listener is plaintext and unauthenticated.
- The sidecar was tested with local connections. A live tailnet remains untested.
- The earlier [P7.2 measurements](tools/bench/README.md) predate stabilization.
  Their emulated WAN results describe those builds and workloads.

## Errors/Bugs/Issues

### Security (fix first)

- [ ] **S1 — Local peer check is skipped without `SO_PEERCRED`.** The same-user check in [n2t_server.c](server/n2t_server.c#L2390) only compiles when `SO_PEERCRED` exists. On macOS and FreeBSD the server would accept any local peer that can reach the socket. Use `getpeereid()` there and OpenBSD's `sockpeercred`, or fail the build on platforms without a peer check.

Run `make smoke-terminal` for the X11 GUI regressions. Run `make smoke-terminal-wayland` for the same checks through SDL's Wayland backend. Both use a private Xvfb display, xauth, libXtst, ImageMagick, the SDL software renderer, a local server, and a scripted PTY shell. The Wayland target also needs Qt 6's `qml6` and Qt Wayland Compositor.

- **B1 — New-tab shortcut on the affected desktop.** The v0.1 mux shortcut passed X11 and nested Wayland checks with both Ctrl keys. For v0.2, new terminal tabs passed on X11 and nested Qt Wayland under Xvfb. Separate windows (`Shift+c`) also passed on both backends. On Hyprland 0.57.2 at scale 1, targeted shortcuts to an inactive workspace produced a Wayland keyboard leave between the prefix and `c`. This resets the prefix. A focused SDL probe passed with either Ctrl key for both `C-Space` and `C-b`. The [native regression](tests/gui_leader.c#L172) verifies prefix cancellation on focus loss, plain `c` passthrough after focus returns, and a fresh `C-Space` sequence with either Ctrl key. On the original Hyprland desktop, still check that `Ctrl+Space` followed by `c` within three seconds opens one tab without typing `c` in the focused terminal. Repeat with the other Ctrl key and try `--prefix C-b` if needed.
- [x] **B2 — Mux tree picker (v0.1).** Covered by the historical mux unit and GUI tests. The v0.2 session tree and preview are tracked in the [release checklist](#v02-release-checklist).
- [x] **B3 — Terminal output disappears.** Reproduced with `ls` followed by Enter. The GUI and server retain the latest draw list, so sending only changed rows lost earlier output. The standalone terminal now sends a complete visible grid when the view changes. Regression tests verify retained rows, idle frames, and GUI reattachment.
- [x] **B4 — Neovim loses unchanged cells.** Each redraw now includes the full grid. The live editor test checks all 480 cells after typing.
- [x] **B5 — Raster updates race viewport shrink.** Scene tests cover stale tiles and shared-memory damage through the next commit.
- [x] **B6 — Whiteboard strokes interfere.** Separate pens track each viewer. Tests cover interleaved drags, disconnects and focus loss in composed surfaces.

- [x] **B7 — Web browser scroll lag.** The [web plugin](plugins/web/README.md#scroll-updates) skips unchanged tiles, merges adjacent damage and services CEF more frequently during wheel input. [Live CEF checks](tests/smoke_web.lua) cover scrolling both ways with shared memory and tile uploads.
  - A local Xvfb run used a 960 × 640 viewport, a 384 px scrolling gradient with fixed margins and a Unix socket viewer. Across 16 bursts per build and mode (12 ticks per burst, 16 ms apart), median time to the first viewer commit fell from 66.5 to 29.9 ms with shared memory. Tile results varied more between runs (pooled medians 33.7 and 31.2 ms). Frame intervals stayed near 32–33 ms. These measurements exclude SDL presentation and SSH.
  - [x] **CEF child exits.** With CEF 158.0.7, replacing [`exit(subprocess)`](plugins/web/main.c) with a return from main reproduced two `stack smashing detected` warnings. Linux socket credentials on stderr and matching process command lines identified both writers as Chromium `unzip.mojom.Unzipper` utilities. Keep the existing exit path. [`make smoke-web`](tests/smoke_web.lua) now fails on the warning even when the pixel checks pass. The current build stayed quiet during 65-second holds in both upload modes. Under Hyprland the socket viewer received the expected colors when scrolling both ways before and after the hold. Physical wheel feel remains unmeasured.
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

- [ ] **Lua-configurable mappings (M5.1).** On the server host, let users remap or disable leader, Overview and per-app shortcuts in Lua. Keep the existing defaults for unspecified keys and generate Leader+? help from the active mappings. Test that remapped keys work and disabled shortcuts disappear from help.

- [x] **Bold terminal text.** The renderer looks for a matching bold face alongside a configured `-Regular.ttf` or `-Regular.otf` file. [GUI tests](tests/test_gui.c) compare styled cells with the bold face and verify neighboring regular cells. Synthetic bold remains the fallback.
- [x] Verify managed [Foot profile](contrib/foot.lua) settings. At 29 px, Iosevka NFM measures 15 × 37 px per cell. The managed terminal receives the grid, zero scrollback and selection colors. The viewer receives the font and pointer settings. New windows clear inherited settings omitted from the current profile.
- [x] [`make smoke-tabs-wayland`](tests/native/tabs.cpp) checked white text on a green selection in the Foot profile’s 15 × 37 cells, then opened a tab with right Ctrl+Space followed by `c` on nested Qt Wayland. Separate checks covered the Gogh palette, block cursor and pointer hiding and restoration.
- [x] [`make smoke-hyprland`](tests/test_hyprland_headless.sh) verified 15 × 37 red and green cells and focused Ctrl+Space then `c` without keyboard leave on Hyprland 0.57.2 under headless labwc at scale 1. The test checks that Return cancels the stop prompt with both sessions intact and that `y` stops only the selected session. Separate checks at 1280 × 720 covered both Ctrl keys, all 16 Gogh swatches, white text on green selection, the block cursor and pointer hiding and restoration.
- [ ] Manual follow-up on the original Hyprland desktop. Confirm the Foot profile, both physical Ctrl keys followed by Space then c, and the stop prompt. OSC 52 writes follow the existing clipboard policy. URL highlighting and OSC 52 reads remain unmatched.
- [x] Import compatible tmux settings. The [sample](contrib/tmux.lua) maps the prefix and folder roots. The [guide](docs/guide.md#tmux-settings) covers the Foot profile, desktop and editor settings, and unsupported options.

## Long-term future — Portability (Windows, macOS, BSD, all architectures)

Very long-term goal: one codebase that builds on Windows, macOS, Linux and the BSDs on every common architecture, where any client, server or plugin can connect to any other regardless of platform. Today the code is POSIX with Linux-specific parts and has no `_WIN32` or `__APPLE__` paths. Findings from a grep audit on 16 December 2026, not verified by building on other systems:

- [ ] **macOS and BSD build and startup.** Replace `/proc/self/exe` in [main.cpp](tools/cli/native/main.cpp), guard `<sys/prctl.h>` and `PR_SET_PDEATHSIG` in [support.cpp](tools/cli/native/support.cpp), and use libsodium `randombytes_buf` instead of `getrandom` in [n2t_client.c](libn2t/n2t_client.c). Add fallbacks for `accept4`, `pipe2`, `MSG_NOSIGNAL` and `SOCK_CLOEXEC`/`SOCK_NONBLOCK`, which macOS lacks. Check `setlocale("C.UTF-8")`. Replace `-lutil`, `-Wl,--wrap` and the hardcoded `.so` with per-platform link settings.
- [ ] **Peer credentials outside Linux.** Tracked as a security issue in [S1](#security-fix-first).
- [ ] **Socket location.** Move the five copies of the `XDG_RUNTIME_DIR` → `/tmp/n2t-UID.sock` fallback (C, bridge and [Lua](protocol/n2t_proto.lua)) into one place. Prefer per-user `$TMPDIR` on macOS and respect the 104-byte `sun_path` limit on macOS and BSD.
- [ ] **Linux-only features.** Live terminal cwd (`/proc/PID/cwd`), pidfd exit tracking and `PR_SET_CHILD_SUBREAPER` compile out elsewhere. Add equivalents (`proc_pidinfo`, `kqueue` `EVFILT_PROC`, `procctl`) or document the gaps.
- [ ] **Windows platform layer.** Put spawn, IPC, PTY, shared memory and the event loop behind `libn2t`. Windows needs replacements for Unix sockets with `SCM_RIGHTS` fd passing, `fork`/`exec`/`waitpid`/signals, `posix_openpt` (ConPTY), `poll` over mixed handles, `flock`, `shm_open` and POSIX paths. Consider a client-only Windows build (GUI + SSH) first.
- [ ] **Cross-platform protocol semantics.** The wire encoding is already platform-neutral. Decide whether paths, working directories and commands are opaque host-owned strings or normalized, and handle Windows drive letters, separators and UTF-16. The SSH remote path runs `n2t-bridge` through the remote login shell, which is cmd or PowerShell on Windows OpenSSH. Review TCP transport authentication for non-SSH peers.
- [ ] **Packaging and distribution.** Make binaries relocatable (`$ORIGIN`/`@rpath` instead of build-tree rpaths). Vendor or statically link dependencies that distros rarely ship (Zig 0.17.x, SDL3, CEF). Add macOS app bundles, codesigning and notarization, and a Windows build without GNU Make or pkg-config.
- [ ] **Architectures and CI.** Add FreeBSD, macOS and native arm64 CI jobs. Test an x86_64 client against an arm64 server over SSH. Check `stdatomic` memory orders and plain-`char` signedness on aarch64.
