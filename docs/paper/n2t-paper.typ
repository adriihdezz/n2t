#import "@preview/wired-ieee:1.0.1": ieee

// IEEE's report entry omits editors of authored RFCs.
#show bibliography: it => {
  show "T. Ylonen": "T. Ylonen, C. Lonvick, Ed."
  show "Y. Collet and M. Kucherawy": "Y. Collet, M. Kucherawy, Ed."
  show "CSL-93–2": "CSL-93-2"
  it
}

#let fixed(value, places) = {
  let parts = str(calc.round(value, digits: places)).split(".")
  let fraction = parts.at(1, default: "")
  parts.first() + "." + fraction + "0" * (places - fraction.len())
}
#let pathbench = json("bench-results/pathbench.json")
#let path-case(build, profile) = pathbench.results.at(build).profiles.at(profile)
#let path-bytes(case, direction) = case.raster.total_bytes.at(direction) / case.raster.samples
#let baseline-shaped = path-case("baseline", "shaped")
#let damage-shaped = path-case("new", "shaped")
#let shaped-p50 = [#fixed(baseline-shaped.raster.p50_ms, 2) to #fixed(damage-shaped.raster.p50_ms, 2) ms]
#let shaped-p95 = [#fixed(baseline-shaped.raster.p95_ms, 2) to #fixed(damage-shaped.raster.p95_ms, 2) ms]
#let baseline-egress = path-bytes(baseline-shaped, "server_to_viewer")
#let damage-egress = path-bytes(damage-shaped, "server_to_viewer")

#show: ieee.with(
  title: [Persistent, Shared Graphical Sessions in n2t],
  authors: ((name: "n2t project"),),
  abstract: [n2t separates application processes from their viewers. A C server retains per-surface drawing commands, pixels, and composition state so multiple viewers can attach to a running session. Version 0.2 adds a supervisor for named application sessions and a native SDL window whose tabs switch among them. Application lifetimes are independent of tab selection. In a recorded pre-v0.2 headless comparison with #pathbench.profiles.shaped.per_leg_rtt_ms ms RTT and #pathbench.profiles.shaped.per_direction_mbps Mbit/s per direction on both legs, raster damage replay cut mean server-to-viewer stream bytes per interaction from #baseline-egress to #damage-egress. Viewer input-to-commit latency fell from #shaped-p50 at p50 and from #shaped-p95 at p95. All reconstructed frames matched. Both builds sent raw viewer tiles. A separate payload experiment favors Zstd over gzip for large updates while LZ4 uses less CPU. A separate local experiment examines WebSocket upgrade and input delivery with queued output in the C SDK. Earlier P7.2 measurements cover structured terminal and editor updates and compressed raster uploads.],
  index-terms: ("remote display", "composition", "thin clients", "session sharing"),
  bibliography: bibliography("refs.bib", style: "ieee"),
  lang: "en",
)

#let node(body, fill: rgb("#edf2f6")) = block(
  width: 100%, height: 25pt, radius: 3pt, fill: fill,
  stroke: 0.6pt + rgb("#526478"), align(center + horizon, body),
)
#let diagram(body, caption) = figure(
  block(width: 100%, text(size: 8.5pt, font: "TeX Gyre Heros", body)),
  kind: image, caption: caption,
)
// Source links resolve relative to the PDF's usual location in docs/paper.
#let repo(path, body) = link("../../" + path, body)

#let result-table(columns, alignment, header, cells) = table(
  columns: columns, align: alignment, stroke: none, inset: (x: 2.5pt, y: 3pt),
  fill: (_, y) => if y == 0 { luma(222) } else if calc.odd(y) { luma(245) },
  table.header(..header), ..cells,
)

= Introduction

A terminal running a shell and a PDF preview can occupy tabs in the same n2t window. A terminal can describe a scroll in cells, while a PDF renderer can supply pixels. Each managed application runs in its own named server session. The server manages surface ownership, composition, and viewer attachments. Plugins retain application state, such as a PTY or an embedded editor process. A viewer can leave and return while the server and producers continue to run. The server stores its scene in memory and removes a producer's surfaces when its connection is lost.

*Migration status (17 December 2026).* S1, M0–M6, M7.2 and M7.3 are complete within their #repo("ROADMAP.md", [recorded scopes]). All stock suites passed the #repo("docs/migration/m7-validation.md", [post-review retest]), including `smoke-ssh-loss`. M7.1 remains open for physical Hyprland testing, hardware key-to-display latency and live tailnet/WAN validation.

@overview shows the process boundaries. A viewer subscribes to surfaces and draws the scene locally. A second viewer attaches to the same scene through its own connection and flow-control window. Sharing creates additional delivery work and can hold raster snapshots in memory while viewers finish receiving them.

