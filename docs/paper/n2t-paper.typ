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

= Introduction

A terminal running a shell and a PDF preview can occupy tabs in the same n2t window. A terminal can describe a scroll in cells, while a PDF renderer can supply pixels. Each managed application runs in its own named server session. The server manages surface ownership, composition, and viewer attachments. Plugins retain application state, such as a PTY or an embedded editor process. A viewer can leave and return while the server and producers continue to run. The server stores its scene in memory and removes a producer's surfaces when its connection is lost.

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

The record covers the #repo("ROADMAP.md", [roadmap]) through v0.2, including stabilization, raster damage replay, C SDK changes, and management of application sessions. Module and test links refer to repository paths. The #repo("docs/rfc/n2t-protocol.typ", [protocol draft]) specifies wire behavior. @historical reports the earlier performance evidence. @path-evaluation measures raster replay with both legs shaped, @sdk-evaluation examines local C SDK work, and @codec-evaluation compares lossless encodings for the remaining pixel bytes. These measurements predate the v0.2 supervisor, picker, and native tabs.

== Where rendering happens

The core and flat SDK use C (GNU11 in the native build), giving native access to SDL3, Ghostty VT, and CEF and direct control of buffer ownership. A runtime-specific plugin ABI would tie applications to that runtime. An out-of-process wire interface allows independent plugin languages and hosts at the cost of encoding, transport, and lifecycle management. The project vendors `flag.h` for CLI parsing, `conf.h` for Lua configuration, `cum.h` for array utilities, and `fstr.h` for fuzzy search. The #repo("tests/test_thirdparty.c", [vendor smoke test]) checks their build integration. The release validates Linux, where the application plugins rely on native libraries and Unix process interfaces.

Text producers send positioned runs, grid cells, primitives, and clips. The #repo("gui/n2t_gui_render.c", [SDL3 renderer]) uses SDL_ttf and caches glyph textures. Geometry comes from the producer while fonts and rasterization can vary by viewer. An all-pixel path would centralize rendering and transmit the resulting pixels. An all-command path would require mapping PDF or browser painting into the command vocabulary. Hybrid surfaces let those plugins render their own pixels and use commands for structured content. WebRender provides a precedent for separating display lists from painting @wr. Allocation and copying remain in draw, raster, and codec paths.

== What a commit retains

On `FRAME_COMMIT`, the server replaces the changed layers for one surface. It concatenates draw lists submitted in that commit and stores the resulting commands. It copies the previously committed raster into a pending buffer on the first pixel update of a frame, then patches the supplied rectangles. Each surface has its own sequence. A composition containing several surfaces can therefore expose updates from different commits.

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

The #repo("server/n2t_server.c", [server]) multiplexes nonblocking peers in a single `poll` loop and attempts output after dispatch, including output generated for another peer. Each commit scans clients for attachments and encodes delivery against each peer's payload limit. Per-surface ACKs advertise frame credit, capped by a 64-entry sent window. A 1 MiB output high-water mark pauses replay between tiles and a separate 128 MiB per-peer cap limits queued output. Behind a stalled view the server can skip intermediate commits and deliver the latest snapshot. Paused viewers of the same replaced raster share an immutable copy. This preserves tile and commit coherence while retaining old pixels until the corresponding replays finish. Independent queues let viewers progress at different rates. Fan-out still consumes per-viewer serialization and shares server CPU. #repo("tests/test_server.c", [Server integration tests]) cover replay, credit, and ACK validation.

An interactive update follows viewer → server → producer for input and producer → server → viewer for display. Each leg contributes propagation, serialization, and queueing. Damage and compression can reduce producer ingress. The saved server baseline replayed full raw rasters, so even a small edit incurred a surface-sized transfer from the server to each viewer. The scene records the preceding commit as the raster base and tracks both the bounds of all tile and SHM writes and a cover of up to eight rectangles. The server considers damage only when the viewer has ACKed the base, has no outstanding commits, and qualifies for immediate incremental delivery. Joins, stale or missing ACKs, skipped updates, and invalidated bases such as after a resize use a full snapshot. For eligible updates the server compares the sparse cover with one bounding box using raw bytes including headers at the viewer’s tile limit. It merges nearby rectangles when this adds no bytes and uses multiple regions only for a strict saving. The scene still retains a full raster.

