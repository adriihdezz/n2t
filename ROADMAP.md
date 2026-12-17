# n2t

n2t is a networked graphical environment where independent programs can feel as integrated as the apps shipped with it. A developer should be able to add an application, replace the picker or write a viewer in any language using published protocols, without editing the core.

In the target design, one `n2t` command provides the CLI and headless server. A replaceable viewer captures input and renders the result. The server routes events to applications, maintains independent desktops and composes drawing updates. Over SSH the destination host supplies the apps, desktop components and shortcuts. People can share an app without sharing their tab switches, searches or dialogs.

Read the **[product vision](docs/product.md)** for the intended experience, component responsibilities, examples and open decisions. The **[user guide](docs/guide.md)** documents the current build.

## Product migration

This is the forward plan. The v0.3 working tree and earlier phases below record implementation history. The steps here are open until their completion checks pass. They do not change the contents or release claims of any existing archive.

**Start here.** S1, M0–M6, the Standard SDL Cutover (Phases A–C), M7.2 and M7.3 are complete. The [M7.1 retest](docs/migration/m7-validation.md#post-review-retest-2026-12-17) predates the cutover. Physical checks, live tailnet/WAN tests, desktop presentation, smoke fixtures, follow mode and the seven [research tracks](#research-driven-improvements-proposed) remain open.

### M0 — Establish the baseline

- [x] **M0.1 Record the boundaries.** Trace a local launch and an SSH launch from [command dispatch](tools/cli/native/command.cpp) through the [supervisor](tools/cli/native/manager.cpp), [tab coordinator](tools/cli/native/tabs.cpp), [viewer](gui/main.c) and [server](server/n2t_server.c). List app-specific branches, private messages, inherited settings and file paths. Assign each to a public operation, a plugin or a temporary compatibility path. See [migration boundaries](docs/migration/boundaries.md).
- [x] **M0.2 Capture regressions and cost.** Run the current unit, plugin, picker, tab, read-only, multiplayer and SSH suites. Record startup, search, first preview, tab switch, key-to-frame time, bytes and idle cost locally and over a delayed connection. Mark unmeasured cases. Keep the same workloads for M7. See [migration baseline](docs/migration/baseline.md) and [raw results](docs/migration/baseline-results/).

### M1 — Discover an independent application

- [x] **M1.1 Specify discovery.** Define the standard and user plugin directories, roles, IDs, compatibility, explicit overrides and conflict reporting. Prefer a single executable that describes itself. Resolve trust, bounded discovery and failure handling before running descriptors. Document when a manifest is needed. Distinguish installed apps from live sessions. See [discovery specification](docs/migration/discovery.md).
- [x] **M1.2 Replace the fixed catalog.** Replaced the compiled `programs` table and Lua app allowlist with a unified discovery-backed catalog ([catalog.cpp](tools/cli/native/catalog.cpp), [descriptor.cpp](tools/cli/native/descriptor.cpp), 14 built-in `*.n2t.json` manifests, and dynamic ID validation in [n2t_config.lua](tools/cli/n2t_config.lua)) driving CLI dispatch, help, [picker forms](tools/cli/native/picker.cpp), SSH catalog queries and launch validation. Verified 6/6 suites (57/57 smoke cases) plus trust, conflict, pagination, positional-gap and install/removal refresh checks.
- [x] **M1.3 Prove discovery outside the tree.** Shipped standalone Python app [n2t-counter](examples/external-app/n2t-counter) with zero core edits. Verified 8/8 via [test_m1_3_discovery.sh](tests/test_m1_3_discovery.sh): local and OpenSSH server-only discovery, descriptor help, picker visibility, missing required argument rejection, duplicate ID conflict, broken neighbor isolation, and removal hiding launch choices while keeping both running sessions interactive. The [M7 retest](docs/migration/m7-validation.md#post-review-retest-2026-12-17) confirmed the fixture fix in the stock script.

### M2 — Separate the headless core from the viewer

- [x] **M2.1 Provide one entry point.** Added `make core` headless build (zero SDL, display, Ghostty, CEF or desktop plugin dependencies; verified via `ldd` and stripped `pkg-config`), shared `n2t_server_main()` between `n2t server run` and `n2t-server`, and preserved `start`, `status`, `stop` and local autostart independently of viewer lifetime. See [headless split](docs/migration/headless-split.md).
- [x] **M2.2 Resolve the viewer locally.** Wired `n2t gui` (`--viewer`, Lua `Config.viewer`) and bare `n2t` to resolve viewers through the public `viewer` role with `n2t plugins --viewers` and actionable guidance when none is installed. Audited bridge, connect helper, relative executable lookup and relocatable `$ORIGIN` Ghostty `RUNPATH`, preserving compatibility entry points. Verified via `test-cli-native`, `smoke-cli` (8/8) and `smoke-continue` (5/5).
- [x] **M2.3 Verify the split.** Verified 12/12 via [test_m2_split.sh](tests/test_m2_split.sh): clean headless `make core` with graphics libraries denied, zero graphics linkage, real OpenSSH connection to a headless server with `n2t-alt-viewer`, viewer exit leaving the service running, reconnect preserving session state, and missing optional apps (`web`, `pdf`) leaving core and remaining apps usable. The [M7 retest](docs/migration/m7-validation.md#post-review-retest-2026-12-17) confirmed the fixture fix in the stock script.

### M3 — Make session management public

- [x] **M3.1 Define the public operations.** Specify catalog queries, launch readiness and errors, list and watch, attach and release, rename, persistence, stop and continuation. Define ownership, access checks, stable launch identity, request correlation and behavior after a disconnect. Decide which capabilities each role needs before giving plugins access to other sessions. See [session operations specification](docs/migration/session-ops.md).
- [x] **M3.2 Implement and negotiate.** Added 21 public catalog/session management messages and seven capability bits to [protocol/n2t.json](protocol/n2t.json), regenerated byte-identical C, Lua and Zig bindings via [tools/n2t-gen](tools/n2t-gen), extended [libn2t/n2t_client.h](libn2t/n2t_client.h) and [server/n2t_server.c](server/n2t_server.c) with capability negotiation, spectator non-escalation, preview isolation, watches, launch_id verification and continuation history, and documented protocol 1.1 in [docs/rfc/n2t-protocol.typ](docs/rfc/n2t-protocol.typ). Verified via [protocol/tests/check.sh](protocol/tests/check.sh) (C/Lua/Zig interop, older 1.0 peers, invalid frames, spectator denial, ASan/UBSan/LSan) and all 25 C suites.
- [x] **M3.3 Move management to the destination.** Migrated CLI and desktop callers onto the destination host's public management path ([destination.cpp](tools/cli/native/destination.cpp), [managed.hpp](tools/cli/native/managed.hpp), [manager.cpp](tools/cli/native/manager.cpp), [tabs.cpp](tools/cli/native/tabs.cpp)) with trusted admission, scoped viewer connections, external picker catalog/watch/launch access, hidden-tab leases, generic early launch failure detection, read-only ceilings, `launch_id` identity checks and deferred SSH release. Verified stale names, reused IDs, reconnect, failed pinning, two-viewer app exit and spectator non-recording across `test-cli-native`, `smoke-cli` (8/8), `smoke-continue` (6/6), `test_server` and [protocol/tests/check.sh](protocol/tests/check.sh).

### M4 — Compose an independent desktop for each viewer

- [x] **M4.1 Add server-owned desktop state.** Added protocol 1.2 (`0x0701..0x070B`, 3 capability bits) in [protocol/n2t.json](protocol/n2t.json) with regenerated C/Lua/Zig codecs, client helpers in [libn2t/n2t_client.h](libn2t/n2t_client.h), server-owned desktop state in [server/n2t_server.c](server/n2t_server.c), and replaceable layout manager switching verified in [protocol/tests/desktop.c](protocol/tests/desktop.c). See [desktop-state design](docs/migration/desktop-state.md).
- [x] **M4.2 Present independent sessions together.** Extended [server/n2t_scene.c](server/n2t_scene.c) and [server/n2t_server.c](server/n2t_server.c) for cross-session desktop presentation reusing committed frames and damage with ownership/ACL enforcement and strict preview isolation (no resize, focus, interactive viewer count or lifetime extension). Verified under regular and ASan/UBSan + LSan builds.
- [x] **M4.3 Route input through the server.** Implemented layered hit testing, pointer capture (including focus-resize revalidation and focus-loss release), clipping, scale, fixed canvas margins, keyboard and IME (`TEXT_EDITING`) routing, independent multi-viewer tab switches and private overlays, spectator blocking and slow-viewer isolation. Verified via [protocol/tests/check.sh](protocol/tests/check.sh) and [docs/rfc/n2t-protocol.typ](docs/rfc/n2t-protocol.typ).

### M5 — Provide replaceable desktop plugins

Server-hosted `n2t-commands` and `n2t-picker` accept a stop confirmation only after the viewer sends `FRAME_ACK` for the prompt on its private desktop UI.

- [x] **M5.1 Provide commands and help.** Implemented contextual command registry, Lua mapping/disabling resolver, conflict detector, dynamic `Leader+?` help generator, prefix/modal/stop-confirmation engine in [n2t_commands.c](libn2t/n2t_commands.c) and replaceable server-hosted plugin [plugins/commands/main.c](plugins/commands/main.c) (`commands.n2t.json`), with destination Lua validation in [n2t_config.lua](tools/cli/n2t_config.lua). Verified via [test_commands.c](tests/test_commands.c) (regular, Lua 5.1/5.4/5.5, ASan/UBSan/LSan), conflict diagnostics across all modes, headless linkage checks and live `n2t-alt-viewer` rendering without SDL. See [commands-help spec](docs/migration/commands-help.md).
- [x] **M5.2 Provide the picker and Overview.** Implemented All, Running, Folders, launch forms, Overview grouped rows (up to 9 live preview-only cards) and Esc restoration in server-hosted [plugins/picker](plugins/picker/main.c) (`default-picker.n2t.json`, `roles: ["desktop"]`, `provides: ["picker", "overview"]`) reusing [picker_core.c](plugins/picker/picker_core.c) and public catalog/session/drawing/input operations with read-only enforcement. Demonstrated the independent substitute picker [n2t-alt-picker](examples/external-picker/n2t-alt-picker) against the server and verified all four modes under `-Werror` and ASan/UBSan/LSan in [test_picker.c](tests/test_picker.c).
- [x] **M5.3 Provide tab management.** Implemented replaceable server-hosted tab manager [plugins/tabs](plugins/tabs/main.c) (`tabs.n2t.json`, `tabs_core.{h,c}`) preserving ordering, group transfers, `◆` pin markers, rename, single-tab/window detach, stop confirmation, hidden sessions, `launch_id` restoration and read-only enforcement via public M3/M4 operations with zero SDL linkage. Wired into [Makefile](Makefile) and [tools/dist.sh](tools/dist.sh), and verified forced restart + replacement manager takeover without terminating apps, 45s lease renewal, stock X11/Wayland tab workflows, and [test_tabs_plugin.c](tests/test_tabs_plugin.c) under regular and ASan/UBSan/LSan builds.

### M6 — Prove interchangeability and inventory private paths

- [x] **M6.1 Support desktop presentation and input in SDL.** Added protocol 1.2 desktop negotiation, scene rendering, routed input, multibyte IME (`TEXT_EDITING`) and frame acknowledgements to [gui/main.c](gui/main.c) and [n2t_gui_render.c](gui/n2t_gui_render.c) and removed hardcoded app catalogs, app-name branches and app help tables. M6.1 checks covered read-only access, IME and destination isolation under Xvfb.
- [x] **M6.2 Run three external implementations.** Built three standalone Python stdlib implementations outside core — app [n2t-counter](examples/external-app/n2t-counter), desktop picker/overview [n2t-alt-picker](examples/external-picker/n2t-alt-picker), and second viewer [n2t-alt-viewer](examples/external-viewer/n2t-alt-viewer) — requiring zero private headers, zero SDL and zero core edits. Independently verified 8/8 via [test_m6_2_external.sh](tests/test_m6_2_external.sh): user-dir discovery, Unicode app launch, dynamic `Leader+?` help, live preview-only without changing leases, shared updates across both `n2t-sdl` (Xvfb) and `n2t-alt-viewer`, `n2t-tabs` tab switching, and reconnect on both viewers.
- [x] **M6.3 Inventory compatibility code.** Documented executable, socket, environment and built-in dependencies, installation migration, protocol 1.0–1.2 interoperability and [retirement criteria](docs/migration/compatibility.md#retirement-decision).
- [x] **Retire private SDL coordination (Phases A–C).** Standard SDL (`n2t` / `n2t-sdl`) defaults to Protocol 1.2 desktop output. The destination runs the M5 plugins `n2t-tabs`, `n2t-picker` and `n2t-commands --route`. The CLI retains its non-desktop fallback. Removed `gui/legacy_tabs.inc`, `gui/n2t_gui_leader.{c,h}`, `tests/gui_leader.c` and embedded picker linkage from `n2t-gui`.
- [ ] Update `smoke-tabs`, `smoke-picker`, `smoke-ssh-cli` and `smoke-viewer-close` for Protocol 1.2. They still match legacy window titles.
- [ ] Implement dynamic desktop window titles in [destination.cpp](tools/cli/native/destination.cpp).

### M7 — Validate daily use and distribution

- [ ] **M7.1 Daily-drive the result.** Complete the [physical Hyprland, hardware key-to-display latency and live tailnet/WAN checks](docs/migration/m7-validation.md#hardware-and-external-checks-remaining-for-the-users-physical-desktop). The [retest](docs/migration/m7-validation.md#post-review-retest-2026-12-17) measured 0.472 ms local echo p50. In single delayed SSH samples, Running was 3.62× faster and Overview 2.14× faster than initial M7.
- [x] **M7.2 Decide the last-close policy after daily use.** Finalized the decision in [last-close-policy.md](docs/migration/last-close-policy.md) and updated [docs/guide.md](docs/guide.md) together with [tests/native/cli.cpp](tests/native/cli.cpp): preserve distinct normal close (stops temporary apps immediately, keeps pinned apps), explicit detach (`Leader+d` / `Leader+Shift+d`), viewer/process loss grace (`expires_in`), identity-checked reconnection, and writer-only continuation (`-c`/`--continue`, spectator close never records relaunch recipes, explicit stop never relaunched), keeping optional follow mode strictly separate from default independent desktops. Verified `smoke-cli` (8/8), `smoke-continue` (6/6), Lua mapping examples and all 29 links.
- [x] **M7.3 Ship and verify clean installations.** Added repeatable [test_m7_3_install.sh](tests/test_m7_3_install.sh) verifying selected extracted ZIP files against source (the current manifest expands to 330 unique files including notices, developer materials and examples), relocated headless `make core` install (zero graphics/Ghostty/CEF linkage, start/status/stop), relocated standard desktop bundle (14/14 standard plugins, relocatable `$ORIGIN` Ghostty `RUNPATH`, optional `web`/`pdf` omission), and all 8/8 external demonstrations against the packaged build. Updated [docs/packaging.md](docs/packaging.md), [docs/guide.md](docs/guide.md), [docs/paper/n2t-paper.typ](docs/paper/n2t-paper.typ) (18 pp.) and [docs/rfc/n2t-protocol.typ](docs/rfc/n2t-protocol.typ) (29 pp.), verifying both compile with `typst compile`.
- [ ] **Follow mode.** Decide whether to support it. Define consent, privacy, input authority and exit criteria before implementation.
- [ ] **Animations.** Optional, lightweight UI transitions (e.g., Overview open/close, group switching, modals) controlled via Lua config. Deferred until all core functionality is implemented.

## Research-driven improvements (proposed)

Follow the [research proposals and comparison protocol](docs/migration/research-proposals.md). Start with tracing. Alternate baseline and prototype for 30 paired launches per profile, reporting raw samples, median, p95 and failures. Keep Unix and unshaped SSH controls. Confirm promising results on a real WAN and physical display.

### [X-Trace: A Pervasive Network Tracing Framework](https://www.usenix.org/legacy/events/nsdi07/tech/full_papers/fonseca/fonseca.pdf)

- [ ] **Check** — Trace SSH starts, manager requests, destination work, first commit and first usable picker frame with opaque trial IDs. Separate framed and encrypted bytes.
- [ ] **Proposal** — Trace idle input through SDL, ACK and presentation. If complete frames wait, present at the next desktop boundary and compare visible p95, CPU and throughput with tracing off.

### [Network File System (NFS) Version 4 Minor Version 1 Protocol](https://www.rfc-editor.org/rfc/rfc8881.html#section-16.2)

- [ ] **Check** — [tabs.cpp](tools/cli/native/tabs.cpp) already combines startup requests. Count remaining `_rpc` exchanges before `_view` for All, Running and Overview with fresh and reused SSH connections.
- [ ] **Proposal** — Compare the existing combined request with separate start and present requests. Verify All starts once and Running reuses the returned window. Preserve scoped viewing and old peers. Test partial failure and lost replies for duplicate leases and orphan windows.

### [Zstandard Prefix-Dictionary Delta (RFC 8878)](https://www.rfc-editor.org/rfc/rfc8878) & [VCDIFF (RFC 3284)](https://www.rfc-editor.org/rfc/rfc3284.html)

- [ ] **Check** — Replay typing, scrolling, filtering and resize. Compare `ZSTD_CCtx_refPrefix` (zero new deps, already linked) and VCDIFF against the smaller of raw DRAW and standalone Zstd, including p95, CPU and memory.
- [ ] **Proposal** — Only if beneficial, negotiate prefix-delta against the exact acknowledged surface and attachment. Retain the full scene and resend it on resize, reconnect or uncertain state.

### [Salsify: Low-Latency Network Video through Tighter Integration between a Video Codec and a Transport Protocol](https://www.usenix.org/conference/nsdi18/presentation/fouladi)

- [ ] **Check** — Stall one viewer during animated previews and typing. Record queue depth, ACK intervals, preview age and visible key latency for both viewers.
- [ ] **Proposal** — Defer unsent previews above one interval of estimated drain time. Keep the newest complete state, preserve foreground and partially written frames, and reject starvation, hash differences or slower fast viewers.

### [Capsicum: Practical Capabilities for UNIX](https://www.usenix.org/conference/usenixsecurity10/capsicum-practical-capabilities-unix)

- [ ] **Check** — Give an external Overview only LIST, WATCH and preview VIEW. Revoke during queued delivery, replace the launch and reconnect. Verify isolation across two desktops.
- [ ] **Proposal** — If direct checks need excess authority, bind a restricted reference to the connection, desktop, launch and operations. Recheck rights at delivery and compare state and restart costs.

### [Design of the EROS Trusted Window System](https://www.usenix.org/conference/13th-usenix-security-symposium/design-eros-trusted-window-system)

- [ ] **Check** — Use distinct clipboard markers on two viewers. Check modal, focus, reconnect and delayed-reply races for exactly one delivery to the intended writer.
- [ ] **Proposal** — Compare committed text with bounded UTF-8 paste authorized once per gesture, launch and focus generation. Reject stale focus and test multiline and IME duplication before adding wire operations.

### [Tolerating Latency in Replicated State Machines Through Client Speculation](https://www.usenix.org/conference/nsdi-09/tolerating-latency-replicated-state-machines-through-client-speculation)

- [ ] **Check** — Replay synthetic input offline, including no-echo prompts, composition, shortcuts, focus loss and concurrent writers. Count wrong characters and potential savings.
- [ ] **Proposal** — Prepare eligible glyphs off-screen only. Reveal on matching authoritative draws and discard on mismatch, focus change or disconnect. Exclude sensitive or unknown contexts, never replay input and compare CPU cost with presentation gains.

### [Synchronized Output (DEC Private Mode 2026)](https://gist.github.com/christianparpart/d8a62cc1ab659194337d73e399004036)

- [ ] **Check** — Measure commit counts and torn frames during rapid Neovim/TUI redraws over Unix and delayed SSH.
- [ ] **Proposal** — Gate `n2t_client_frame_commit` in [plugins/term/main.c](plugins/term/main.c) while mode 2026 is active (with a 20–50 ms safety timeout) to eliminate torn TUI frames and cut redundant SSH commits.

### [QUIC (RFC 9000)](https://www.rfc-editor.org/rfc/rfc9000) & [Unreliable Datagrams (RFC 9221)](https://www.rfc-editor.org/rfc/rfc9221)

- [ ] **Check** — Measure foreground typing p95 under 1–3% packet loss while Overview previews or raster apps stream over TCP/SSH.
- [ ] **Proposal** — Evaluate a QUIC transport sidecar separating control/input, foreground draw lists and replaceable preview datagrams, enabling 0-RTT Wi-Fi/roaming recovery while keeping SSH stdio as fallback.

### [Landlock LSM: Unprivileged Access Control](https://www.kernel.org/doc/html/latest/userspace-api/landlock.html)

- [ ] **Check** — Audit post-startup filesystem and network access required by `n2t-image`, `n2t-pdf`, `n2t-tabs`, `n2t-picker` and `n2t-commands`.
- [ ] **Proposal** — Add an unprivileged Landlock self-sandboxing helper in `libn2t` that works even without user namespaces, complementing `bwrap`.

### [Qubes OS GUI Virtualization Architecture](https://www.qubes-os.org/doc/gui/)

- [ ] **Check** — Audit how `n2t-tabs` and `n2t-picker` visually distinguish local, remote SSH/tailnet and read-only surfaces.
- [ ] **Proposal** — Render compositor-owned host/trust-domain color badges on the tab strip and Overview headers to prevent remote UI spoofing.

### [Wayland `wp_presentation`](https://wayland.app/protocols/presentation-time) & [THINC](https://www.cs.columbia.edu/~nieh/pubs/sosp2005_thinc.pdf) / [RFB CopyRect (RFC 6143)](https://www.rfc-editor.org/rfc/rfc6143)

- [ ] **Check** — Capture `wp_presentation` scanout timestamps on physical Hyprland to close the after-`SDL_RenderPresent` blind spot, and compare scroll bandwidth on `n2t-pdf`/`n2t-web` with and without `CopyRect`.
- [ ] **Proposal** — If scroll bandwidth dominates WAN traffic, add bounded `CopyRect` blits for raster surfaces with full-tile fallback on resize.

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
- **Wire protocol:** Wayland-inspired little-endian framing with a packed 12-byte header and unpadded fields, a declarative schema (`protocol/n2t.json`), a code generator (`tools/n2t-gen`), a C SDK (`libn2t`), and generated C, Lua and Zig bindings.
- **Multiplatform & multiprotocol GUI client (`n2t-gui`):** C + **SDL3** (`SDL_MAIN_USE_CALLBACKS` for Wayland, X11, macOS, Windows, and Emscripten/WASM compatibility) + GPU rendering + glyph atlas (FreeType/HarfBuzz/`SDL3_ttf`).
- **Transports:**
  - Local Unix domain sockets (+ `memfd`/shm fast-path).
  - SSH stdio transport (`ssh host n2t-bridge`) with zero extra auth setup.
  - Encrypted/authenticated TCP (`libsodium`/Noise or TLS) — works natively over Tailscale/WireGuard/LAN.
  - RFC 6455 WebSocket upgrade on the C server so WASM browser clients speak the exact same binary protocol.
  - The optional Go sidecar in `contrib/n2t-tsnet` connects to Tailscale without adding Go to the C server.
- **Windowing & composition:**
  - **Native app tabs:** The destination runs `n2t-tabs` to manage each desktop’s tabs. Switching tabs leaves other sessions running.
  - **In-server composition:** Plugins can compose child surfaces for compound apps. The layout plugin supports splits independently of the managed tab workflow.
- **Screen sharing by default:** Multiplayer input by default (all attached clients can interact, with `--read-only` spectator mode) and configurable resize policies (`active`, `min`, `fixed`).
- **Terminal engine:** Pin `ghostty-org/ghostty` (MIT) in `thirdparty/ghostty` and build `libghostty-vt` via Zig (`-Demit-lib-vt`) behind a clean `vt_backend.h` interface.
- **Research & Typst documentation:** For every major design problem, search and cite relevant systems/academic papers and record the rationale, alternatives, and benchmarks in:
  - `docs/paper/n2t-paper.typ` (IEEE format via `wired-ieee`)
  - `docs/rfc/n2t-protocol.typ` (IETF RFC format via `teletype-rfc`)

## Repository Layout

```text
n2t/
├── Makefile
├── protocol/           # n2t.json schema + generated C/multi-lang protocol specs
├── tools/              # Native C++ CLI (cli/native/), schema generator and dev tools
├── thirdparty/         # flag.h, conf.h, cum.h, fstr.h, utf8proc, pinned Ghostty
├── libn2t/             # Core C library: framing, draw lists, transport, plugin SDK
├── server/             # n2t-server: event loop, sessions, surfaces, composition, sharing
├── gui/                # n2t-gui: SDL3 desktop + WASM client & hybrid renderer
├── plugins/            # First-party plugins (term, picker, image, imgui, layout, nvim, ...)
├── examples/           # External app, picker and viewer
├── contrib/            # Optional adapters (e.g. n2t-tsnet Tailscale sidecar)
├── tests/              # Unit, integration, protocol, and benchmark suites
└── docs/
    ├── product.md      # Intended user experience and component responsibilities
    ├── migration/      # Contracts, validation reports and measurements
    ├── paper/          # Typst IEEE technical decisions paper + refs.bib
    └── rfc/            # Typst RFC wire protocol specification
```

## Development Workflow

1. Pick one scoped task. Parallel tasks must be independent and touch separate files.
2. **Implement** the smallest clean change. Use native C or C++ for the core, first-party plugins and benchmarks.
3. **Test** with a focused regression test and the full suites. For performance-sensitive work, compare native benchmarks before and after on identical hardware with the same flags and inputs.
4. **Independent Review & Verify** — Have a fresh reviewer check correctness, simplicity and performance. Fix issues and repeat verification until clean.

Update affected docs alongside the change, including `README.md`, `ROADMAP.md`, `docs/guide.md`, `docs/product.md`, `docs/paper/n2t-paper.typ` and `docs/rfc/n2t-protocol.typ`.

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
- [x] **P2.3 Multiplayer screen sharing & event routing**: Implement multi-client attach to the same surface, multiplayer input fan-in + `--read-only` spectator mode, configurable viewport resize policies (`active`, `min`, `fixed`), focus/clipboard routing, and server-side custom event pub/sub between plugins (e.g., cwd/nvim sync).

## Phase 3 — Multiplatform `n2t-gui` Client (C + SDL3 + WASM)

- [x] **P3.1 SDL3 shell & input pipeline**: Implement `n2t-gui` using SDL3 (`SDL_MAIN_USE_CALLBACKS`), `flag.h` CLI (`--connect`, `--surface`, `--read-only`, `--resize-policy`), `conf.h` config, HiDPI scaling, keyboard/mouse/scroll/IME/clipboard translation to `n2t` events, and Gogh/base16 default palette.
- [x] **P3.2 Hybrid renderer (vector/text/grid + raster tiles/shm)**: Implement GPU-accelerated rendering of all `n2t` draw commands, font loading & glyph atlas (FreeType/HarfBuzz or `SDL3_ttf`), dirty-rect raster texture uploads, and zero-copy local shm/memfd mapping.
- [x] **P3.3 WASM build target & browser loader**: Wire Emscripten/WASM target in `Makefile` (`gui/wasm/`), WebSocket transport adapter for browser builds, and minimal HTML/JS host page (verified in headless Chromium).

## Phase 4 — Plugin SDK, `libghostty-vt` Terminal & Picker

- [x] **P4.1 Plugin SDK (`libn2t` C API + multi-language codegen)**: Expose a minimal ergonomic plugin API in `libn2t`, extend `tools/n2t-gen` to emit Lua and Zig wire codecs, and build two tiny demo plugins (C + Lua) proving remote/multi-language operation.
- [x] **P4.2 Vendor `libghostty-vt` & VT backend interface**. Use `ghostty-org/ghostty` (MIT) at the pinned revision in `thirdparty/ghostty`, wire `zig build -Demit-lib-vt` into the build system, and wrap it behind a clean `plugins/term/vt_backend.h` interface with unit tests.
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
- [x] **P6.2 `n2t-pdf` PDF & live Typst viewer**: Render PDF pages as tiled raster surfaces with smooth zoom/scroll and file-watch live reload (usable to preview `build/docs/n2t-paper.pdf`).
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
- [Benchmark instructions](tools/bench/README.md) cover Unix, emulated WAN and OpenSSH. The [results](docs/paper/bench-results/) include 54 runs of 30 measured actions. `make docs` builds the [paper](docs/paper/n2t-paper.typ) and [protocol draft](docs/rfc/n2t-protocol.typ) under `build/docs`.

## v0.3 working tree — 16 December 2026

The [thesis](docs/paper/n2t-paper.typ) records the workloads and limits. These changes are unreleased.

- [x] **Niri-style session overview.** [Session Overview](docs/guide.md#tabs-and-picker) replaces the Tree list with groups in rows and live tab previews side by side in the same window. Arrows or hjkl move the focus border between cards, Enter opens the focused tab, and Esc returns to the previous app. The viewport limits live read-only previews to nine visible cards and reuses the existing grouped snapshot, search and session actions. The [picker tests](tests/native/picker.cpp) cover scrolling, double-click selection and saved groups under Xvfb. The [tab tests](tests/native/tabs.cpp) cover live updates, navigation and session actions under Xvfb and nested Qt Wayland. The [OpenSSH tests](tests/native/ssh_cli.cpp) verified live previews and same-window return with Esc and Enter.

- [x] **Overview editing and shortcut help.** [Overview controls](docs/guide.md#tabs-and-picker) move tabs with Shift+hjkl, jump with g/G, rename with r, toggle ◆ persistence with p, detach with d and confirm stop with x. Leader+Shift+d detaches one tab. Folder terminals preserve dots.

- [x] **UTF-8 across the CLI, viewer and plugin menus.** [Local](tests/native/cli.cpp) and [SSH](tests/native/ssh_cli.cpp) sessions preserve Unicode names and folder paths. [Editing](tests/test_picker.c) and [paste](tests/native/picker.cpp) keep combining marks and joined emoji together. Tab labels and prompts clip by display cells. Files and the native picker match equivalent accented spellings without changing paths. The [renderer](tests/test_gui.c) uses the bundled [utf8proc](thirdparty/README.md#unicode) tables for text layout. Native font fallback uses Fontconfig when available. Browser glyph coverage depends on the bundled font.

- [x] **Picker search.** All, Running and Folders accept search text immediately. The Launcher plugin, Files and Session Overview start in navigation mode. Press `/` to search. While search is open, printable keys including hjkl and / enter text. Esc clears the search and returns to navigation. Ctrl+N moves down and Ctrl+P moves up. In the native picker, Ctrl+Shift+P toggles persistence. Enter launches an app with defaults. Backspace opens its launch settings when the query is empty and deletes text while editing.

- [x] **Keep overview focus centered.** Keep the selected preview at the same center point across horizontal and vertical moves, including at the ends. Show roughly one third of each available neighboring preview on the corresponding edge. Leave missing directions empty. Keep the session total in the corner. Preserve live updates, keyboard navigation, search, click and double-click. Picker and tab tests passed on X11 and nested Wayland, including uneven groups. The nine-preview limit remains.

- [x] **Terminal cell seams.** Render solid and partial blocks to cell boundaries and extend continuous box strokes. On the 15 × 37 Iosevka profile, a full block now fills 555 pixels instead of 490. Adjacent horizontal and vertical lines meet at full brightness.

- [x] **Overview navigation and preview startup.** The header shows the selected group and total sessions. The selected tab index and partial previews indicate neighboring tabs. Visible cards start read-only connections immediately and can display a ready local replay in the first frame. The viewer keeps at most nine live previews. In ten alternating pairs after warmup under Xvfb with SDL software rendering and one detached local terminal, median time from launching `n2t picker --overview` to the first captured terminal preview fell from 657 to 191 ms. Median viewer RSS at that capture fell from 120 to 19 MiB. These measurements include the X11 software framebuffer change and exclude SSH and hardware rendering.

### Application lifetimes

- [x] **One window from picker to app.** Bare `n2t` opens All in the [SDL viewer](gui/main.c). Choosing an app keeps the same window and viewer process. The destination [picker](plugins/picker/main.c) also provides Running, Folders and Overview.

- [x] **Keep folder names independent of pinning.** The [folder picker](tools/cli/native/picker.cpp) preserves a reused terminal’s pin state. New terminals follow the configured `term` defaults, temporary locally and persistent over SSH. Explicit names and SSH launches still default to persistent. Pin or detach before closing a temporary local folder terminal to keep shell jobs running.
- [x] **Distinguish close, detach and viewer loss.** The supervisor stops a temporary app on the last normal close. Deliberate detach pins the window’s apps. Only close and detach record the viewer’s exit in `--continue` history. A managed GUI killed by `SIGTERM` counts as viewer loss. Once the supervisor detects the last viewer’s loss, `n2t list --json` reports the temporary app’s reconnect countdown as `expires_in` (`--timeout`, default 30 seconds). The X11 two-tab tests passed for normal close, GUI SIGTERM and coordinator loss. [Supervisor](tools/cli/native/manager.cpp), [tab tests](tests/native/tabs.cpp)
- [x] **Guard read-only viewer shortcuts.** Read-only viewers ignore the persistence, stop and detach shortcuts and can close normally. Headless, X11, nested Qt Wayland and local OpenSSH checks passed, including after an SSH reconnect.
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
- [x] **Remote draw compression.** The [protocol draft](docs/rfc/n2t-protocol.typ) defines opt-in Zstd replay for viewers and spectators. In a 64 × 24 terminal on loopback TCP, mean downstream bytes per populated echo fell from 11,390 to 1,067 and four-line scroll from 15,363 to 1,449. The initial per-viewer implementation raised median server CPU per populated echo from 135 to 237 µs with one viewer. Prompt and legacy traffic stayed unchanged.
- [x] **Broadcast cost.** The server now tries Zstd once for eligible peers in the same commit. In a separate prototype comparison against per-viewer encoding, median server CPU per populated echo fell from 476 to 339 µs with two TCP viewers and from 1,490 to 819 µs with eight. Viewer bytes matched. Deferred replay and late joins encode independently.
- [x] **Populated echo latency.** With 10 Mbit/s and 20 ms delay each way on the viewer TCP connection, draw compression reduced median key-to-decoded-commit time from 50.451 to 42.007 ms. Unshaped loopback rose from 0.497 to 0.632 ms (150 keys per setting and profile). An integrated repeat gave 50.752 to 43.169 ms shaped and 1.436 to 1.838 ms unshaped with identical decoded data. See the [native benchmark](tools/bench/native/README.md) and [paper](docs/paper/n2t-paper.typ). These timings exclude SSH and display.
- [x] **SSH typing with draw compression.** On software Xvfb with local OpenSSH at 10 Mbit/s and 20 ms delay each way, median key-to-cursor time improved in all four pairs. Three saved about 7.5 ms and one saved 46.6 ms. Mean draw payload fell from 11,157 to 1,083 bytes. All 1,024 screen captures matched by edit state. Unshaped medians varied by about 40 ms in both directions.
- [x] **SSH timing breakdown.** All 128 unshaped edits reached decoded draw within 6.63 ms. Median SDL flush and presentation took 19.85 ms for fast edits and 56.77 ms for slow ones on software Xvfb. Unix sockets reproduced the delay. On the shaped path Zstd saved 8.47 ms from bridge output to SSH receipt. Pinning the GUI thread worsened p95.
- [x] **Raster allocation failure.** The initial retry freed drained output buffers over 2 MiB on scene staging `ENOMEM`. A 46 MiB pipe trial reclaimed 12 MiB and completed 200 commits without evicting viewers. Routine trimming raised CPU in all 12 repeated-burst pairs. The [server](server/n2t_server.c) now accounts for direct compressed staging, decode scratch and SHM damage. A resize discards deferred pixels and still releases the SHM buffer.
- [x] **Stalled raster viewers.** The server estimates the next allocation and retries when a stale image is freed. After 250 ms it can disconnect all holders of one stale image if every holder has been write-blocked for 250 ms. Unresolved pressure can still disconnect the producer at the one-second deadline. The [regression](tests/test_server_pressure.c) controls allocation failures and the clock.
  - Under a 30 MiB address-space limit on Linux pipes, four viewers stopped reading on successive full-frame updates. The previous server lost the producer on update six at 832 × 832 and update four at 1024 × 1024. The final server delivered ten pixel-checked commits to a responsive spectator in all 12 runs (two sizes, two pause patterns, three repeats). With no resumption it disconnected one stalled peer at 832 × 832 and two at 1024 × 1024. When the first viewer resumed 83 ms into update six, it received correct pixels on commits 1, 5 and 10 at both sizes.
- [x] **Interaction measurements.** Local software Xvfb showed a 30.88 ms p95 for 256 Bash edits and 31.35 ms for 256 screen erases. In ten paired OpenSSH trials, connection sharing improved repeat listings and close times without a consistent first-frame gain. These experiments predate draw compression.
- [x] **SSH compatibility.** Private OpenSSH and Xvfb checks covered live Tree preview, reattach and read-only viewing. A frozen beta server or beta receiving stack kept draw lists raw. Current endpoints compressed with either terminal version. All 24 decoded lists matched their respective initial or updated state.
- [x] **Folder picker regression.** After intermittent selection timeouts, the [test](tests/native/picker.cpp) explicitly focuses the viewer and waits for cancellation, the named folder window and shell input before reuse. All 22 focused repeats and 13 picker cases passed on Xvfb. The original timeout’s cause remains uncertain.
- [x] **Benchmark baseline.** The [reconstruction patch](tools/bench/baseline.patch) also reverses raster recovery, draw compression and the generated capability header. `tools/bench/build-pair.sh` defaults to the current directory, and the patch applies cleanly to the `v0.3.0-rc3` (RC1–RC3) snapshot rather than the post-M7 tree or the earlier frozen private beta. Use the private beta’s own script and patch with its extracted source. Server-only builds exclude UI and Unicode sources. Two builds of the snapshot matched the original 35-file pin and produced byte-identical manifests, servers, pipe servers and SDK archives for each role.
- [x] **Source capture.** [Packaging checks](docs/packaging.md) cover untracked sources, generated bindings, native benchmarks and pinned Ghostty. `make dist` writes `n2t-snapshot.tar.gz` and `n2t-snapshot.tar.gz.sha256` under `DIST_DIR` (default `build/dist`) and refuses to replace either. The archive extracts into `n2t-snapshot/`.
- [x] **Private beta.** Keep `build/n2t-source.zip` frozen at the [verified beta digest](docs/packaging.md#private-beta-zip). It predates draw compression. Use `make package BUILD_DIR=build/candidate` for current sources. [Collaborators](COLLABORATORS.md) identify their exact ZIP by SHA-256.
- [x] **Cleanup scope.** The old recipe selected all of `build` and `tests/bin` even with overrides. Simulated removal now selects listed outputs in the configured directories and excludes `dist`. The cause of the missing archives remains unknown.
- [x] **Ghostty pin.** The full snapshot includes Ghostty at `ebb232093749521599599e4f9455b6cad84d7ac8`. ZIP users fetch it separately. If Git does not track `.gitmodules` or the Ghostty gitlink, use the [pinned standalone checkout](COLLABORATORS.md#build-and-test).
- [x] **Fixed-size sessions.** The [viewer](gui/main.c) fits a fixed canvas into the content area and maps input back to surface coordinates. The [Xvfb regression](tests/native/readonly.cpp) verified pixels, terminal mouse reports, wheel input, margin suppression and drag release on focus loss. It covers both server and viewer fixed modes alongside active and minimum sizing. See the [usage guide](docs/guide.md#fixed-size-sessions).
- [x] **Browser message boundaries.** The [adapter](gui/wasm/n2t_wasm_ws.c) rejects incomplete and concatenated frames before queuing them. The [native tests](tests/test_gui.c) cover both cases, descriptor rejection and consecutive valid messages. [Build instructions](gui/wasm/README.md) use `make wasm`.
- [x] **Isolated network tests.** Two [local tsnet nodes](contrib/n2t-tsnet/README.md#local-integration-test) verified every byte of a retained 32 × 32 RGBA tile through the sidecar, first with Zstd replay and then raw after reconnect. A separate TCP test verified both viewers over three rounds each with and without 1% emulated loss. The loss run recorded 529 drops and 629 retransmitted segments.
- [x] **Local verification.** Before the cutover, the 25 native test executables included the SDL leader regression. Native CLI policy, protocol generation, live plugin, CEF, X11, nested Qt Wayland, local OpenSSH, benchmark replay and isolated tsnet checks passed. Headless Hyprland also passed with temporary copies of `labwc` and `wtype` in the isolated compositor environment.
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

- [x] **Shared native text grid.** [Immediate-mode controls](plugins/imgui/n2t_ui.h) and [grid helpers](plugins/imgui/n2t_grid.h) use the terminal profile. Neovim, picker lists, Tree, app labels and the tab strip previously mixed independent cell defaults, row-based font estimates and per-app font selection. The active tab now changes background without adding brackets. See the [architecture thesis](docs/paper/n2t-paper.typ) for layout and reattachment limits.
  - [x] Under Xvfb with software rendering, compared terminal, Neovim, tabs, All, Running and both Tree views at the defaults (16 px, 10 × 20) and with the local Iosevka NFM profile (29 px, 15 × 37). Switching from terminal to Neovim and back reused the tab glyph texture. Selection moved without shifting the labels.
- [x] **Tree previews and cursor contrast.** Overview scales cached previews within 1280 × 800 pixels. The terminal draws an opaque block cursor with contrasting text and restores the previous cell on movement. See the [preview](tests/native/picker.cpp) and [VT](tests/test_vt_backend.c) checks.
- [x] **Native picker.** C handles the SDL3 window, n2t rendering and fuzzy search with `picker_core.c` and `fstr.h`. The native CLI supplies a grouped session snapshot and dispatches actions. F5 refreshes the list. Only Overview streams live read-only previews through the n2t renderer.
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

- [x] **S1 — Enforce local peer checks across platforms.** Implemented `same_user_peer()` in [n2t_server.c](server/n2t_server.c) using `SO_PEERCRED` (`struct ucred` on Linux, `struct sockpeercred` on OpenBSD), `getpeereid()` on macOS/FreeBSD/NetBSD/DragonFly, and a compile-time `#error` on unsupported platforms. Verified with [test_server.c](tests/test_server.c) (same-UID handshake, mismatched UID, lookup error, short credentials) under regular and ASan/UBSan builds plus mocked syntax checks for BSD/macOS and unknown-platform `#error`.

Run `make smoke-terminal` for the X11 GUI regressions. Run `make smoke-terminal-wayland` for the same checks through SDL's Wayland backend. Both use a private Xvfb display, xauth, libXtst, ImageMagick, the SDL software renderer, a local server, and a scripted PTY shell. The Wayland target also needs Qt 6's `qml6` and Qt Wayland Compositor.

- **B1 — New-tab shortcut on the affected desktop.** The v0.1 mux shortcut passed X11 and nested Wayland checks with both Ctrl keys. For v0.2, new terminal tabs passed on X11 and nested Qt Wayland under Xvfb. Separate windows (`Shift+c`) also passed on both backends. On Hyprland 0.57.2 at scale 1, targeted shortcuts to an inactive workspace produced a Wayland keyboard leave between the prefix and `c`. This resets the prefix. A focused SDL probe passed with either Ctrl key for both `C-Space` and `C-b`. On the original Hyprland desktop, still check that `Ctrl+Space` followed by `c` within three seconds opens one tab without typing `c` in the focused terminal. Repeat with the other Ctrl key and try `--prefix C-b` if needed.
- [x] **B2 — Mux tree picker (v0.1).** Covered by the historical mux unit and GUI tests. The v0.2 session tree and preview are tracked in the [release checklist](#v02-release-checklist).
- [x] **B3 — Terminal output disappears.** Reproduced with `ls` followed by Enter. The GUI and server retain the latest draw list, so sending only changed rows lost earlier output. The standalone terminal now sends a complete visible grid when the view changes. Regression tests verify retained rows, idle frames, and GUI reattachment.
- [x] **B4 — Neovim loses unchanged cells.** Each redraw now includes the full grid. The live editor test checks all 480 cells after typing.
- [x] **B5 — Raster updates race viewport shrink.** Scene tests cover stale tiles and shared-memory damage through the next commit.
- [x] **B6 — Whiteboard strokes interfere.** Separate pens track each viewer. Tests cover interleaved drags, disconnects and focus loss in composed surfaces.

- [x] **B7 — Web browser scroll lag.** The [web plugin](plugins/web/README.md#scroll-updates) skips unchanged tiles, merges adjacent damage and services CEF more frequently during wheel input. [Live CEF checks](tests/smoke_web.lua) cover scrolling both ways with shared memory and tile uploads.
  - A local Xvfb run used a 960 × 640 viewport, a 384 px scrolling gradient with fixed margins and a Unix socket viewer. Across 16 bursts per build and mode (12 ticks per burst, 16 ms apart), median time to the first viewer commit fell from 66.5 to 29.9 ms with shared memory. Tile results varied more between runs (pooled medians 33.7 and 31.2 ms). Frame intervals stayed near 32–33 ms. These measurements exclude SDL presentation and SSH.
  - [x] **CEF child exits.** With CEF 158.0.7, replacing [`exit(subprocess)`](plugins/web/main.c) with a return from main reproduced two `stack smashing detected` warnings. Linux socket credentials on stderr and matching process command lines identified both writers as Chromium `unzip.mojom.Unzipper` utilities. Keep the existing exit path. [`make smoke-web`](tests/smoke_web.lua) now fails on the warning even when the pixel checks pass. The current build stayed quiet during 65-second holds in both upload modes. Under Hyprland the socket viewer received the expected colors when scrolling both ways before and after the hold. Physical wheel feel remains unmeasured.
- [x] **B8 — Web addresses without a scheme.** The web plugin opens `example.com` as `https://example.com` and preserves explicit HTTP and HTTPS URLs. A managed launch against a loopback listener confirmed a TLS ClientHello for a bare host and port.
- [x] **B9 — Session Overview in a tab.** Leader+s opens Overview in the current window. Esc restores the previous app. Standalone `n2t picker --overview` opens a separate viewer. `--tree` is an alias.
  - [x] Show existing sessions and tabs. Enter opens the focused card.
  - [x] Navigate rows with ↑/↓ or `k`/`j`. Ctrl+N moves down. Use ←/→ or `h`/`l` between cards.
  - [x] [Tab tests](tests/native/tabs.cpp) verified one top-level window on X11 and nested Qt Wayland. A separate X11 check using the [local OpenSSH fixture](tests/native/ssh_cli.cpp) opened Tree in the attached window, verified the preview and unchanged viewer count, then returned to the session with Enter.
- [x] **B10 — Stop confirmation.** Leader+x requests confirmation on the destination desktop. `n2t-commands` and `n2t-picker` require the viewer’s `FRAME_ACK` before accepting confirmation. `n2t-tabs` checks `modal.presented`. [Tab checks](tests/native/tabs.cpp) exercise cancellation, repaint and confirmed stop, including an X11 window-manager ping while the prompt is open. The original desktop warning still needs a direct recheck.

- [x] **B11 — Launch every app without arguments.** Verified all ten managed apps start without content arguments. Image, PDF, Web and Layout prompt in the app tab. Supplied arguments open directly. [Plugin smoke tests](tests/smoke_plugins.lua) cover bad inputs, retries and direct launches. [Browser checks](tests/smoke_web.lua) exercise both URL entry and direct startup.

- [x] **B12 — Folder-to-terminal shortcut.** [Leader+F](docs/guide.md#folder-terminals) opens a native fuzzy picker on the active host. The default roots match the tmux script. The manager reuses terminals by canonical launch directory and disambiguates aliases. [CLI tests](tools/cli/native/test_cli.cpp) cover configured roots and collisions. Xvfb checks cover cancellation, tab reuse and [remote working directories](tests/native/ssh_cli.cpp).

- [x] **B13 — Retire the system monitor.** Removed the plugin, CLI command, picker and launcher entries, and build targets. The native CLI tests now exercise remote sessions with Whiteboard. See [configuration migration](docs/guide.md#persistence-and-ssh).
- [x] **B14 — Redesign Files using `../eyff` as a reference.** [Files](docs/guide.md#files) searches basenames in expanded branches and previews directories, text and images beside the tree. [Unit tests](tests/test_files.c) cover Unicode matching, navigation, preview changes and tile limits. The OpenSSH fixture checks remote filtering and the displayed image.

## Configuration migration

- [x] **Lua-configurable mappings (M5.1).** Supported `leader` and `mappings` overrides/disabling (`false`/`""`) on the destination host in [n2t_config.lua](tools/cli/n2t_config.lua) and [n2t_commands.c](libn2t/n2t_commands.c), keeping unspecified defaults intact, generating `Leader+?` help from effective mappings, and reporting per-context conflicts. Verified remapped keys work, disabled shortcuts disappear from help, and read-only restrictions hold in [test_commands.c](tests/test_commands.c) and [plugins/commands/main.c](plugins/commands/main.c).

- [x] **Bold terminal text.** The renderer looks for a matching bold face alongside a configured `-Regular.ttf` or `-Regular.otf` file. [GUI tests](tests/test_gui.c) compare styled cells with the bold face and verify neighboring regular cells. Synthetic bold remains the fallback.
- [x] Verify managed [Foot profile](contrib/foot.lua) settings. At 29 px, Iosevka NFM measures 15 × 37 px per cell. The managed terminal receives the grid, zero scrollback and selection colors. The viewer receives the font and pointer settings. New windows clear inherited settings omitted from the current profile.
- [x] [`make smoke-tabs-wayland`](tests/native/tabs.cpp) checked white text on a green selection in the Foot profile’s 15 × 37 cells, then opened a tab with right Ctrl+Space followed by `c` on nested Qt Wayland. Separate checks covered the Gogh palette, block cursor and pointer hiding and restoration.
- [x] [`make smoke-hyprland`](tests/test_hyprland_headless.sh) verified 15 × 37 red and green cells and focused Ctrl+Space then `c` without keyboard leave on Hyprland 0.57.2 under headless labwc at scale 1. The test checks that Return cancels the stop prompt with both sessions intact and that `y` stops only the selected session. Separate checks at 1280 × 720 covered both Ctrl keys, all 16 Gogh swatches, white text on green selection, the block cursor and pointer hiding and restoration.
- [ ] Manual follow-up on the original Hyprland desktop. Confirm the Foot profile, both physical Ctrl keys followed by Space then c, and the stop prompt. OSC 52 writes follow the existing clipboard policy. URL highlighting and OSC 52 reads remain unmatched.
- [x] Import compatible tmux settings. The [sample](contrib/tmux.lua) maps the prefix and folder roots. The [guide](docs/guide.md#tmux-settings) covers the Foot profile, desktop and editor settings, and unsupported options.

## Long-term future — Portability (Windows, macOS, BSD, all architectures)

The long-term goal is interoperability across Windows, macOS, Linux and the BSDs. The code uses POSIX and Linux-specific APIs. S1 added `getpeereid()` for macOS and several BSDs in `server/n2t_server.c`. The 16 December 2026 audit inspected source only.

- [ ] **macOS and BSD build and startup.** Replace `/proc/self/exe` in [main.cpp](tools/cli/native/main.cpp), guard `<sys/prctl.h>` and `PR_SET_PDEATHSIG` in [support.cpp](tools/cli/native/support.cpp), and use libsodium `randombytes_buf` instead of `getrandom` in [n2t_client.c](libn2t/n2t_client.c). Add fallbacks for `accept4`, `pipe2`, `MSG_NOSIGNAL` and `SOCK_CLOEXEC`/`SOCK_NONBLOCK`, which macOS lacks. Check `setlocale("C.UTF-8")`. Replace `-lutil`, `-Wl,--wrap` and the hardcoded `.so` with per-platform link settings.
- [ ] **Peer credentials outside Linux.** Verify the implemented [S1](#security-fix-first) checks on native BSD and macOS hosts.
- [ ] **Socket location.** Move the six copies of the `XDG_RUNTIME_DIR` → `/tmp/n2t-UID.sock` fallback (server, SDK, GUI, bridge, [CLI manager](tools/cli/native/manager.cpp) and [Lua](protocol/n2t_proto.lua)) into one place. Prefer per-user `$TMPDIR` on macOS and respect the 104-byte `sun_path` limit on macOS and BSD.
- [ ] **Linux-only features.** Live terminal cwd (`/proc/PID/cwd`), pidfd exit tracking and `PR_SET_CHILD_SUBREAPER` compile out elsewhere. Add equivalents (`proc_pidinfo`, `kqueue` `EVFILT_PROC`, `procctl`) or document the gaps.
- [ ] **Windows platform layer.** Put spawn, IPC, PTY, shared memory and the event loop behind `libn2t`. Windows needs replacements for Unix sockets with `SCM_RIGHTS` fd passing, `fork`/`exec`/`waitpid`/signals, `posix_openpt` (ConPTY), `poll` over mixed handles, `flock`, `shm_open` and POSIX paths. Consider a client-only Windows build (GUI + SSH) first.
- [ ] **Cross-platform protocol semantics.** The wire encoding is already platform-neutral. Decide whether paths, working directories and commands are opaque host-owned strings or normalized, and handle Windows drive letters, separators and UTF-16. The SSH remote path runs `n2t-bridge` through the remote login shell, which is cmd or PowerShell on Windows OpenSSH. Review TCP transport authentication for non-SSH peers.
- [ ] **Packaging and distribution.** Linux Ghostty relocation via `$ORIGIN` passed M7.3. Verify other libraries and platforms, including macOS `@rpath`. Vendor or statically link dependencies that distros rarely ship (Zig 0.17.x, SDL3, CEF). Add macOS app bundles, codesigning and notarization, and a Windows build without GNU Make or pkg-config.
- [ ] **Architectures and CI.** Add FreeBSD, macOS and native arm64 CI jobs. Test an x86_64 client against an arm64 server over SSH. Check `stdatomic` memory orders and plain-`char` signedness on aarch64.