#diagram(
  grid(
    columns: (1fr, 1fr), gutter: 5pt, align: center,
    node([Terminal / editor plug-in]), node([PDF / browser plug-in]),
    [↓ Cells and commands · ↑ Input], [↓ Tiles or SHM · ↑ Input],
    grid.cell(colspan: 2, node([#strong[n2t-server] · Sessions, surfaces, composition], fill: rgb("#dce8f1"))),
    [↓ Frames · ↑ ACKs and input], [↓ Frames · ↑ ACKs and input],
    node([Native SDL3 viewer]), node([Browser SDL3 / WASM viewer]),
  ),
  [The server fans out committed surface state and routes permitted input back to producers. Shared-memory descriptors are confined to the Unix-socket path.],
) <overview>

= Related Work

X separates applications from the display service. LBX adds compression and protocol optimizations for low-bandwidth X links @x @lbx. n2t uses asynchronous events and explicit frame commits so a producer can batch a visual update. It requires application integration. Pike's 8½ and Rio expose window services through per-process namespaces @eight @plan @rio. n2t uses a tree of embedded surfaces with typed messages that a browser can exchange through WebSocket.

Richardson, Stafford-Fraser, Wood, and Hopper describe RFB updates as coalesced rectangles between valid framebuffer states, with the encoding chosen per rectangle and delivery driven by viewer requests @vnc @rfb. Baratto, Kim, and Nieh's THINC intercepts display-driver operations and pushes low-level commands, using nonblocking delivery and shortest-remaining-size-first scheduling. Its WAN web benchmark reported up to a 4.8-fold speedup against the systems tested @thinc. n2t uses explicit plugin commands to preserve structures such as terminal cells, and takes raster damage from cooperative producers. It pushes committed state to viewers using per-attachment credit.

Lai and Nieh's Internet2 study found latency often dominated bandwidth. The tested VNC video path waited 66 ms for another request, precluding 24 fps under those conditions @lai-wan. Yang, Nieh, Selsky, and Tiwari found eager push helped their video workloads and that forced compression slowed one tested system on high-bandwidth links @yang-display. These findings motivate examining delivery cadence, bytes, and CPU separately on each n2t leg. Wayland and Waypipe provide precedents for typed objects, buffer exchange, and proxying existing clients @wayland @waypipe. Mosh demonstrates terminal-specific local echo and state synchronization @mosh.

= Architecture Decision Record

The record follows the #repo("ROADMAP.md", [roadmap]) through v0.2, including stabilization, raster damage replay, C SDK changes, and management of application sessions. The source tree has since added a native picker, Session Overview, in-window stop confirmation, browser address defaults, changes to browser scrolling and a Foot profile. Keep the repository layout when following project links from `build/docs/n2t-paper.pdf`. The #repo("docs/rfc/n2t-protocol.typ", [protocol draft]) specifies wire behavior. @historical reports the earlier performance evidence. @path-evaluation measures raster replay with both legs shaped, @sdk-evaluation examines local C SDK work, and @codec-evaluation compares lossless encodings for the remaining pixel bytes. These measurements predate the v0.2 supervisor, picker, and native tabs.

== Where rendering happens

The core and flat SDK use C (GNU11 in the native build), giving native access to SDL3, Ghostty VT, and CEF and direct control of buffer ownership. A runtime-specific plugin ABI would tie applications to that runtime. An out-of-process wire interface allows independent plugin languages and hosts at the cost of encoding, transport, and lifecycle management. The project vendors `flag.h` for CLI parsing, `conf.h` for Lua configuration, `cum.h` for array utilities, and `fstr.h` for fuzzy search. The #repo("tests/test_thirdparty.c", [vendor smoke test]) checks their build integration. The release validates Linux, where the application plugins rely on native libraries and Unix process interfaces.

Text producers send positioned runs, grid cells, primitives, and clips. The #repo("gui/n2t_gui_render.c", [SDL3 renderer]) uses SDL_ttf and caches glyph textures. Geometry comes from the producer while fonts and rasterization can vary by viewer. An all-pixel path would centralize rendering and transmit the resulting pixels. An all-command path would require mapping PDF or browser painting into the command vocabulary. Hybrid surfaces let those plugins render their own pixels and use commands for structured content. WebRender provides a precedent for separating display lists from painting @wr. Allocation and copying remain in draw, raster, and codec paths.

== What a commit retains

On `FRAME_COMMIT`, the server replaces the changed layers for one surface. It concatenates draw lists submitted in that commit and stores the resulting commands. It stages pixel writes privately, preserving untouched pixels from the previous raster. A full-width first write can seed only the rows outside the band. This saves a full image copy on replacement while keeping failed decodes invisible. Each surface has its own sequence. A composition containing several surfaces can therefore expose updates from different commits.

A new attachment receives composition information and retained surface state, including the full raster in RGBA8 tiles for a raster surface. The server retains only the latest committed draw payload, and the SDL renderer replaces its list on commit. The terminal and Neovim plugins therefore send complete grids. A one-line edit incurs the cost of a full grid, and a newly attached viewer can reconstruct the text without replaying prior edits.

#diagram(
  grid(
    columns: (1fr, 1fr), gutter: 5pt, align: center,
    node([Draw list(s)]), node([Raster tile / SHM damage]),
    [↓ Append commands], [↓ Patch pending pixels],
    grid.cell(colspan: 2, node([#strong[Frame commit] · Publish changed layers for one surface], fill: rgb("#dce8f1"))),
    [↓ Retained commands], [↓ RGBA8 damage or snapshot],
    grid.cell(colspan: 2, node([Viewer queues · Per-surface ACK and frame credit])),
  ),
  [The server retains the full raster and can send only damaged regions when the viewer has acknowledged the base commit.],
) <commit-path>

Keeping the latest state in the #repo("server/n2t_scene.c", [scene]) allows reattach without a producer redraw, an unbounded update history, or a request for every frame. Reconstructible sparse text would require a retained grid or a checkpoint and delta history. The #repo("server/n2t_session.c", [session store]) is in memory. Application continuity requires the producer and server to remain connected. The #repo("tests/test_scene_session.c", [scene tests]) exercise detach and reattach, sequence checks, and commit atomicity.

== Fan-out and two-leg performance

The #repo("server/n2t_server.c", [server]) multiplexes nonblocking peers in a single `poll` loop and attempts output after dispatch, including output generated for another peer. Each commit scans clients for attachments and encodes delivery against each peer's payload limit. Per-surface ACKs advertise frame credit, capped by a 64-entry sent window. Ordinary owners receive no `FRAME_ACK`. For authorized private desktop UI streams, the server forwards validated viewer ACKs to the producer, replacing the output-local stream ID with the producer’s surface ID. An ACK does not certify physical display. A 1 MiB output high-water mark pauses replay between tiles and a separate 128 MiB cap per output buffer limits queued output. Behind a stalled view the server can skip intermediate commits and deliver the latest snapshot. Paused viewers of the same replaced raster share a reference to the immutable image. This preserves tile and commit coherence while retaining old pixels until the corresponding replays finish. Independent queues let viewers progress at different rates. Fan-out still consumes per-viewer serialization and shares server CPU. #repo("tests/test_server.c", [Server integration tests]) cover replay, credit, and ACK validation.

An interactive update follows viewer → server → producer for input and producer → server → viewer for display. Each leg contributes propagation, serialization, and queueing. Damage and compression can reduce producer ingress. The saved server baseline replayed full raw rasters, so even a small edit incurred a surface-sized transfer from the server to each viewer. The scene records the preceding commit as the raster base and tracks both the bounds of all tile and SHM writes and a cover of up to eight rectangles. The server considers damage only when the viewer has ACKed the exact base and has no outstanding commits. Deferred delivery uses the overall damage bounds when this condition holds. Joins, stale or missing ACKs, skipped updates, and invalidated bases such as after a resize use a full snapshot. For eligible immediate updates the server compares the sparse cover with one bounding box using raw bytes including headers at the viewer’s tile limit. It merges nearby rectangles when this adds no bytes and uses multiple regions only for a strict saving. The scene still retains a full raster.

RFB similarly sends changed rectangles against a valid framebuffer, with refresh requests controlling delivery @rfb. n2t uses its existing per-attachment ACK and credit to establish a safe base for server push. THINC and the earlier remote display studies motivate prompt delivery and limiting bulk traffic in the shared stream @thinc @yang-display. n2t preserves stream order, so queued tiles can still precede interactive messages. @path-evaluation measures both legs with a single viewer. The server tests exercise snapshot recovery after credit exhaustion and verify that a paused replay retains the correct pixels when a later commit replaces the raster.

== Wire protocol and handshake

Protocol 1.2 extends the catalog and session operations introduced in 1.1 with per-viewer desktop composition and routed input. It retains the packed 12-byte little-endian header with a 32-bit payload length, 16-bit opcode and flags fields, and a 32-bit target ID. Version and capability negotiation begins with `HELLO` and `HELLO_ACK`. Peers match the major version, select the lower minor version, and intersect capability masks. They exchange payload limits through `CAPABILITIES` and use the smaller limit, with a protocol ceiling of 16 MiB. Session and surface messages address server-assigned IDs. Explicit lengths let readers validate the payload and walk commands without relying on aligned C struct casts.

The #repo("protocol/n2t.json", [schema]) and #repo("tools/n2t-gen", [generator]) drive the checked-in C, Lua and Zig codecs. Direct binary fields allow borrowed receive slices with buffer-scoped lifetimes. A general-purpose serializer would provide an existing tooling ecosystem. The explicit frame instead keeps codecs independent of a serialization runtime and makes the project responsible for compatibility, dispatch rules, and validation. The #repo("libn2t/n2t_frame.c", [framer]) handles partial I/O, and the draw iterator validates nested clips. #repo("tests/test_protocol.c", [Codec]) and #repo("tests/test_framing.c", [framing]) tests cover wire formats, lengths, and invalid commands.

*Specification maintenance.* `protocol/n2t.json` defines wire layouts, opcodes and capability values. The #repo("docs/rfc/n2t-protocol.typ", [RFC]) specifies behavior and interoperability, #repo("server/n2t_server.c", [the server]) implements those requirements, and this paper records design decisions, results and proposals. Wire changes require schema updates, regenerated bindings, RFC revisions and corresponding checks in #repo("protocol/tests/check.sh", [`protocol/tests/check.sh`]).

After transport setup, the server queues `HELLO_ACK` and its own `CAPABILITIES` in response to `HELLO`. The client returns the agreed mask and its limit. The server gates application requests on that exchange and times out incomplete setup. The C SDK validates the echoed role and the granted mask in `HELLO_ACK`, sends and flushes its capability echo, then validates the server's `CAPABILITIES` before returning from the synchronous handshake. This lets the echo travel while the SDK waits for the server's capabilities and preserves stream order for the first application request. Waiting for the granted mask matters because the server can offer a subset of the requested capabilities. The exchange requires no extra server reply to the echo. Pathbench adds a PING/PONG to confirm readiness at the server. Transport authentication, where configured, precedes n2t negotiation. #repo("libn2t/n2t_client.c", [Client SDK]), #repo("tests/test_client_sdk.c", [SDK tests]), and #repo("tests/test_server.c", [server tests]) trace both sides.

== Transports, compression, and admission

Unix sockets support shared-memory descriptor passing with `SCM_RIGHTS` @unix. The producer submits a dirty rectangle and holds its storage until `SHM_RELEASE`. This avoids putting pixel bytes into the producer's socket stream. The server reads the dirty rows and copies them into its retained raster. On byte-stream transports, a producer can send raw tiles or negotiate LZ4 blocks or Zstd frames for the pixel payload @lz4 @zstd.

Raw tiles avoid codec work. LZ4 and Zstd offer lossless alternatives per tile. The SDK falls back to raw if the requested codec was unnegotiated or encoding fails to shrink the bytes. The server decodes into a bounded buffer and checks the decoded size against the tile layout. Each connection negotiates independently. The server selects a fresh encoding for each viewer tile after damage selection and row packing. Producer compression and SHM therefore have no bearing on the viewer’s ability to decode a replay. The historical dirty/full comparison holds the codec fixed. #repo("libn2t/n2t_compress.c", [Codec helpers]), #repo("tests/test_framing.c", [codec tests]), and #repo("tests/test_transport.c", [transport tests]) cover the data paths and descriptor passing.

#repo("ROADMAP.md", [S1]) admits Unix peers only when their UID matches the server’s effective UID. Linux and OpenBSD use `SO_PEERCRED`. macOS, FreeBSD, NetBSD and DragonFly use `getpeereid()`. Lookup failure denies admission. Unsupported platforms fail compilation. Verification covered Linux at runtime and the other platform branches through mocked compile checks.

For SSH, the SDK launches a non-PTY command channel to `n2t-bridge`, which relays bytes to the server's Unix socket @ssh. The optional Go `tsnet` sidecar independently forwards a tailnet TCP port to that socket @tsnet. These bridges are byte relays. The GUI offers `REMOTE_REPLAY` on nonlocal viewer transports so the server can use negotiated compression across either relay. The server’s Unix peer check sees the local bridge account, so tailnet access rules and SSH login policy govern admission at the remote boundary. The sidecar has offline relay checks. A live tailnet deployment is outside the evaluation.

Draw replay requires a separate opt-in because older readers reject compression flags on draw lists. A viewer or spectator must negotiate `DRAW_LIST`, `ZSTD` and `DRAW_ZSTD` on a nonlocal path or request remote replay through a local bridge. The server keeps the original commands for snapshots and tries level 1 on each eligible unsplit payload of at least 4,096 bytes. The output buffer holds at most seven eighths of the input, including a four-byte size prefix. The native SDK checks the negotiated limit, single frame, decoded size and inner length before delivering ordinary commands. This preserves application and producer interfaces.

The server also supports plain TCP and an optional encrypted TCP mode. The latter uses a project-specific libsodium handshake with static and ephemeral keys, a server key pin and a configured pre-shared key, followed by ChaCha20-Poly1305 records. The native GUI connects without supplying the SDK's crypto options. The WASM adapter carries n2t frames in binary WebSocket messages @ws. Its documented HTTPS setup terminates TLS at a proxy. The in-server handshake accepts a client's requested protocol role. Read-only and ownership checks control operations once connected, while the implementation relies on a trusted deployment boundary for admission. Per-session user authorization remains a deployment limitation.

The C SDK uses `recv` with `MSG_PEEK` to inspect bounded chunks of the WebSocket HTTP upgrade response and polls if the socket would block. It scans for the HTTP header terminator across chunk boundaries, consumes only the HTTP response, and verifies the server accept value @ws. Any WebSocket bytes received alongside the response stay in the socket, so `poll` on the descriptor returned by `n2t_client_fd` still reports `POLLIN` after the upgrade. The C SDK reassembles fragments and requires exactly one n2t frame per binary message. The #repo("tests/test_client_sdk.c", [SDK regression test]) splits the terminator across writes, appends the first WebSocket fragment to the final write, and checks external readability before the peer sends the continuation. The fixed-size encrypted TCP handshake authenticates the reply before encrypted frames are sent. TCP connect and accept use `TCP_NODELAY`, the socket option for disabling Nagle's algorithm @tcp. Resolver and address selection can still delay setup.

SSH channel flow control can delay small messages sharing a channel with bulk traffic @ssh. On Linux, when a process descriptor is available, the SDK polls it for child exit during SSH cleanup and reaps through `waitpid` @pidfd. After sending SIGKILL it avoids an additional sleep. This affects close and failed setup cleanup. The transport tests include mocked SSH close and signal escalation.

The common #repo("libn2t/n2t_transport.c", [transport interface]) keeps framing independent of sockets and pipes. SSH reuses existing login policy at the cost of a subprocess and relay. The #repo("contrib/n2t-tsnet/main.go", [sidecar]) isolates the Go dependency. Browser access uses the #repo("gui/wasm/README.md", [WebSocket adapter and loader]) with the same n2t messages. Independent QUIC streams would require explicit ordering for commits spanning streams @quic. #repo("tests/test_crypto_ws.c", [Crypto and WebSocket tests]) and #repo("contrib/n2t-tsnet/main_test.go", [relay tests]) exercise the implemented adapters.

== Composition, GUI, and input

The native GUI displays a selected root and its embedded children in one SDL window. SDL3's main callbacks let the desktop and WASM viewers share the event-loop structure @sdl. The viewer composes parent-relative offsets, clipping rectangles, and stacking order. The server rejects cycles and hit-tests the visible tree front to back, translating pointer events into the targeted surface's coordinates. The server tracks focus per participant and pointer presence per surface attachment. It forwards permitted input to the surface owner. Concurrent edits are resolved by the application. The whiteboard negotiates `POINTER_SOURCE` to identify the viewer behind each routed event. It tracks each pen separately and cancels that pen when the viewer leaves.

A session attachment can replay its surface trees. Viewers can also attach to or detach from individual surfaces. Spectators and read-only viewers cannot inject controlling input, resize, or write the shared clipboard. The server supports an active-viewer viewport, componentwise minima across eligible viewers, and a fixed canvas. These policies trade reflow against unused space or clipping. For a fixed canvas the GUI fits the entire surface tree into the available area while preserving its aspect ratio. It centers the result and maps pointer positions back into canvas coordinates. The tab strip stays in window coordinates. A smaller window can reduce text legibility without changing the producer’s grid.

Separate viewer windows can delegate workspace placement to the OS. An embedded tree shares layout across viewers and requires server-side hit-testing and event routing. SDL shares rendering and callback structure across native and browser builds. The GUI uses a local pixel-density transform, a configurable Gogh-derived palette, and dirty texture uploads from staged pixels. Physical HID transitions and repeats are separate from committed UTF-8 text, so shortcuts and text entry can coexist. The GUI gates clipboard synchronization on focus and acknowledges applied commits before presentation. Routing input to the owner supports arbitrary plugins and shared interaction. Mosh-style local echo requires terminal-specific prediction and correction @mosh. See the #repo("gui/n2t_gui_input.c", [event mapper]), #repo("gui/main.c", [GUI]), #repo("tests/test_gui.c", [GUI tests]), and #repo("tests/test_pubsub_sharing.c", [sharing tests]).

== Input and connection decisions

*Keyboard identity.* The SDL viewer sends bare scancodes. The terminal also accepts page 7 in the upper half of the 32-bit usage. Enter (`0x28` or `0x70028`) reaches the same #repo("plugins/term/vt_backend.c", [key lookup]). Masking every page would turn unrelated controls into shortcuts. Text commits cannot recover missing control keys. The #repo("tests/test_vt_backend.c", [encoder tests]) check Enter, application cursor mode and page 9 rejection. The #repo("tests/test_term.c", [PTY test]) exercises page-qualified Ctrl+C through press, repeat and release. The #link("review-bs1.typ")[keyboard review] compared synthetic encodings, leaving desktop shortcut delivery (B1) open.

*Address fallback.* After synchronous resolution the native SDK gives TCP dialing ten seconds, separate from protocol setup. Refusals advance immediately. After 250 ms of silence a second socket can try the other family or another address of the same family. With both slots active, the oldest eligible attempt can yield after two seconds if its family has a successor and the scheduled replacement leaves at least 250 ms. This protects a family's last chance but can discard a slow success. Only the winner continues. The lower-level asynchronous connect keeps its descriptor on deferred failure. #repo("tests/test_client_sdk.c", [Wrapped socket tests]) simulate refusals, stalls and deadlines. The #link("review-bs3.typ")[transport review] uses controlled readiness, so these checks establish selection order without predicting Internet setup times.

*Duplex progress.* Draining output first delays keys. Always returning input first can starve replies. C SDK `step` offers up to 16 KiB of frame bytes per write with active input and 128 KiB after a would-block read, then probes again on progress. It can group eight short reads before a bulk write and gives complete frames a write opportunity even under continuous input. Explicit flush and the final half-close write follow separate rules. SDK tests inject input just after an empty probe, fragment pipe reads, block writes and check descriptor ordering. These limits bound individual attempts. The caller still drives I/O.

== Managed application lifecycle

The #repo("tools/cli/native/command.cpp", [native CLI]) contacts a #repo("tools/cli/native/manager.cpp", [supervisor]) over a private Unix socket. On managed destinations the supervisor uses negotiated operations for session lifecycle and viewer leases. The #repo("tools/cli/native/destination.cpp", [destination]) supplies a scoped connection to the selected application. When reusing a standalone listener the legacy supervisor tracks processes and viewer tokens itself. The server owns surfaces, replay and input routing in both cases.

An explicit name pins a session by default. Among bundled apps, unnamed local sessions default to temporary except for Neovim and the whiteboard. Independent apps can declare their own persistence default. Remote sessions default to persistent. Launch flags override these defaults. A name generated by the folder picker leaves a new terminal subject to the configured `term` defaults (temporary locally, persistent over SSH). Reusing a terminal preserves its pin state. A temporary app exits immediately on the last normal viewer close. Unexpected loss of the last viewer starts a reconnect countdown (`--timeout`, default 30 seconds). `n2t list` shows the remaining seconds and `n2t list --json` reports them as `expires_in`. Reattachment cancels that deadline. Deliberate detach pins the affected sessions as their leases are released. A pinned app can survive all viewer exits while its supervisor, server, and producer continue to run. Persistence preserves a live process, so recovering its application state across host or server restarts would require an application-specific checkpoint.

With `--host`, the CLI sends management requests as JSON over SSH to the remote CLI, which uses its local supervisor and launches the plugin on that host. The managed viewer opens a separate SSH channel through `n2t _view KEY`, which selects the scoped endpoint for the bridge. Direct viewers use bare `n2t-bridge`. Both commands use `BatchMode=yes`. OpenSSH can multiplex them over one authenticated connection. If the master exits, automatic sharing can fall back to fresh noninteractive authentication.

In the #repo("tests/native/ssh_cli.cpp", [local OpenSSH test]), an initial list established a persistent master. After removal of the fixture's only private client key, management operations succeeded and both writer and spectator received frames. Closing the master then caused authentication to fail independently for listing and viewing. This checks reuse with a pipe-connected daemon and a headless viewer. Password entry and idle expiry were outside the test.

For interactive login, the #repo("tools/cli/native/connect.cpp", [`n2t connect` command]) reads only a validated `user@host` line from a #repo("plugins/connect/main.c", [local SDL dialog]). The dialog keeps invalid characters visible for correction and checks both fields before submission. The ASCII restrictions on the destination do not apply to masked passphrases. OpenSSH invokes the same executable through `SSH_ASKPASS`. The user can inspect a host fingerprint before explicitly confirming it. Passwords and passphrases travel directly to OpenSSH through its pipe. Neither the supervisor nor the display protocol handles those answers.

The command opens a private OpenSSH control socket and starts the remote picker. Management and display subprocesses use the socket only for an exact destination match and retain batch mode. This allows separate SSH channels to share authentication and the underlying transport. Loss of that transport affects both channels. A fresh batch connection requires noninteractive credentials. The command closes the master and removes its temporary directory on exit.

== Universal tabs and picker

The v0.2 native window takes over the tab workflow from the terminal-specific multiplexer. Each tab represents one named app session and the CLI coordinator holds a lease for each managed tab. Only the active session has a display connection from that window. Background apps continue to run and can still be viewed through other attachments. On a switch the GUI clears the previous session's surface and input state, opens a fresh display connection, and attaches to the selected session in the same SDL window. The server then replays retained state. This limits the window's display subscriptions to one app at the cost of connection setup and replay on each switch. Tabs show one session at a time, with embedded surfaces handled by composition within that session.

The #repo("tools/cli/native/tabs.cpp", [CLI coordinator]) owns tab membership and lifetime policy. The native GUI handles rendering, input, and #repo("gui/n2t_gui_leader.c", [leader shortcuts]) and exchanges tab actions and switch requests with the coordinator over an inherited Unix packet socket. A private window socket lets a child CLI hand a newly opened session to the same coordinator. Opening a session already present selects its tab. A different host or a read-only attachment uses a separate window. With the default Ctrl+Space leader, users can open a terminal tab, cycle or select tabs, open the picker, change the active session's persistence, or detach the group. When space permits, the window draws a tab strip. The active tab has a highlighted background. Removing brackets keeps the label width constant as the selection moves. Closing the window releases its leases. A confirmed stop ends the current app, and the window can switch to a remaining tab. On detach the coordinator can record tab order in private runtime state. Attaching again can restore the group from matching sessions that are still running and pinned. Tab control is local to the native client. The server and browser viewer continue to use session and surface messages.

Waiting for a system confirmation dialog used to block the SDL callback that handled the stop shortcut. The viewer now draws the confirmation over the active tab and returns to the event loop. It can process window events and incoming frames while the user decides. Cancel is the default. The #repo("tools/cli/native/tabs.cpp", [coordinator]) compares the requested session’s wire name with the active one before acting, rejecting delayed requests for a different wire name.

== Native picker after v0.2

The #repo("ROADMAP.md#v02-release-checklist", [frozen v0.2 archive]) shipped a Tk picker with an optional Pycairo thumbnail renderer. The current picker reuses the viewer's SDL3 stack. A preview must interpret the same drawing commands, raster tiles and embedded surfaces as a full viewer. Sharing that implementation removes a second place to maintain composition semantics and drops the Tk and Pycairo dependencies. The CLI starts the same viewer for a picker and an app. Selecting a result keeps the SDL window and renderer alive.

For a picker tab, the #repo("tools/cli/native/picker.cpp", [coordinator]) calls the #repo("tools/cli/native/command.cpp", [CLI dispatcher]) in process for `list`, launch, attach, toggle and stop. No local action recursively starts another CLI process. Remote management still uses SSH. The coordinator validates IDs, groups sessions in Overview, supplies application forms in All and Running, then sends NUL-delimited fields over the tab socket and validates the returned action and key. F5 refreshes the snapshot in place.

The #repo("tools/cli/native/manager.cpp", [local RPC client and supervisor]) share a C++17 executable. The client sends one JSON request per connection. For a managed local viewer, the supervisor also watches the connection for an unexpected exit. A tab transfer passes the open descriptor to the receiving coordinator. A hidden tab keeps its lease even when the launching process returns.

Commands and picker actions share launch validation, SSH policy and tab management. The CLI invokes Lua for a trusted configuration file when present.

The #repo("plugins/picker/window.c", [C window]) handles SDL events and passes labels with their aliases to the #repo("plugins/picker/picker_core.c", [shared picker core]). The core uses #repo("thirdparty/fstr.h", [fstr]) to filter and rank fuzzy matches and maps hits back to row indices. The window builds an n2t draw list locally for the #repo("gui/n2t_gui_render.c", [viewer renderer]). Neither keystrokes nor picker drawing require a server round trip.

The separate `n2t-picker` tool retains its earlier optimization. After SDL initializes video, All and Running set the overridable hints `SDL_RENDER_DRIVER=software` and `SDL_FRAMEBUFFER_ACCELERATION=0` only if SDL selected X11. A software renderer can still use an accelerated window surface. On Wayland, disabling acceleration can leave the window without framebuffer support. The managed viewer keeps SDL defaults across picker and app tabs.

In five randomized rounds after warmup under Xvfb (X11, software GL), the standalone All picker with fixed application rows mapped in a median 251 ms at SDL defaults and 40 ms with both hints. Median RSS 450 ms after mapping fell from 106 to 14 MiB. Either hint alone left RSS near 106 MiB. These noisy spawn-to-`MapNotify` samples exclude discovery and Python. They measure neither first paint nor final CLI latency and may differ on hardware GPUs.

== Session Overview preview lifetime

All and Running show compact lists. Session Overview groups cards by current window, saved tab groups and remaining sessions. Arrow keys or `hjkl` move between rows and cards. Enter selects an existing tab or adds one. The leader followed by `s` opens Overview in the current SDL window. The coordinator retains app leases and sends the grouped list over the tab socket. The old Tree option, `--tree`, aliases `n2t picker --overview`.

The embedded picker can show up to nine simultaneous #repo("plugins/picker/preview.c", [live previews]). A new preview starts immediately. The worker throttles rapid SSH replacements to one start per 100 ms per slot. It negotiates spectator access. The SDL thread processes up to 32 messages per preview step and acknowledges commits. Previews send neither input nor resize events.

Each slot cancels obsolete work when its session changes. The worker handles the blocking handshake and client destruction, including waiting for the #repo("libn2t/n2t_transport.c", [SSH transport]) to reap its child. Slow cleanup can delay reuse of that slot.

The picker uses the #repo("gui/n2t_gui_render.c", [viewer’s fonts]) and the producer’s cell geometry. It draws in scene coordinates, scaling each thumbnail texture to fit within 1280 × 800 pixels. Search edits can reuse the cached texture. The #repo("tests/native/picker.cpp", [pixel test]) compares a half-size preview with a scaled viewer capture.

== A shared text grid

The terminal originally used 10 × 20 pixel cells while Neovim and the immediate-mode toolkit defaulted to 8 × 16. Some controls estimated the font size from row height. The viewer also selected a face by application, so changing tabs could change the strip itself. A font’s pixel size and its line height are distinct. At 29 px, the configured Iosevka NFM face needs a 37 px row.

The #repo("plugins/imgui/n2t_grid.h", [shared grid]) converts rows and columns to surface coordinates and emits ordinary fills and text runs. A zero run size selects the viewer’s font size. The native renderer fits these glyphs to the same cells as terminal text. Terminal and Neovim retain their cell commands for per-cell styling. The viewer can reuse cached glyphs across controls. The grid leaves document pixels, browser painting and freehand strokes in their own coordinates.

The #repo("tools/cli/native/command.cpp", [CLI]) reads the terminal profile for each new window, including All and Running. This adds configuration work before the first list appears when a Lua profile exists. The manager passes geometry at launch, including over SSH. A remote producer needs the cell dimensions to place controls and interpret input. The viewer loads font files locally. Reattaching with different settings can leave an existing producer on its old grid. The historical picker timings above predate this change.

In an Xvfb check with SDL software rendering, a repeated lowercase m in terminal output, a Neovim buffer and the tab labels used the same cached glyph texture across a switch. The default face on this host was Adwaita Mono at 16 px with 10 × 20 cells. With the local profile, the same check gave Iosevka NFM at 29 px with 15 × 37 cells. The picker windows used the corresponding face and spacing. Both Overview entry points reused the preview texture during search. These checks cover rendering and cache reuse. They give no estimate of hardware presentation latency.

== Plugin boundaries

*Discovery and launch.* The CLI and headless server share one entry point. The destination discovers installed applications and checks the selected executable before launch. The display host resolves the viewer independently.

*Desktop implementations.* The server composes committed content across sessions for each negotiated desktop and routes input to authorized components. Replaceable commands, picker and tabs plugins use these interfaces. `n2t-commands` and `n2t-picker` gate stop confirmation on the forwarded private UI `FRAME_ACK` for the prompt. Two viewers can share an application while keeping their navigation independent. The bundled SDL workflow still uses a private coordinator, embedded picker, tab strip and local leader shortcuts.

The #repo("docs/migration/m7-validation.md", [17 December retest]) measured a 3.62× speedup for Running and 2.14× for Overview relative to initial M7 after consolidating SSH requests (@m7-results). Each SSH value is a single sample. Instrumentation isolated 92% of the after-idle timing gap between fast and slow Xvfb keys to presentation scheduling. Physical latency remains unverified.

#figure(
  result-table(
    (1fr, auto, auto, auto), (left, right, right, right),
    ([*Measurement (ms)*], [*M0*], [*Initial M7*], [*17 Dec retest*]),
    (
      [Local decoded echo p50, Zstd off], [0.477], [1.806], [0.472],
      [Running to selection], [726.33], [2,874.43], [794.58],
      [Overview to first preview], [1,465.21], [3,642.74], [1,704.73],
    ),
  ),
  caption: [Local echo and delayed SSH timings (one sample per SSH result).],
) <m7-results>

- *Terminal and editor.* #repo("plugins/term/vt_backend.h", [The VT interface]) wraps the Zig-built Ghostty VT library pinned at `ebb2320` for the release. A PTY connects the plugin to the shell, while the plugin owns scrollback, cursor, selection, and clipboard integration. #repo("plugins/nvim/nvim_ui.c", [Neovim]) uses MessagePack RPC and `ext_linegrid` for a single grid. Session-scoped `cwd.changed` events connect producers through the #repo("server/n2t_pubsub.c", [broker]), avoiding direct coupling while requiring topic and payload agreement. See #repo("tests/test_vt_backend.c", [VT]) and #repo("tests/test_nvim.c", [editor tests]).
- *UI and composition.* #repo("plugins/imgui/n2t_ui.c", [The immediate-mode helper]) rebuilds commands from plugin-owned state and leaves retained visual output to the server. It avoids putting widget objects into the wire protocol. The #repo("plugins/layout/layout_tree.c", [layout tree]) manages split, tab, and floating placement. The #repo("plugins/picker/picker_core.c", [picker]) supplies fuzzy selection, reused by the #repo("plugins/launcher/main.c", [launcher]) for local process spawn or session action publication. Session actions require a consumer. See #repo("tests/test_ui.c", [UI]), #repo("tests/test_layout.c", [layout]), #repo("tests/test_picker.c", [picker]), and #repo("tests/test_launcher.c", [launcher tests]).
- *Pixel producers.* #repo("plugins/image/main.c", [Image]) uses tiles or SHM for pan and zoom. #repo("plugins/pdf/pdf_core.c", [PDF]) uses Poppler/Cairo and compares output tiles, with polling-based live reload in the plugin. #repo("plugins/web/web_core.c", [Web]) tracks CEF paint damage in tiles and forwards input to the off-screen browser. This reuses mature source renderers at the cost of extra native dependencies. #repo("plugins/files/main.c", [Files]) reads directories on the plugin host. It sends draw commands for the tree and text previews and raster tiles for image previews. See #repo("tests/test_image.c", [image]), #repo("tests/test_pdf.c", [PDF]), #repo("tests/test_files.c", [files]), and #repo("tests/smoke_web.lua", [CEF smoke coverage]).
- *Shared drawing.* #repo("plugins/board/board_core.c", [Whiteboard]) keeps vector strokes and individual pen state at the owner. App-side state allows geometry to be replayed as commands while the server remains application-agnostic. See #repo("tests/test_board.c", [whiteboard]) and #repo("tests/smoke_plugins.lua", [live plugin coverage]).

*Browser scrolling.* CEF can report a large repaint even when parts of the page stay fixed. After the first full paint, the #repo("plugins/web/web_core.c", [web plugin]) compares the affected parts of 64 × 64 tiles with its retained view. It carries pending damage across paints and merges adjacent dirty tiles before upload. This trades local comparisons for fewer redundant pixel transfers. The #repo("plugins/web/main.c", [event loop]) shortens its network wait from 10 ms to 2 ms for 250 ms after wheel input. This can increase wakeups during scrolling. The 30 frames/s setting still limits browser paint cadence. The #repo("tests/smoke_web.lua", [loopback test]) checks delivered pixels with both shared memory and tile uploads. It does not measure physical display latency.

*Browser addresses.* The #repo("plugins/web/main.c", [web plugin]) accepts an initial address at launch or collects it in the tab before starting CEF. Image, PDF and Layout use the same #repo("plugins/imgui/n2t_prompt.h", [input control]) when launched without content. The prompt and content share one surface, so remote input follows the usual event route. Resolving a bare host to HTTPS there gives direct launches and managed tabs the same default. An explicit HTTP URL still works for a local development server. The default applies only at startup. The navigation callback continues to check the scheme of each top-level URL supplied by CEF.

*Cursor contrast.* The terminal uses an explicit cursor color when supplied and otherwise follows the default foreground. An opaque block over text changes the cell background and draws the character in contrasting ink. Movement restores the previous cell even when the underlying row is unchanged. Earlier measurements of translucent cursor overlays describe the archived implementation.

*Terminal configuration.* The #repo("contrib/foot.lua", [Foot profile]) records measured cell dimensions separately from the font file. The terminal needs those dimensions to size the PTY and map pointer coordinates, even when it runs on a host without the viewer’s fonts. For an explicitly configured regular face, the viewer looks for a matching bold face in the same family. At 29 px, synthetic bold widened the Iosevka NFM letter M from 15 to 17 pixels before fitting it back into a 15-pixel cell. The dedicated bold face keeps the original width. A #repo("tests/test_gui.c", [pixel comparison]) checks the styled cell against a directly loaded bold face. Each new viewer takes its font and pointer settings from the current CLI configuration. The CLI clears inherited overrides for omitted settings so that a new window can return to the defaults even when its parent still uses the profile. The terminal applies the history limit and encodes selection colors in the existing cell commands. This keeps font paths and pointer visibility off the wire. Changing the viewer font alone can leave it mismatched with an existing session’s cell dimensions.

== Stabilization and remaining limits

The roadmap records the following regressions and coverage.

- *Leader input and discovery (B1–B2).* The prefix leaves the title and tab strip unchanged while the viewer waits up to three seconds for a command. The native viewer consumes leader commands before forwarding input to the app. The CLI supplies the session list for all picker tabs.
- *Text state (B3–B4).* Changed-row submissions dropped earlier terminal output across commits. Terminal and Neovim now emit complete visible grids for changed views. Coverage includes retained rows, idle updates and reattach, and a live Neovim redraw that checks every cell in its fixture. This preserves replay at the cost of full-grid traffic.
- *Raster and shared input (B5–B6).* Bounded resize history lets the scene recognize stale tiles and SHM damage through the next commit after shrink. Per-viewer pointer sources keep overlapping whiteboard gestures independent, with cancellation on leave or loss of the routed target. Scene, server, and board tests cover resize races, interleaved drags, disconnect, and focus loss.

*Nested Wayland.* The #repo("plugins/picker/window.c", [picker]) passes dialog results to the SDL event loop. Initializing the full user event gives cancellation a null path and prevents an invalid free. On Qt Wayland under Xvfb, the GTK portal and Zenity returned the selected file and folder paths and left the form editable on cancellation. The #repo("tests/native/tabs.cpp", [tab suite]) also checked Foot selection colors and opening a tab with right Ctrl+Space followed by `c`. On Hyprland 0.57.2 under headless labwc at scale 1, the #repo("tests/test_hyprland_headless.sh", [focused window test]) measured 15 × 37 pixel cells and opened a tab without a keyboard leave event. Separate checks covered both Ctrl keys, all 16 palette entries, selection, the block cursor and pointer visibility. Physical input on the original desktop remains unverified.

*Packet loss.* A separate #repo("tests/native/network_loss.sh", [Linux loopback test]) ran TCP raster replay in fresh network namespaces. With netem configured for 1% loss, three runs recorded 493, 483 and 552 packet drops. Controls recorded zero drops. TCP retransmissions occurred in both conditions. In each run, both raw and Zstd viewers completed three rounds of tiny, noisy and full-frame updates. Reconstructed pixels, application byte counts and tile counts matched the reference throughout. This checks replay integrity while TCP remains connected. WAN latency and recovery from WAN outages remain unmeasured.

*Sidecar reconnect.* In a loopback-only namespace the #repo("contrib/n2t-tsnet/tailnet_test.go", [two-node test]) used temporary tsnet identities and local control and DERP servers. The native server allowed one client. After a half-close and EOF, a second connection received a new client ID. Both connections negotiated capabilities and exchanged ping and pong. This verifies slot reuse. Production login, access rules and raster replay over tsnet remain untested.

The checked-in bindings cover C, Lua and Zig. The editor uses a single grid. Durable sessions, per-session user authorization and live tailnet verification remain open. The release evidence covers Linux, with X11 and nested Wayland terminal runs, separate browser and CEF paths, and an offline sidecar relay.

== Raster decisions under load

The #link("review-bs4.typ")[raster review] isolates overdraw from coarse browser invalidations. At the eight-region limit the scene also considers merging an earlier pair to admit a distant write. For eligible viewers the server compares regions of 1,024 to 65,536 pixels with the previous image once per commit, sharing trimmed bounds before estimating each viewer’s raw cost. Smaller writes avoid comparison overhead and larger ones avoid long scans. Two distant 64 × 64 RGBA writes with one changed pixel each cost 32,844 raw bytes upstream in a synthetic pipe replay. Downstream they needed just 84 bytes, or zero on an identical repeat, excluding the common 20-byte commit. Each tile costs 38 bytes plus pixels. The commit still consumes credit. #repo("tests/test_server.c", [Two-viewer tests]) check that withholding an ACK forces full replay even on a repeat.

Small compressed messages can hide substantial decode work. The server yields between messages at 4 MiB of estimated raster work per client turn, charging at least a full image for the first write over a retained raster. It attempts eligible writes before refilling replays. A paused replay saving at least 512 KiB in one call waits for transport writes through that batch. This trades an extra client scan and possible idle time for fewer encodes ahead of input. Server burst tests check key progress across plain, encrypted and WebSocket streams. These are scheduling checks without a latency guarantee @thinc.

= Pre-stabilization Evaluation <historical>

The archived P7.2 trials predate the stabilization pass. The following tables and timings apply to the recorded binaries and fixtures. The current harness can exercise damage replay to an acknowledged raster viewer. The later two-leg benchmark in @path-evaluation uses a different workload and timing endpoint.

*Archive verification.* Agreement across viewers can miss a shared one-frame delay. In this audit the #repo("tools/bench/native/p72.cpp", [P7.2 checks]) matched archived hashes against regenerated raster images and terminal and editor replay with the archived font (`P72_TEXT=1`). The #repo("tools/bench/native/pathbench.cpp", [Pathbench checks]) regenerated the seed and 120 measured raster hashes and recomputed summaries. These checks reuse fixture code and leave the original timings unchanged.

== Method

P7.2 uses the real server, an SDK viewer, and a 640 × 432 viewport on one Linux host with an Intel Core i5-12450H. Each case has three runs of 30 measured actions after setup and six warm-up actions per run. The relay emulates 40 ms RTT and 20 Mbit/s in each direction. Nieh, Yang, and Novik showed that ordinary benchmark sequences can hide merged or discarded display updates @slow. The #repo("tools/bench/README.md", [P7.2 harness]) serializes actions and checks the completed visual result for each action.

Terminal inputs append four lines to a full PTY viewport through `n2t-term` and Ghostty VT. Each Neovim input replaces the first buffer line in a real embedded editor. Text cases compare draw commands with an adapter that rasterizes the same commands near the server and sends a full raw RGBA image through n2t. Both use the same SDL software renderer and font. The raster fixture changes one deterministic 64 × 64 patch. Unix compares shared-memory damage with raw dirty tiles. The emulated link compares dirty and full-frame Zstd uploads. The runner checks matching per-action RGBA hashes across modes and repetitions for each workload. Each transport uses a separate invocation. The paper checks frame hashes across both datasets at compile time. The two P7.2 archives in the paper's `bench-results` directory record raw samples and binary hashes @bench.

Latency runs from just before SDK input submission to a complete frame in viewer memory. CPU includes user and system time for the server, viewer, producer, and any adapter, including their children. Peak RSS is the largest sampled sum over those processes and can double-count shared pages. CPU and RSS exclude the harness and relay. CPU includes frame hashing after the latency timer stops. The plaintext stream counters include framing and payloads. Both configurations exclude TCP/IP headers and local traffic.

The SSH cases use the same nominal link settings with OpenSSH over private pipes, a temporary host key, an authenticated client, and a forced `n2t-bridge` command. The relay shapes ciphertext with SSH compression disabled. Byte counts exclude session establishment and teardown. Channel control traffic can cross the measurement boundaries. CPU and RSS include the bridge and SSH endpoints. The two suites ran concurrently on one host. Scheduling and pipe buffering affect achieved rates. We use these measurements to compare display representations within each transport. They cannot isolate the cost of encryption.

#let runs = json("bench-results/p7.2-benchmark.json").runs
#let encrypted = json("bench-results/p7.2-ssh-benchmark.json").runs
#let runs = runs + encrypted
#for workload in ("terminal", "nvim", "raster") {
  let trials = runs.filter(r => r.workload == workload)
  let frames(r) = r.samples.map(s => s.rgba_fnv1a64)
  assert(trials.all(r => frames(r) == frames(trials.first())),
         message: "Inconsistent frame hashes for " + workload)
}
#let cases = (
  ("terminal", "local", "draw", "Term. draw"),
  ("terminal", "local", "framebuffer", "Term. full"),
  ("nvim", "local", "draw", "Nvim draw"),
  ("nvim", "local", "framebuffer", "Nvim full"),
  ("raster", "local", "dirty-raw", "Raster raw"),
  ("raster", "local", "shm", "Raster SHM"),
  ("terminal", "wan", "draw", "Term. draw"),
  ("terminal", "wan", "framebuffer", "Term. full"),
  ("nvim", "wan", "draw", "Nvim draw"),
  ("nvim", "wan", "framebuffer", "Nvim full"),
  ("raster", "wan", "dirty-zstd", "Raster dirty"),
  ("raster", "wan", "full-zstd", "Raster full"),
)
#let cases = cases + cases.filter(c => c.at(1) == "wan").map(
  c => (c.first(), "ssh-wan", c.at(2), c.last()),
)
#let case-runs(workload, link, mode) = runs.filter(
  r => r.workload == workload and r.link == link and r.mode == mode,
)
#let metrics = cases.map(((workload, link, mode, label)) => {
  let trials = case-runs(workload, link, mode)
  let times = trials.map(r => r.samples.map(s => s.latency_ns)).flatten().sorted()
  let quantile(p) = fixed(times.at(calc.ceil(p * times.len()) - 1) / 1e6, 3)
  let cpu = trials.map(r => r.usage.cpu_ms / r.samples.len()).sorted()
  let rss = calc.max(..trials.map(r => r.usage.peak_rss_bytes)) / 1024 / 1024
  (label, if link == "local" { "Unix" } else if link == "wan" { "WAN" } else { "SSH" },
   quantile(0.5), quantile(0.95), fixed(cpu.at(calc.floor(cpu.len() / 2)), 2), fixed(rss, 2))
}).flatten()