RFB similarly sends changed rectangles against a valid framebuffer, with refresh requests controlling delivery @rfb. n2t uses its existing per-attachment ACK and credit to establish a safe base for server push. THINC and the earlier remote display studies motivate prompt delivery and limiting bulk traffic in the shared stream @thinc @yang-display. n2t preserves stream order, so queued tiles can still precede interactive messages. @path-evaluation measures both legs with a single viewer. The server tests exercise snapshot recovery after credit exhaustion and verify that a paused replay retains the correct pixels when a later commit replaces the raster.

== Wire protocol and handshake

The version 1.0 frame uses a 12-byte little-endian header with a 32-bit payload length, 16-bit opcode and flags fields, and a 32-bit target ID. Version and capability negotiation begins with `HELLO` and `HELLO_ACK`. Peers match the major version, select the lower minor version, and intersect capability masks. They exchange payload limits through `CAPABILITIES` and use the smaller limit, with a protocol ceiling of 16 MiB. Session and surface messages address server-assigned IDs. Explicit lengths let readers validate the payload and walk commands without relying on aligned C struct casts.

The #repo("protocol/n2t.json", [schema]) and #repo("tools/n2t-gen", [generator]) drive the checked-in C, Python, and Zig codecs. Direct binary fields allow borrowed receive slices with buffer-scoped lifetimes. A general-purpose serializer would provide an existing tooling ecosystem. The explicit frame instead keeps codecs independent of a serialization runtime and makes the project responsible for compatibility, dispatch rules, and validation. The #repo("libn2t/n2t_frame.c", [framer]) handles partial I/O, and the draw iterator validates nested clips. #repo("tests/test_protocol.c", [Codec]) and #repo("tests/test_framing.c", [framing]) tests cover wire formats, lengths, and invalid commands.

After transport setup, the server queues `HELLO_ACK` and its own `CAPABILITIES` in response to `HELLO`. The client returns the agreed mask and its limit. The server gates application requests on that exchange and times out incomplete setup. The C SDK validates the echoed role and the granted mask in `HELLO_ACK`, sends and flushes its capability echo, then validates the server's `CAPABILITIES` before returning from the synchronous handshake. This lets the echo travel while the SDK waits for the server's capabilities and preserves stream order for the first application request. Waiting for the granted mask matters because the server can offer a subset of the requested capabilities. The exchange requires no extra server reply to the echo. Pathbench adds a PING/PONG to confirm readiness at the server. Transport authentication, where configured, precedes n2t negotiation. #repo("libn2t/n2t_client.c", [Client SDK]), #repo("tests/test_client_sdk.c", [SDK tests]), and #repo("tests/test_server.c", [server tests]) trace both sides.

== Transports, compression, and admission

Unix sockets support shared-memory descriptor passing with `SCM_RIGHTS` @unix. The producer submits a dirty rectangle and holds its storage until `SHM_RELEASE`. This avoids putting pixel bytes into the producer's socket stream. The server reads the dirty rows and copies them into its retained raster. On byte-stream transports, a producer can send raw tiles or negotiate LZ4 blocks or Zstd frames for the pixel payload @lz4 @zstd.

Raw tiles avoid codec work. LZ4 and Zstd offer lossless alternatives per tile. The SDK falls back to raw if the requested codec was unnegotiated or encoding fails to shrink the bytes. The server decodes into a bounded buffer and checks the decoded size against the tile layout. Each connection negotiates independently. The server selects a fresh encoding for each viewer tile after damage selection and row packing. Producer compression and SHM therefore have no bearing on the viewer’s ability to decode a replay. The historical dirty/full comparison holds the codec fixed. #repo("libn2t/n2t_compress.c", [Codec helpers]), #repo("tests/test_framing.c", [codec tests]), and #repo("tests/test_transport.c", [transport tests]) cover the data paths and descriptor passing.

For SSH, the SDK launches a non-PTY command channel to `n2t-bridge`, which relays bytes to the server's Unix socket @ssh. The optional Go `tsnet` sidecar independently forwards a tailnet TCP port to that socket @tsnet. These bridges are byte relays. The GUI offers `REMOTE_REPLAY` on nonlocal viewer transports so the server can use adaptive Zstd across either relay when both capabilities are negotiated. The server's Linux Unix-socket UID check sees the local bridge account, so tailnet access rules and SSH login policy govern admission at the remote boundary. The sidecar has offline relay checks. A live tailnet deployment is outside the evaluation.

The server also supports plain TCP and an optional encrypted TCP mode. The latter uses a project-specific libsodium handshake with static and ephemeral keys, a server key pin and a configured pre-shared key, followed by ChaCha20-Poly1305 records. The native GUI connects without supplying the SDK's crypto options. The WASM adapter carries n2t frames in binary WebSocket messages @ws. Its documented HTTPS setup terminates TLS at a proxy. The in-server handshake accepts a client's requested protocol role. Read-only and ownership checks control operations once connected, while the implementation relies on a trusted deployment boundary for admission. Per-session user authorization remains a deployment limitation.

The C SDK uses `recv` with `MSG_PEEK` to inspect bounded chunks of the WebSocket HTTP upgrade response and polls if the socket would block. It scans for the HTTP header terminator across chunk boundaries, consumes only the HTTP response, and verifies the server accept value @ws. Any WebSocket bytes received alongside the response stay in the socket, so `poll` on the descriptor returned by `n2t_client_fd` still reports `POLLIN` after the upgrade. The C SDK reassembles fragments and requires exactly one n2t frame per binary message. The #repo("tests/test_client_sdk.c", [SDK regression test]) splits the terminator across writes, appends the first WebSocket fragment to the final write, and checks external readability before the peer sends the continuation. The fixed-size encrypted TCP handshake authenticates the reply before encrypted frames are sent. TCP connect and accept use `TCP_NODELAY`, the socket option for disabling Nagle's algorithm @tcp. Resolver and address selection can still delay setup.

SSH channel flow control can delay small messages sharing a channel with bulk traffic @ssh. On Linux, when a process descriptor is available, the SDK polls it for child exit during SSH cleanup and reaps through `waitpid` @pidfd. After sending SIGKILL it avoids an additional sleep. This affects close and failed setup cleanup. The transport tests include mocked SSH close and signal escalation.

The common #repo("libn2t/n2t_transport.c", [transport interface]) keeps framing independent of sockets and pipes. SSH reuses existing login policy at the cost of a subprocess and relay. The #repo("contrib/n2t-tsnet/main.go", [sidecar]) isolates the Go dependency. Browser access uses the #repo("gui/wasm/README.md", [WebSocket adapter and loader]) with the same n2t messages. Independent QUIC streams would require explicit ordering for commits spanning streams @quic. #repo("tests/test_crypto_ws.c", [Crypto and WebSocket tests]) and #repo("contrib/n2t-tsnet/main_test.go", [relay tests]) exercise the implemented adapters.

== Composition, GUI, and input

The native GUI displays a selected root and its embedded children in one SDL window. SDL3's main callbacks let the desktop and WASM viewers share the event-loop structure @sdl. The viewer composes parent-relative offsets, clipping rectangles, and stacking order. The server rejects cycles and hit-tests the visible tree front to back, translating pointer events into the targeted surface's coordinates. The server tracks focus per participant and pointer presence per surface attachment. It forwards permitted input to the surface owner. Concurrent edits are resolved by the application. The whiteboard negotiates `POINTER_SOURCE` to identify the viewer behind each routed event. It tracks each pen separately and cancels that pen when the viewer leaves.

A session attachment can replay its surface trees. Viewers can also attach to or detach from individual surfaces. Spectators and read-only viewers cannot inject controlling input, resize, or write the shared clipboard. The server supports an active-viewer viewport, componentwise minima across eligible viewers, and a fixed canvas. These policies trade reflow against unused space or clipping. The current GUI clips a fixed canvas to the available output area. Scaled, letterboxed presentation would require a corresponding inverse transform for pointer events.

Separate viewer windows can delegate workspace placement to the OS. An embedded tree shares layout across viewers and requires server-side hit-testing and event routing. SDL shares rendering and callback structure across native and browser builds. The GUI uses a local pixel-density transform, a configurable Gogh-derived palette, and dirty texture uploads from staged pixels. Physical HID transitions and repeats are separate from committed UTF-8 text, so shortcuts and text entry can coexist. The GUI gates clipboard synchronization on focus and acknowledges applied commits before presentation. Routing input to the owner supports arbitrary plugins and shared interaction. The C SDK now checks for incoming frames between outgoing writes. An incoming event can be delivered while bulk output is still queued. Sends still enqueue and copy, the caller drives I/O with step or flush, and bytes and descriptor markers retain their stream order. The SDK regression checks PONG delivery while descriptor and text messages are queued, then verifies descriptor-before-text order at the peer. Caller scheduling, server work and stream backpressure still contribute to latency. Mosh-style local echo requires terminal-specific prediction and correction @mosh. See the #repo("gui/n2t_gui_input.c", [event mapper]), #repo("gui/main.c", [GUI]), #repo("tests/test_gui.c", [GUI tests]), and #repo("tests/test_pubsub_sharing.c", [sharing tests]).

== Managed application lifecycle