#figure(
  result-table(
    (auto, auto, 1fr, 1fr, 1fr, 1fr),
    (left, left, right, right, right, right),
    ([*Case*], [*Link*], [*p50 ms*], [*p95 ms*], [*CPU ms*], [*RSS MiB*]),
    metrics,
  ),
  caption: [Input-to-frame latency (pooled nearest-rank percentiles), median run CPU per action, and peak sampled RSS.],
) <performance>

#let wire = cases.filter(c => c.at(1) != "local").map(((workload, link, mode, label)) => {
  let trials = case-runs(workload, link, mode)
  let total(direction) = str(calc.round(
    trials.map(r => r.at(if link == "wan" { "wan_stream_bytes" } else { "ssh_stream_bytes" }).at(direction)).sum() /
    trials.map(r => r.samples.len()).sum(),
  ))
  (label, if link == "wan" { "WAN" } else { "SSH" }, total("toward_server"), total("from_server"))
}).flatten()

#figure(
  result-table(
    (auto, auto, 1fr, 1fr), (left, left, right, right),
    ([*Case*], [*Link*], [*Toward server*], [*From server*]), wire,
  ),
  caption: [Mean plaintext (WAN) or encrypted (SSH) stream bytes per action across the emulated link, rounded to bytes. The viewer is remote for text and the producer is remote for raster.],
) <traffic>

== Text results

As @performance and @traffic show, terminal draw traffic averaged 28,613 downstream bytes per action and Neovim averaged 29,268. The baseline sent 1,106,016 for either workload. The Neovim fixture edited one line. The full-frame adapter sent the same number of pixels for both text workloads. At 20 Mbit/s its downstream bytes alone require about 442 ms of serialization per action. This explains much of the WAN latency gap, with the adapter, rendering, and scheduling also contributing. RFB's compressed encodings and incremental rectangles could change the result @rfb.

On Unix, the draw path also had lower pooled medians. The Neovim full-frame Unix run medians ranged from 14.742 to 28.734 ms. Across the four Unix and plaintext WAN text pairs, the draw cases used about 13 MiB less peak sampled RSS. The full-frame adapter adds rendering, a local viewer and producer path, and input forwarding. The CPU and RSS differences in @performance reflect the entire pipeline.

Over SSH, terminal draw commands used 28,664 downstream bytes per action against 1,107,264 for full frames. Neovim used 29,328 against 1,107,271. The three Neovim draw run medians were 78.720, 79.798 and 64.771 ms over SSH, compared with 74.806, 74.621 and 74.957 ms on the plaintext link. This variation makes small differences between transports difficult to interpret.

== Raster results

For the WAN raster runs the shaped link is on the producer side. Holding the codec fixed, sending a dirty Zstd tile cut upstream bytes by about 67 times and lowered median latency from 97.027 to 48.477 ms. Downstream shaped-link bytes stayed at 19 per action because the full raw pixel replay went to a local viewer. This historical comparison measures damage selection on ingress. @path-evaluation measures raster egress with both peers across shaped links.