The #repo("tools/cli/n2t.py", [Python CLI]) starts or contacts a #repo("tools/cli/n2t_manager.py", [separate supervisor]) through a private local Unix socket. The supervisor creates or reuses a server session, starts one app plugin with its numeric session ID, and tracks the process and viewer leases. The server continues to own surfaces, replay, and input routing. Users can list, attach, stop, and change persistence by session name or ID. Pinning can assign a new management name while the live server session retains its wire identity.

An explicit name pins a session by default. With the shipped defaults, unnamed local sessions are temporary except for Neovim and the whiteboard, and remote sessions are persistent. Launch flags override these defaults. Closing the last managed viewer ends a temporary app immediately. When the CLI observes a lost viewer, the last lease release starts a configurable grace period of 30 seconds by default. Reattachment cancels that deadline. Deliberate detach pins the affected sessions as their leases are released. A pinned app can survive all viewer exits while its supervisor, server, and producer continue to run. Persistence preserves a live process, so recovering its application state across host or server restarts would require an application-specific checkpoint.

With `--host`, the CLI sends management requests as JSON over SSH to the remote CLI, which uses its local supervisor and launches the plugin on that host. The local SDL viewer uses its own SSH display connection through `n2t-bridge`, as described above. This keeps viewing and process management independent and reuses SSH login policy for both. It requires the remote CLI, app binaries, and bridge. Starting a display connection and replaying its state add work when opening or switching a remote tab.

== Universal tabs and picker

The v0.2 native window takes over the tab workflow from the terminal-specific multiplexer. Each tab represents one named app session and the CLI coordinator holds a lease for each managed tab. Only the active session has a display connection from that window. Background apps continue to run and can still be viewed through other attachments. On a switch the GUI clears the previous session's surface and input state, opens a fresh display connection, and attaches to the selected session in the same SDL window. The server then replays retained state. This limits the window's display subscriptions to one app at the cost of connection setup and replay on each switch. Tabs show one session at a time, with embedded surfaces handled by composition within that session.

The #repo("tools/cli/n2t_tabs.py", [CLI coordinator]) owns tab membership and lifetime policy. The native GUI handles rendering, input, and #repo("gui/n2t_gui_leader.c", [leader shortcuts]) and exchanges tab actions and switch requests with the coordinator over an inherited Unix packet socket. A private window socket lets a child CLI hand a newly opened session to the same coordinator. Opening a session already present selects its tab. A different host or a read-only attachment uses a separate window. With the default Ctrl+Space leader, users can open a terminal tab, cycle or select tabs, open the picker, change the active session's persistence, or detach the group. The title marks the active tab, and the window draws a tab strip when it has room. Closing the window releases its leases. A confirmed stop ends the current app, and the window can switch to a remaining tab. On detach the coordinator can record tab order in private runtime state. Attaching again can restore the group from matching sessions that are still running and pinned. Tab control is local to the native client. The server and browser viewer continue to use session and surface messages.

The #repo("tools/cli/n2t_picker.py", [Tk picker]) opens from the bare CLI or the native leader. It offers searchable application and running-session views and a tree grouping sessions by app. Selecting a running session opens a spectator connection for a live preview, locally over Unix or remotely through the SSH bridge. With Pycairo installed, the preview renders draw commands, raster tiles, and embedded surfaces to a thumbnail. It sends frame acknowledgments, has read-only access, and holds no manager lease. This reuses the display protocol and keeps preview work out of SDL and the supervisor, at the cost of an extra connection and a separate thumbnail renderer.

== Plugin boundaries