Over SSH, dirty raster uploads averaged 1,041 bytes per action against 67,581 for full uploads. Both use Zstd.

On Unix, SHM had a pooled median of 4.647 ms versus 4.210 ms for raw tiles. The individual run medians overlapped (4.372–5.045 ms for SHM and 3.726–4.445 ms for raw), so this sample does not establish a stable latency advantage. In those P7.2 runs both paths copied pixels into the retained server raster and sent a full raw replay to the viewer.

== Limits and next measurements

The experiment covers one host, viewport, link profile, and viewer, with one action outstanding at a time. It does not measure optical presentation, GPU or browser performance, a physical WAN, encrypted TCP, loss, or congestion. The reported percentiles describe pooled samples. With three repetitions and a scripted workload, they provide limited evidence about tail latency under sustained interactive load. Three runs also give limited resolution for per-process resource differences, and periodic RSS sampling can miss transient peaks.

The data cannot identify a break-even point between raw, LZ4, and Zstd across content, damage rates, and link speeds. Raster ingress and text egress place different peers across the link and do not support a direct comparison between their WAN timings. The later two-leg comparison quantifies raster egress for an uninterrupted viewer. Comparing joins or stalls against uninterrupted playback would quantify the frequency and cost of snapshot recovery. Burst tests with concurrent inputs would show how often slow viewers skip commits and how much queueing delays interaction.

= Two-Leg Server Evaluation <path-evaluation>

== Method

The archived Pathbench run compared a saved C server baseline with a damage-replay build. Both sent raw viewer tiles. This comparison predates sparse region selection and viewer compression. Both ran on one Linux host with headless Python viewer and plugin peers. Each peer connected to the server's TCP listener through a dedicated plaintext proxy. The local profile forwarded without pacing. In the shaped profile, each direction on each leg independently added #int(pathbench.profiles.shaped.per_leg_rtt_ms / 2) ms propagation and serialized at #pathbench.profiles.shaped.per_direction_mbps Mbit/s. This models propagation and bandwidth separately, following the wide-area work @lai-wan. See the #repo("tools/bench/PATHBENCH.md", [benchmark method]) and #repo("tools/bench/baseline.md", [baseline reconstruction instructions]). TCP handshakes, packet overhead, loss, jitter and congestion are outside the emulation.

Each build and profile starts a fresh server. After negotiation, the plugin seeds one #pathbench.width × #pathbench.height RGBA8 surface. Each key press causes the plugin to send one deterministic raw #pathbench.patch_xywh.at(2) × #pathbench.patch_xywh.at(3) patch at (#pathbench.patch_xywh.at(0), #pathbench.patch_xywh.at(1)) and commit. Following slow-motion benchmarking, the viewer completes each update before issuing the next input @slow. It checks the commit sequence, compares the full retained raster with the expected pixels, and sends a one-credit ACK. The first #pathbench.warmup interactions warm up the path. Each recorded raster gets a SHA-256 hash. Initial rasters, recorded frames, and the UTF-8 draw-command response matched across both binaries and profiles. The #link("bench-results/pathbench.json")[archived run] records the binary hashes, all samples, and counters @pathbench-data.

Raster timing starts just before the viewer encodes and sends input and stops when it decodes the matching commit after applying all its tiles. The end timestamp precedes verification, hashing, and ACK. The raster p50 is the median and p95 is the nearest-rank observation. Each percentile describes one run per case. The final UTF-8 input gets one timed, verified draw-text response per case. Whole-case counters in the archive include handshake, setup, warm-up, raster and text. Per-interaction counters include the viewer ACK and n2t headers. The counters exclude IP/TCP headers, ACK packets and retransmissions.

#let path-cases = (
  ("baseline", "local", [Baseline], [Local]),
  ("new", "local", [Damage], [Local]),
  ("baseline", "shaped", [Baseline], [Shaped]),
  ("new", "shaped", [Damage], [Shaped]),
)
#let directions = ("viewer_to_server", "server_to_viewer", "plugin_to_server", "server_to_plugin")
#let frame-hashes(case) = (
  case.initial_sha256,
  case.raster.per_interaction.map(row => row.sha256),
  case.text.draw_command_sha256,
)
#for (build, profile, _, _) in path-cases {
  let case = path-case(build, profile)
  assert(frame-hashes(case) == frame-hashes(baseline-shaped), message: "Pathbench output hashes differ")
  assert(case.raster.samples == case.raster.per_interaction.len(), message: "Pathbench sample count differs")
  for direction in directions {
    assert(case.raster.total_bytes.at(direction) ==
      case.raster.per_interaction.map(row => row.bytes.at(direction)).sum(),
      message: "Pathbench byte count differs")
  }
}

== Raster response and traffic

#figure(
  result-table(
    (auto, auto, 1fr, 1fr, 1fr),
    (left, left, right, right, right),
    ([*Server*], [*Profile*], [*Raster p50*], [*Raster p95*], [*Text*]),
    path-cases.map(((build, profile, label, link)) => {
      let case = path-case(build, profile)
      (label, link, fixed(case.raster.p50_ms, 2), fixed(case.raster.p95_ms, 2), fixed(case.text.ms, 2))
    }).flatten(),
  ),
  caption: [Viewer input-to-commit latency in ms. Each row has #baseline-shaped.raster.samples raster samples and one text observation.],
) <path-latency>

#figure(
  result-table(
    (auto, auto, 1fr, 1fr, 1fr, 1fr),
    (left, left, right, right, right, right),
    ([*Server*], [*Profile*], [*V→S*], [*S→V*], [*P→S*], [*S→P*]),
    path-cases.map(((build, profile, label, link)) => (
      label, link, ..directions.map(direction => str(path-bytes(path-case(build, profile), direction))),
    )).flatten(),
  ),
  caption: [Mean stream bytes per recorded raster interaction. V is viewer, S is server, and P is plugin.],
) <path-traffic>

The byte counts in @path-traffic match the source-level predictions for one raw viewer tile and its commit in each build. Both builds receive the same patch on the producer leg. On the viewer leg, the revised server sends the acknowledged viewer just the patch, reducing egress by a factor of #fixed(baseline-egress / damage-egress, 1). At the shaped rate, those two viewer responses require about #fixed(baseline-egress * 8 / (pathbench.profiles.shaped.per_direction_mbps * 1000), 1) and #fixed(damage-egress * 8 / (pathbench.profiles.shaped.per_direction_mbps * 1000), 1) ms of serialization, respectively. The timed input, forwarding, and reply traverse all four directions, adding #int(2 * pathbench.profiles.shaped.per_leg_rtt_ms) ms of configured propagation before serialization, forwarding and processing. The egress reduction accounts for most of the shaped latency difference in @path-latency. The single text observation exercises input forwarding and command delivery and supplies no latency distribution.

== Connection setup

#figure(
  result-table(
    (auto, auto, auto, 1fr, 1fr, 1fr),
    (left, left, left, right, right, right),
    ([*Server*], [*Profile*], [*Peer*], [*TCP*], [*Confirm*], [*Total*]),
    path-cases.map(((build, profile, label, link)) => {
      let case = path-case(build, profile)
      ("viewer", "plugin").map(role => {
        let ready = case.readiness.at(role)
        (label, link, role, fixed(ready.connect_ms, 2),
         fixed(ready.connected_to_confirmed_ready_ms, 2), fixed(ready.connect_to_confirmed_ready_ms, 2))
      }).flatten()
    }).flatten(),
  ),
  caption: [Connection setup in ms, one observation per peer for each server build and profile.],
) <path-setup>

@path-setup splits client-to-proxy TCP connect time from the interval after connect through confirmed n2t readiness. Confirmation covers HELLO and the capability exchange plus a PING/PONG barrier. Proxy-to-server TCP setup can contribute to the confirmation interval. The shaped confirmation includes two sequential n2t round trips on that peer's leg, including the readiness probe. In every case, each peer sends #damage-shaped.readiness.viewer.bytes.client_to_server stream bytes toward the server and receives #damage-shaped.readiness.viewer.bytes.server_to_client through readiness. The single observations cover the Python harness and plain TCP protocol exchange. Session and surface creation and the raster seed follow readiness.

== Scope

This workload exercises one small rectangle, one viewer, one host and one interaction in flight. Its ACK cadence keeps the viewer eligible for damage replay and leaves the cost of joins, resize, and backpressure-driven snapshots to other workloads. It measures the headless response through viewer commit. Application rendering, monitor presentation, multi-viewer scaling, resource use, and live WAN behavior are outside its scope. The Python peers bypass the C SDK. @sdk-evaluation uses a separate local workload.

=== Delayed acknowledgements

A viewer can run out of credit while still holding exactly the image the producer changed. Following the emphasis on scheduling in THINC @thinc and on checking output quality alongside latency @slow, we withheld one ACK until a producer ping confirmed the next commit. The #repo("tools/bench/PATHBENCH.md", [experiment]) used the same patch dimensions and link settings as above. The previous server replayed 196,706 bytes to the viewer per update. Sending the latest damage bounds with the retained metadata reduced this to 3,170. Viewer ingress stayed at 43 bytes, producer ingress at 3,150 and server traffic to the producer at 39. The ping and pong contribute 20 bytes each.

#figure(
  table(
    columns: (auto, auto, auto, auto, auto),
    table.header([Link and replay], [p50], [p95], [CPU], [RSS]),
    [Local full], [3.51], [4.77], [681], [4480],
    [Local bounds], [3.11], [3.55], [618], [4436],
    [Shaped full], [194.98], [195.81], [997], [4408],
    [Shaped bounds], [39.88], [40.61], [725], [4412],
  ),
  caption: [Delayed ACK trials. Input to viewer commit in ms, mean server CPU in µs per action and maximum server peak RSS in KiB.],
)

The #link("bench-results/deferred-ack.json")[four comparisons] alternated build order and pooled 120 actions per row. Every frame matched byte for byte. Median viewer and producer connection readiness in ms was 2.21 and 2.57 locally before the change, 2.22 and 2.46 after it. On shaped TCP the corresponding pairs were 23.07 and 23.76 before, 23.05 and 23.72 after. Local timings varied across runs. These are headless measurements with a deliberate barrier, so they cannot predict how often real viewers exhaust credit.

We rejected applying the latest damage after multiple missed commits. It would omit earlier writes. The three-viewer test kept the full 196,706-byte recovery for a viewer missing the base, including when its output pipe was blocked. A control with prompt ACKs used 3,130 bytes per viewer update on both builds.


= C SDK Evaluation <sdk-evaluation>

The archived revision below predates the current write limits. Its write counts describe that experiment alone.

#include "sdk-results.typ"

= Compression After Damage Selection <codec-evaluation>

The following experiments and 4 KiB policy describe the archived comparison. The current server also handles cropped damage as described below.

#include "codec-comparison.typ"

== Current replay policy and evidence

If a viewer tile can hold 1,024 pixels and comparison shrinks a region from at least that size to fewer pixels, the selected group containing that crop qualifies for level-1 Zstd from 64 bytes. This keeps small solid patches compressible without trying every tiny write. Negotiation and the one-eighth saving requirement still apply @zstd. #repo("tests/replay_zstd.c", [Replay tests]) check flags, sizes and decoded pixels. Server tests cover a compressed 16 × 16 crop.

The #link("review-bs2.typ")[two-leg review] separates pixel equality from per-commit byte checks. In a fault injection test, duplicating a one-pixel tile preserved the image but raised traffic from 62 to 104 bytes. In two synthetic 100 Mbit/s viewer trials (30 rounds each, unpaced producer), compression shortened median frame delivery from about 268 ms to 19–30 ms while median viewer-to-plugin key time rose from about 2.9 ms to 9.8–14 ms. Raw ran first and viewer decoding shared the relay event loop. These observations cannot isolate codec cost or predict current interactive latency. The #repo("tools/bench/native/replay.cpp", [offline checks]) validate archived counts and timing controls without repeating those trials.

= Reliability and Performance in the v0.3 Working Tree

== SSH startup and connection sharing

Ten paired trials alternated fresh SSH connections and OpenSSH multiplexing over local pipes after a warmup pair. The manager and a detached terminal were already running. Median time for a repeat listing fell from 196.4 to 30.4 ms and close through CLI exit fell from 204.3 to 98.5 ms. Both improved in all ten pairs. The first list, which created the master in the shared case, took 165.4 and 188.5 ms respectively.

Read-only attach still launched a management request and a display bridge. Sharing avoided two authentications, yet median time to the first green terminal marker on software Xvfb was 632.1 versus 634.7 ms. Only six pairs favored sharing. These trials give no reliable estimate of a first-paint benefit on a wide-area network.

== Reattaching a managed SSH viewer

A display bridge can fail while the application and its supervisor remain healthy. Replaying a keystroke risks repeating a command whose effect the viewer never saw. On reported transport loss the #repo("gui/main.c", [viewer]) discards the old client, scene and queued input, keeps the window and starts a fresh handshake on a cancellable worker. The #repo("tools/cli/native/tabs.cpp", [coordinator]) keeps the lease and checks session ID, wire name, program and launch ID against a fresh listing before reattachment. A name and numeric ID alone can identify a replacement. Recovery preserves spectator mode and never starts a new application.

Delays of 250, 500, 1,000 and 2,000 ms bound repeated attempts. Each has five seconds through the first surface configuration. Two stable seconds restore the retry budget. Close and detach cancel recovery. If a separate release RPC fails, the #repo("tools/cli/native/manager.cpp", [CLI]) stores the token and release reason privately for a later command to that host. Cleanup requires the client runtime and supervisor to survive.

The #repo("tests/native/ssh_cli.cpp", [pipe-connected OpenSSH fixture]) cut the bridge under Xvfb. The writer recovered in the same window with one lease. Only the line entered after recovery reached the PTY. A spectator recovered without write access. Other cases rejected a replacement with the same name and ID, detached during a stalled handshake and restored a surviving session manually after retry exhaustion. The timeout bounds begin after failure detection. A silent network stall can last longer.

An additional two-tab test replaced the inactive session, interrupted the active bridge and blocked manager requests while allowing a new bridge. A shortcut selected the replacement by cached name during recovery. The coordinator now ignores the switch if it cannot refresh the session list. The replacement's green pixel count fell from 675 to zero. Remote tab refresh and opening Tree use a two-second lookup timeout even on a connected host. In one stalled Tree trial, detach took 15.15 s before the change and 2.11 s after it, with no remaining leases. Releases can still take two seconds per tab in sequence. The manager check and bridge attachment remain separate operations.

== Dense terminal grids

The draw builder and iterator validate each cell even when the caller only needs to forward the command. The first 14 bytes contain unrestricted coordinates, colors and style. The #repo("libn2t/n2t_draw.c", [validator]) now skips those fields, checks the four-byte little-endian length against the payload limit and remaining buffer, then checks UTF-8. This saves decoding work while preserving complete snapshots for late viewers. The 18-byte prefix must track the #repo("protocol/n2t_proto.c", [generated decoder]). #repo("tests/test_framing.c", [Framing tests]) cover malformed cells. A separate sanitizer run compared 100,000 mutated inputs with decoding followed by text validation.

A temporary C++ harness encoded one row-major 120 × 40 `CELL_GRID_DELTA` with 8 × 16 pixel cells. Each iterator trial initialized and read that command 5,000 times. The server trials instead sent 91,200 bytes of ASCII cell data per commit through unshaped pipes using the #repo("tools/bench/native/wire.hpp", [native fixture]). After 20 warmups, each viewer checked sequence and command bytes, acknowledged with one credit and synchronized by ping on each of 500 commits.

#figure(
  table(
    columns: (1fr, auto, auto), align: (left, right, right),
    table.header([Work per grid], [Before (µs)], [After (µs)]),
    [Iterator, all A], [34.17], [28.30],
    [Iterator, all é], [42.70], [31.33],
    [Iterator, every tenth cell CJK], [58.29], [28.66],
    [Server, one viewer], [118.80], [108.90],
    [Server, three viewers], [222.30], [218.65],
  ),
  caption: [Median process CPU time per grid across nine paired runs per case on one pinned Linux x86-64 CPU (GCC 16.2, `-O2 -g`). Run order alternated. Only the draw object differed.],
)

The mixed grid used U+754C among ASCII A cells. Server CPU fell in eight of nine pairs with one viewer (8.3% lower median). With three viewers only six pairs improved and the 1.6% difference is inconclusive. These dense grids say little about sparse updates. The wire bytes are unchanged.

An independent rebuild repeated the #repo("tools/bench/native/README.md", [paired workload]) nine times. Median iterator CPU fell from 37.53 to 30.22 µs for ASCII, 42.88 to 33.20 µs for é and 53.67 to 30.42 µs for mixed cells. Server medians fell from 123.55 to 112.49 µs with one viewer and 232.19 to 222.71 µs with three. All nine three-viewer pairs improved in the repeat, though the first series leaves the effect size uncertain. A new framing check compares the length offset and decoded slice with the generated codec and exercises unrestricted fixed fields.

== Remote terminal draw replay

One new character can replace a full retained list. In a populated 64 × 24 ASCII terminal, an echo added a 19-byte cell while an average of 11,276.5 bytes of cells repeated at the same coordinates. Independent compression preserves the ability to replay the latest snapshot after skipped commits.

An offline comparison on 30 captured populated echoes produced mean payloads of 11,357.5 bytes raw, 3,038.3 with a length-prefixed LZ4 block and 1,031.3 for a level-1 Zstd frame alone. On an i5-12450H the Zstd wrapper used 62.2 µs to encode and 38.3 µs to decode on average, versus 18.7 and 8.1 µs for LZ4. These thread CPU measurements used preallocated buffers and 41 batches of 600 operations after warmup. Zstd fell to 45.8 and 28.4 µs on repeat. No payloads fell between 822 and 11,082 bytes, so this sample cannot pinpoint the best threshold.

The live comparison added the four-byte original length to each transmitted Zstd frame. A native probe drove a raw PTY over unshaped loopback TCP with two credits per viewer. Three alternating pairs each measured 30 serial actions per case after warmup. The probe checked decoded text and frame sequences. The table counts downstream n2t bytes including headers and commit, excluding synchronization probes. CPU covers the server process including synchronization.

#figure(
  table(columns: (auto, auto, auto), align: (left, right, right),
    table.header([Action], [Mean bytes], [Median CPU (µs)]),
    [Prompt echo], [579 → 579], [126 → 114],
    [Populated echo], [11,390 → 1,067], [135 → 237],
    [Scroll four lines], [15,363 → 1,449], [122 → 260],
  ),
  caption: [One viewer before and after draw compression, 90 actions per row and setting.],
)

Populated echo and scroll each saved about 91% downstream. Rewriting identical rows produced no display traffic in either build. A legacy viewer retained the original byte counts. With two opted-in viewers each received the same savings, while median server CPU per populated echo rose from 180 to 396 µs. This first implementation encoded separately for each eligible peer.

The current server shares a single encoding attempt during immediate broadcast. Each peer still has its own credit, payload limit and output queue. The server frees the temporary result after traversal. Late joins and delayed replays start from raw state. A prototype comparison kept compression enabled on both sides and varied only sharing. Three pairs of 30 actions after warmup alternated which build ran first. Median server CPU per populated echo fell from 476 to 339 µs for two TCP viewers and from 1,490 to 819 µs for eight. With eight viewers, scrolling fell from 1,636 to 861 µs while prompt echoes rose from 490 to 533 µs. Viewer byte counts matched. Timings varied on the shared host and show no consistent single-viewer benefit.

=== Time to a decoded echo

In a separate experiment before sharing, one native SDK viewer sent serial printable keys to a populated 64 × 24 terminal. The server and terminal communicated over Unix. Linux netem in a private namespace applied 20 ms delay and 10 Mbit/s independently in each direction on the viewer’s plaintext TCP connection. The control used unshaped loopback. Only the draw capability changed within each pair. The timer ran from the SDK key press through commit receipt, including draw decoding, cell checks and sequence validation. ACKs followed the timer.