- *Terminal and editor.* #repo("plugins/term/vt_backend.h", [The VT interface]) wraps the Zig-built Ghostty VT library pinned at `ebb2320` for the release. A PTY connects the plugin to the shell, while the plugin owns scrollback, cursor, selection, and clipboard integration. #repo("plugins/nvim/nvim_ui.c", [Neovim]) uses MessagePack RPC and `ext_linegrid` for a single grid. Session-scoped `cwd.changed` events connect producers through the #repo("server/n2t_pubsub.c", [broker]), avoiding direct coupling while requiring topic and payload agreement. See #repo("tests/test_vt_backend.c", [VT]) and #repo("tests/test_nvim.c", [editor tests]).
- *UI and composition.* #repo("plugins/imgui/n2t_ui.c", [The immediate-mode helper]) rebuilds commands from plugin-owned state and leaves retained visual output to the server. It avoids putting widget objects into the wire protocol. The #repo("plugins/layout/layout_tree.c", [layout tree]) manages split, tab, and floating placement. The #repo("plugins/picker/picker_core.c", [picker]) supplies fuzzy selection, reused by the #repo("plugins/launcher/main.c", [launcher]) for local process spawn or session action publication. Session actions require a consumer. See #repo("tests/test_ui.c", [UI]), #repo("tests/test_layout.c", [layout]), #repo("tests/test_picker.c", [picker]), and #repo("tests/test_launcher.c", [launcher tests]).
- *Pixel producers.* #repo("plugins/image/main.c", [Image]) uses tiles or SHM for pan and zoom. #repo("plugins/pdf/pdf_core.c", [PDF]) uses Poppler/Cairo and compares output tiles, with polling-based live reload in the plugin. #repo("plugins/web/web_core.c", [Web]) tracks CEF paint damage in tiles and forwards input to the off-screen browser. This reuses mature source renderers at the cost of extra native dependencies. #repo("plugins/files/main.c", [Files]) uses commands for navigation and pixels for image previews. See #repo("tests/test_image.c", [image]), #repo("tests/test_pdf.c", [PDF]), #repo("tests/test_files.c", [files]), and #repo("tests/smoke_web.py", [CEF smoke coverage]).
- *Structured producers.* #repo("plugins/monitor/monitor_core.c", [Monitor]) draws graphs from one Linux host per plugin. #repo("plugins/board/board_core.c", [Whiteboard]) keeps vector strokes and individual pen state at the owner. App-side state allows geometry to be replayed as commands while the server remains application-agnostic. See #repo("tests/test_monitor.c", [monitor]), #repo("tests/test_board.c", [whiteboard]), and #repo("tests/smoke_plugins.py", [live plugin coverage]).

== Stabilization and remaining limits

The roadmap records the following regressions and coverage.

- *Leader input and discovery (B1–B2).* The visible prefix state exposes receipt of the shortcut. The native viewer consumes leader commands before forwarding input to the app. Session discovery lives in the CLI picker.
- *Text state (B3–B4).* Changed-row submissions dropped earlier terminal output across commits. Terminal and Neovim now emit complete visible grids for changed views. Coverage includes retained rows, idle updates and reattach, and a live Neovim redraw that checks every cell in its fixture. This preserves replay at the cost of full-grid traffic.
- *Raster and shared input (B5–B6).* Bounded resize history lets the scene recognize stale tiles and SHM damage through the next commit after shrink. Per-viewer pointer sources keep overlapping whiteboard gestures independent, with cancellation on leave or loss of the routed target. Scene, server, and board tests cover resize races, interleaved drags, disconnect, and focus loss.

The checked-in bindings cover C, Python and Zig. The editor uses a single grid. Fixed-canvas letterboxing, durable sessions, per-session user authorization, and live tailnet verification remain open. The release evidence covers Linux, with X11 and nested Wayland terminal runs, separate browser and CEF paths, and an offline sidecar relay.

= Pre-stabilization Evaluation <historical>

The archived P7.2 trials predate the stabilization pass. The following tables and timings apply to the recorded binaries and fixtures. The current harness can exercise damage replay to an acknowledged raster viewer. The later two-leg benchmark in @path-evaluation uses a different workload and timing endpoint.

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

#let result-table(columns, alignment, header, cells) = table(
  columns: columns, align: alignment, stroke: none, inset: (x: 2.5pt, y: 3pt),
  fill: (_, y) => if y == 0 { luma(222) } else if calc.odd(y) { luma(245) },
  table.header(..header), ..cells,
)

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

= C SDK Evaluation <sdk-evaluation>

#include "sdk-results.typ"

= Compression After Damage Selection <codec-evaluation>

#include "codec-comparison.typ"

= Conclusion

n2t lets applications choose display representations per surface while viewers share a retained scene. In the archived P7.2 trials, structured text reduced viewer egress and compressed damage reduced producer ingress in their respective workloads. In the recorded two-leg C server comparison with both legs shaped, raw damage replay lowered raster input-to-commit p50 from #shaped-p50 and p95 from #shaped-p95 while preserving the reconstructed frames. The ACK requirement gives the server a known base for small updates, and full snapshots let viewers join or recover after skipped commits. For the remaining pixels, the archived page sample favors Zstd over gzip in both bytes and CPU. LZ4 trades more bytes for less CPU. The impact of adaptive viewer compression on input latency remains unmeasured. The local C SDK experiment covers WebSocket upgrade and input delivery with queued output. Sustained input, multiple viewers, and the effect of SSH cleanup on teardown time remain to be measured.