#figure(
  table(columns: (auto, auto, auto), align: (left, right, right),
    table.header([Viewer path], [Median (ms)], [p95 (ms)]),
    [Loopback], [0.497 → 0.632], [0.705 → 0.805],
    [Shaped], [50.451 → 42.007], [51.070 → 43.699],
  ),
  caption: [Raw → Zstd. Nearest ranks over five pairs of 30 keys per setting after three warmups per trial.],
)

Mean downstream draw and commit traffic including headers fell from 11,408.5 to 1,110.8 bytes per key. All decoded streams matched. The shaped median improved in every pair and the unshaped median rose in every pair. Raw always ran first. This controlled workload excludes SSH, rendering, display and added loss.

A repeat with the integrated server and #repo("tools/bench/native/README.md", [native echo benchmark]) matched the original decoded stream digest and byte counts. Shaped median and p95 fell from 50.752 and 51.798 ms to 43.169 and 43.901 ms. Unshaped median and p95 rose from 1.436 and 1.977 ms to 1.838 and 2.422 ms. The raw control also varied between runs. This one-viewer experiment measures the effect of enabling compression within each run and cannot isolate the cost of the sharing change.

Another integrated run reproduced the digest and traffic. With shaping, median and p95 fell from 50.471 and 51.645 ms to 42.097 and 43.464 ms. On loopback the median fell from 0.857 to 0.714 ms while p95 rose from 1.871 to 2.341 ms. The direction of the loopback median therefore varied across runs.

=== Mixed deployments

A private OpenSSH and software Xvfb check used the #repo("tests/native/ssh_cli.cpp", [CLI fixture]) with live Tree preview, writer and read-only attachment. The frozen beta lacks `DRAW_ZSTD`. Using either a beta server stack or beta GUI and picker yielded raw draw payloads of 13,837 and 13,932 bytes for the initial and updated displays. Current endpoints sent 1,073 and 1,092 bytes even when only the terminal came from the beta. All 24 decoded lists matched the corresponding raw state. Repeating the four combinations after integrating shared encoding gave identical flags, sizes and decoded results. These checks cover fresh connections and retained replay. Live server rollback remains untested.

== From an injected key to a visible pixel

Commit receipt excludes viewer rendering. The #repo("tools/bench/native/visible.cpp", [native probe]) times XTEST press and release through the first correct center pixel read by `XGetImage` on a private 1024 × 768 Xvfb display. It checks the prior color before injection and sleeps 100 µs after missed reads. The direct Xlib control paints a 4 × 4 square. In the 800 × 480 SDL software viewer, a server-side raw PTY responder checks alternating `r` and `g` bytes and erases the entire terminal to red or green. Only the viewer connection changes between Unix and pipe-connected local OpenSSH with the bridge.

#figure(
  table(
    columns: (1fr, auto, auto), align: (left, right, right),
    table.header([Path], [Median (ms)], [p95 (ms)]),
    [Direct Xlib], [0.30–0.76], [0.34–0.97],
    [Unix socket], [11.81–28.11], [16.27–31.65],
    [Local SSH], [15.23–30.13], [20.44–32.85],
  ),
  caption: [Ranges of per-run statistics for three runs per path on a fixed development build (Linux x86-64, SDL 3.4.22). Each retained 100 keys after six warmups with 10–30 ms pauses. The 95th percentile uses nearest rank.],
)

Path order varied. Even the direct control shifted substantially, and Unix and SSH exchanged rank. Subtracting these measurements would give an unreliable estimate of transport overhead. The #repo("tools/bench/native/README.md", [experiment]) includes scheduling and polling. It excludes startup, WAN delay, physical input and scanout. A full-screen erase also differs from typing one glyph. These runs cannot attribute a latency change to grid validation.

A follow-up on local software Xvfb used an interactive Bash prompt, alternating 16 insertions with 16 deletions and checking the moved cursor and edited cell. With 90–110 ms pauses after each response, 256 edits took 18.93 ms at the median and 30.88 ms at p95. The matched erase control measured 14.35 and 31.35 ms over 256 actions. Shortening pauses to 10–30 ms moved the erase median to 26.35 ms. In separate traces the median edit reached the viewer's swap routine in 2.40 ms and spent 15.89 ms there through presentation. The cursor and color probes read different pixel areas. The pacing sensitivity and presentation cost limit what a reduction in stream bytes can predict about visible latency.

In two traced Unix runs, median terminal processing from first input read to frame send took 0.45 and 1.31 ms. Median time in `SDL_RenderPresent` took 10.66 and 23.34 ms. The pixel can become readable before that call returns. These intervals include scheduling delays and their percentiles do not add. Disabling SDL framebuffer acceleration in the X11 software fixture lowered p95 in four of four pairs but lowered the median in only two. Pooled over 400 keys per setting, median and p95 were 14.50 and 33.36 ms by default and 8.68 and 20.25 ms with acceleration disabled. This driver-specific result leaves the production setting unchanged.

Another experiment replaced the active viewer's one-millisecond sleep with a socket poll of the same duration. Eight runs crossed Unix and local SSH with 16 and 29 pixel fonts and reversed the starting order. Within each run the viewer alternated two keys per mode. Across 1,600 same-color pairs, polling shortened the median paired interval from key callback to first draw list by 0.434 ms and the corresponding time from injection to visible pixel by 0.311 ms. Visible p95 increased in six runs, including all four SSH runs. With the default font over SSH, pooled p95 rose from 33.88 to 35.52 ms. Idle CPU moved in opposite directions across fonts. The viewer retains the sleep.

=== Draw compression over OpenSSH

We filled 23 rows of a 64 × 24 terminal above a Bash prompt, typed `echo hello world` and erased it with 16 backspaces. Each fresh local OpenSSH connection carried one warmup cycle and one measured cycle. The native GUI ran on software Xvfb with 15 × 37 pixel cells. After a 90–110 ms pause, we timed XTEST injection through the first readback of the moved cursor. We then checked the edited cell and hashed the full window. All 1,024 captures including warmups matched by edit state.

#figure(
  table(columns: (auto, auto, auto), align: (left, right, right),
    table.header([SSH path], [Median (ms)], [p95 (ms)]),
    [Shaped], [86.65 → 70.42], [116.40 → 104.63],
    [Unshaped], [23.93 → 62.49], [69.84 → 66.70],
  ),
  caption: [Raw → Zstd draw replay. Pooled nearest ranks over 128 edits per setting and path. Each setting ran first in two of four pairs. SSH compression was off.],
)

Only the GUI offer of `DRAW_ZSTD` changed within pairs. Mean draw payload fell from 11,157 to 1,083 bytes, excluding headers, commits and transport overhead. At 10 Mbit/s with 20 ms delay each way, paired median savings were 7.56, 46.58, 7.58 and 7.45 ms. Three were close to the 8.06 ms difference in payload serialization time. Unshaped medians clustered near 23 and 63 ms in both modes. Compression saved 39 ms in one pair and cost 39–41 ms in three. Four pairs on a shared host cannot separate scheduling, transport and rendering effects or predict physical display latency.

A follow-up traced 128 unshaped edits across four local SSH connections. Splitting at 43 ms gave 61 fast and 67 slow edits with median key-to-pixel times of 23.10 and 63.70 ms. All reached decoded draw within 6.63 ms (medians 3.03 and 5.68 ms). Most of the gap came after dispatch. Median SDL flush and presentation took 19.85 and 56.77 ms on software Xvfb. A Unix socket control also showed slow edits. Low sampled CPU frequency correlated with slow frames on this shared host. Pinning the GUI thread raised p95 on both paths.

With shaping, Zstd reduced median time from bridge output to the last SSH socket read before draw dispatch from 29.60 to 21.13 ms, with 64 edits per mode at normal affinity. Reporting both draw arrival and visible pixels separates that saving from presentation variability.

== Memory held between updates

*Draw buffers.* A private prototype released buffers larger than 2 MiB after 64 uses of at most 64 KiB each that left the buffer empty. After a single 16,760,836-byte draw and 96 small replacements with two raw pipe viewers, server allocator usage fell from 49,178 to 38 KiB relative to the current server. Consecutive large draws could reuse capacity in both builds.

To test regrowth, we repeated a 4,190,212-byte draw followed by 72 draws of 4,095 bytes eight times. Six pairs per mode alternated build order on one CPU. Final glibc usage fell from 12,314 to 38 KiB, but both sampled peaks reached 16,406 KiB. Reallocation calls rose from 603 to 714. Median server CPU for the eight cycles rose from 99.7 to 141.2 ms with raw replay and from 207.5 to 242.2 ms with Zstd. All 12 pairs showed an increase. These instrumented pipe trials checked decoded bytes and sequences. Idle or backlogged peers may never reach the release threshold. We omitted routine trimming.

*Raster versions.* An unfinished replay can hold an entire earlier image outside the output queue. In an early trial, four viewers stopped reading on successive versions of a 1024 × 1024 RGBA surface. With the current image, five distinct 4 MiB images remained live. Under a 30 MiB server address-space limit, staging a one-pixel change for frame six failed with `ENOMEM`. The server disconnected the producer and removed its surface. All three responsive viewers received the removal and could still ping the server.

At the same limit, three controls completed 200 mixed draw and raster commits and 100 reattachments. The four viewers either stalled on the same image, drained their snapshots before withholding credit, or disconnected mid-replay. At 48 MiB the staggered case also completed. Five images remained live at commits 50, 100, 150 and 200. Disconnecting the stalled viewers released all four older images. All 306 draw compression scratch allocations were freed. These synthetic limits depend on the allocator. A memory budget must cover distinct retained versions and staging space as well as queued bytes.

*Initial recovery.* On staging `ENOMEM` before pixel writes, the #repo("server/n2t_server.c", [server]) freed drained output buffers over 2 MiB and retried once if it reclaimed space. The reader retained the tile, preserving partial writes and replay images. This covered raw and scratch-decoded tiles but excluded scratch allocation, direct compressed staging and SHM. Buffers could later regrow.

After a 4,190,212-byte draw, four viewers stalled on frames two through five. At 46 MiB the producer previously disconnected at frame seven. Reclaiming 12 MiB allowed 200 commits and 100 reattachments. At 30 MiB no buffer qualified and staging still failed. An eviction prototype saved the producer but dropped a viewer within 83 ms. At 48 MiB the viewer resumed after the same pause, so the initial retry avoided eviction. All 24 draw-only burst controls still used 603 reallocations each, leaving raster retry cost unmeasured.

*Current candidate.* Allocation estimates now cover direct compressed staging, decode scratch and SHM damage. Freeing a stale image triggers a retry. After 250 ms the server may disconnect all holders of one stale image if each has been write-blocked for 250 ms. After one second of unresolved pressure the server can disconnect the producer. In the #repo("tests/test_server_pressure.c", [regression]), four viewers survived the grace period, one was then evicted and three ACKed the next frame. Resize discards deferred pixels but still releases SHM.

In #repo("ROADMAP.md", [30 MiB Linux pipe trials]), four viewers stalled on successive full frames. At 832 × 832 and 1024 × 1024 the previous server lost the producer on updates six and four respectively. A responsive spectator verified pixels for ten commits in all 12 candidate runs (two sizes, two pause patterns, three repeats). Without resumption the server evicted one and two viewers respectively. At both sizes the first viewer, resuming 83 ms into update six, received correct pixels on commits 1, 5 and 10.

== Idle terminal cost

On a private software-rendered Xvfb display, a managed shell sat idle with one viewer, then with an additional read-only viewer. Each measurement lasted ten seconds after three seconds of settling. Two runs per server used current, pinned, pinned, current order with the same clients and supervisor. This comparison used a saved copy of the earlier draw validator to match the pinned server and SDK sources. The #repo("tools/bench/baseline.patch", [patch]) reconstructs the pre-compression baseline from the `v0.3.0-rc3` (RC1–RC3) snapshot rather than the post-M7 working tree or the earlier frozen private beta. Two fresh builds matched the original 35-file manifest digest. For each role, the server, pipe server and SDK archive were byte-identical across builds on the same toolchain.

Summing Linux thread scheduler time, the current viewer used 3.35–4.31% of one core alone and both viewers together used 6.72–7.03%. Voluntary context switches rose from 885–895 to 1,790–1,808 per second. These approximate wakeups. A separate six-second check counted 5,412 one-millisecond SDL delays and 5,411 voluntary switches for one viewer. Across all eight windows the supervisor used 2.92–5.06 ms per window. The terminal and server recorded no CPU time or switches, and counters for successful `sendmsg`, `readv` and `recvmsg` bytes stayed flat. These short intervals exclude X server cost and cannot establish a power saving or a difference between server versions.

The #repo("tools/bench/native/visible.cpp", [native probe]) now offers `visible idle`. It samples one local viewer's threads before and after ten quiet seconds, then measures key-to-pixel time after 300–330 ms pauses. It omits the supervisor and can miss threads that start and finish between samples.

Separate trials tested longer waits after 250 ms of inactivity. Across two four-second intervals per setting, the managed viewer used 4.40% of one core with the original sleep, 1.46% with a 4 ms socket poll and 3.75% with a 2 ms SDL event wait. The poll cannot wake on SDL input. Local first-key dispatch p95 rose from 1.30 to 4.20 ms. The SDL wait cannot wake on socket activity. Median time from unsolicited terminal output over local SSH to draw-list dispatch rose from 1.94 to 2.36 ms and from 1.86 to 2.35 ms in a reverse-order repeat. Each setting had 100 samples per case after warmup. Pixel timings varied under shared load. Neither alternative consistently preserved responsiveness.

== Native startup

A local probe timed fresh CLI processes from before fork. In the initial default series (12 observations each), median time to exit was 4.74 ms for help and 4.85 ms for an empty list. Median time to visible content under Xvfb was 98.36 ms for the empty picker and 370.67 ms to attach to a running terminal. Two launches with a fresh manager and empty viewer caches took 746 and 910 ms. The probe did not flush host caches.

In a separate six-session comparison, each terminal received two attachments in alternating order. Median time to a green marker fell from 284.89 ms at SDL defaults to 90.12 ms with both `SDL_RENDER_DRIVER=software` and `SDL_FRAMEBUFFER_ACCELERATION=0`. All six pairs favored software, including the first default run at 689 ms with a fresh shader cache. X11 readback includes polling and scheduling delays. These observations establish neither input readiness nor performance on a physical GPU.

To separate the two settings, a follow-up measured six warm-cache attachments per configuration. On Xvfb, median time to the marker was 466 ms at defaults, 487 ms with software rendering alone and 172 ms with both settings. On nested Wayland the first two medians were 892 and 926 ms. Disabling framebuffer acceleration there prevented startup. Both displays used Mesa llvmpipe. Software rendering alone still used OpenGL for presentation. All 30 timed attachments repainted after input and detached by shortcut. The viewer retains SDL defaults.

== Detecting early exits

The server can send `SURFACE_CONFIGURE` before the terminal starts its shell. Even a first frame can precede shell exit. A prototype that accepted the first commit reported success for all 36 short-lived launches across three fixtures. The #repo("tools/cli/native/manager.cpp", [supervisor]) initially watched for exit for 80 ms after configuration. A Linux process file descriptor let it wake early on plugin exit where available.

In 12 alternating pairs per case, median CLI time for a fresh detached terminal was 139.82 ms before and 140.06 ms after the change. With the manager running, median time to report failure fell from 91.06 to 13.74 ms for `/bin/false` and from 90.94 to 40.15 ms for a fixture that printed the same marker as the live program and exited after 25 ms. Both builds rejected all 48 failures, including a missing executable and `/bin/true`.

Delaying execution of a missing shell by 300 ms exposed a gap in that check. In four trials the supervisor reported success before the terminal attempted to run the shell. It now starts the 80 ms interval for terminals at the first frame commit on the configured surface. The #repo("plugins/term/main.c", [terminal]) reaches that point only after the PTY child has passed its execution check. Other plugins retain the configuration-based interval. All four repeated trials rejected the missing shell after the execution attempt. A process can still exit after the interval.

An earlier producer can leave a surface behind after detaching. Its replayed frame could satisfy the startup check for another terminal. The server now reports at least one client for any room with retained surfaces, keeping it out of the pool of empty rooms. To detect a competing producer, the terminal reports its own surface ID over a private socket before starting the shell. The supervisor checks this ID against the surface that committed the frame.

Failed launches also consumed session slots. The supervisor now explicitly detaches its launch spectator on failure when it created the room. The #repo("server/n2t_server.c", [server]) checks for reclamation on explicit detach and disconnect. It reclaims a cancelled room once no attachments or surfaces remain. A new attachment cancels reclamation. A failed launch into an existing room leaves that room intact. Cleanup depends on the supervisor delivering the detach request.

== Capturing the sources

At review time Git tracked only 28 project files. A Git-only export would omit the build and application. The #repo("tools/dist.sh", [packager]) selects working files including generated bindings, native tests and benchmark sources. The full snapshot adds a clean pinned Ghostty archive and the paper with its datasets. By default, `make dist` writes `n2t-snapshot.tar.gz` and its `.sha256` sidecar in `build/dist`. The archive expands under `n2t-snapshot/`. The smaller `make package BUILD_DIR=build/candidate` output, `build/candidate/n2t-source.zip`, omits Ghostty, the paper and its benchmark datasets but includes the migration baseline. The earlier private beta remains separate at `build/n2t-source.zip`. Normalizing ordering, timestamps and ownership permits byte comparisons across full captures of unchanged inputs. The #repo("docs/packaging.md", [manifest check]) detects files missed by the selection patterns. Binary reproduction still depends on external toolchains and libraries.

Both frozen source archives passed checksum checks before the local `build/dist` directory disappeared. Only the v0.2.0 digest survives in the #repo("ROADMAP.md", [release record]). None of eight later test archives matched it. Repeating a capture of today's sources cannot recover the earlier release. The old cleanup recipe could remove the entire build tree even with private overrides. The cause of the loss is unknown. Simulated removal with the revised #repo("Makefile", [recipe]) selected generated outputs under the configured directories and excluded the distribution directory.

== Migration and installation evidence

The #repo("docs/migration/baseline.md", [M0 baseline]) separates retained measurements from desktop observations without raw traces. M1 and M2 verified #repo("tests/test_m1_3_discovery.sh", [executable discovery]) and #repo("tests/test_m2_split.sh", [SSH reconnection]) with the app installed only at the destination. M3 and M4 #repo("protocol/tests/check.sh", [tested]) negotiated session operations, server-owned desktop layout and routed input. M5 and M6 exercised replaceable commands, picker and tabs with #repo("tests/test_m6_2_external.sh", [independent Python peers]). The #repo("docs/migration/compatibility.md", [legacy coordinator]) remains available.

M7.2 distinguished #repo("docs/migration/last-close-policy.md", [normal close, detach and viewer loss]). The #repo("tests/test_m7_3_install.sh", [M7.3 installation test]) rebuilt a source ZIP on Linux. The relocated core started and stopped without graphics linkage. The desktop selected 14 standard plugins on a host with CEF. After web and PDF removal, all eight external checks passed. Both viewers recovered the same counter surface and value. These functional checks do not measure physical display latency or live tailnet performance.

== Research-driven performance and sandboxing decisions

Four research-backed improvements were implemented directly without changing wire formats or adding external dependencies:

- *Synchronized terminal commits (`DEC 2026`).* The #repo("plugins/term/main.c", [terminal plugin]) queries Ghostty's synchronized-output mode @dec-2026 and defers `FRAME_COMMIT` while mode 2026 is active, bounded by a 32 ms safety deadline so a stalled application cannot freeze output. Resetting mode 2026, reaching the deadline, resizing, reloading theme state or exiting flushes one atomic frame, avoiding torn TUI redraws and redundant SSH commits.
- *Reusable Zstandard contexts and 512-byte draw-list compression.* #repo("libn2t/n2t_compress.c", [The compression helper]) previously called one-shot `ZSTD_compress` and `ZSTD_decompress` per frame, allocating and freeing contexts on every packet. Lazy per-thread `ZSTD_CCtx` and `ZSTD_DCtx` contexts with `pthread` destructors reduced median DrawList compression CPU time across ten alternating batches of 10,000 frames from 12.436 to 10.453 #sym.mu\s at 1 KiB (1.19#sym.times), from 24.744 to 22.908 #sym.mu\s at 4 KiB (1.08#sym.times), and from 68.722 to 63.847 #sym.mu\s at 16 KiB (1.08#sym.times) with byte-identical decoding. Lowering #repo("server/n2t_server.c", [the server's]) `DRAW_ZSTD` threshold from 4,096 to 512 bytes (while keeping the 12.5% minimum savings gate) extends compression to compact terminal and UI updates.
- *Salsify-style replaceable preview pacing.* Rather than adding a separate preview queue, #repo("server/n2t_server.c", [the server]) reuses its retained scene and dirty-view tracking to defer replaceable `N2T_VIEW_MODE_PREVIEW` frames whenever a viewer has queued transmit bytes or unacknowledged commits @salsify. Foreground writer, spectator and control frames bypass preview deferral, and pending previews resume round-robin once the transport drains and acknowledges, preventing Overview thumbnails from stalling typing without starving previews.
- *Unprivileged Linux Landlock self-sandboxing.* #repo("libn2t/n2t_sandbox.h", [A 62-line inline helper]) applies Linux Landlock @landlock (`PR_SET_NO_NEW_PRIVS` plus filesystem rulesets, gracefully skipped on unsupported kernels) to `n2t-tabs`, `n2t-commands`, `n2t-image` and `n2t-pdf` after startup socket and target-file open, without requiring user namespaces or `bwrap`. On Linux Landlock ABI 11, #repo("tests/test_sandbox.c", [enforcement tests]) verified `EACCES` on `/etc/passwd`, preserved `getcwd()` and inherited descriptors, and confirmed byte-identical rendering across all 18 pages of this paper in `n2t-pdf` (retaining read-only access only to the watched PDF file when live reload is enabled).

= Future Work

The #repo("docs/migration/compatibility.md", [retirement plan]) moves commands, picker, tabs and shortcuts to destination-owned M5 plugins hosted by the server through negotiated desktop interfaces. Standard SDL now defaults to Protocol 1.2 desktop output; remaining retirement work updates the legacy smoke suites and adds dynamic desktop window titles.

== Research-driven future work

The #repo("docs/migration/research-proposals.md", [remaining research proposals]) would trace startup and presentation across layers @xtrace together with Wayland `wp_presentation` scanout timestamps @wp-presentation, test further picker startup consolidation @nfsv41, compare Zstandard prefix-dictionary deltas (`ZSTD_CCtx_refPrefix`) @zstd against VCDIFF @vcdiff on acknowledged DrawList bases, evaluate QUIC streams and unreliable datagrams for head-of-line isolation and roaming @quic @quic-datagram, add Qubes-style compositor trust-domain badges @qubes-gui and bounded `CopyRect` scroll blits for raster apps @thinc @rfb, narrow desktop component authority @capsicum, require a user gesture for clipboard transfers @eros-window and evaluate speculative echo offline @client-speculation.

Reproduce the M7 fixtures, then alternate baseline and prototype on one host for 30 paired launches per profile. Separate fresh SSH from warm control connections. Keep Unix sockets and unshaped pipe SSH as controls. Publish raw samples, median, p95, failures, bytes per action in each direction and CPU per viewer. Confirm gains on a real WAN and physical display.

= Conclusion

n2t lets applications choose display representations per surface while viewers share a retained scene. In the archived P7.2 trials, structured text reduced viewer egress and compressed damage reduced producer ingress in their respective workloads. In the recorded two-leg C server comparison with both legs shaped, raw damage replay lowered raster input-to-commit p50 from #shaped-p50 and p95 from #shaped-p95 while preserving the reconstructed frames. The ACK requirement gives the server a known base for small updates, and full snapshots let viewers join or recover after skipped commits. For the remaining pixels, the archived page sample favors Zstd over gzip in both bytes and CPU. LZ4 trades more bytes for less CPU. The synthetic key delays warrant a controlled comparison with viewer decoding isolated from input timing and current scheduling. The local C SDK experiment covers WebSocket upgrade and input delivery with queued output. Deployment measurements under sustained multi-viewer load remain open.

As of 17 December 2026, S1, M0–M6, M7.2 and M7.3 are complete within scope. All post-review stock suites passed, including `smoke-ssh-loss`. M7.1 still requires physical Hyprland tests, hardware key-to-display measurements and live tailnet/WAN checks.
