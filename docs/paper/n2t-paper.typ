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

The record follows the #repo("ROADMAP.md", [roadmap]) through v0.2, including stabilization, raster damage replay, C SDK changes, and management of application sessions. The source tree has since added a native picker, a Tree tab, in-window stop confirmation, browser address defaults, changes to browser scrolling and a Foot profile. Keep the source archive layout when following local links from `docs/paper/n2t-paper.pdf`. The #repo("docs/rfc/n2t-protocol.pdf", [protocol draft]) specifies wire behavior. @historical reports the earlier performance evidence. @path-evaluation measures raster replay with both legs shaped, @sdk-evaluation examines local C SDK work, and @codec-evaluation compares lossless encodings for the remaining pixel bytes. These measurements predate the v0.2 supervisor, picker, and native tabs.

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

The #repo("server/n2t_server.c", [server]) multiplexes nonblocking peers in a single `poll` loop and attempts output after dispatch, including output generated for another peer. Each commit scans clients for attachments and encodes delivery against each peer's payload limit. Per-surface ACKs advertise frame credit, capped by a 64-entry sent window. A 1 MiB output high-water mark pauses replay between tiles and a separate 128 MiB cap per output buffer limits queued output. Behind a stalled view the server can skip intermediate commits and deliver the latest snapshot. Paused viewers of the same replaced raster share a reference to the immutable image. This preserves tile and commit coherence while retaining old pixels until the corresponding replays finish. Independent queues let viewers progress at different rates. Fan-out still consumes per-viewer serialization and shares server CPU. #repo("tests/test_server.c", [Server integration tests]) cover replay, credit, and ACK validation.

An interactive update follows viewer → server → producer for input and producer → server → viewer for display. Each leg contributes propagation, serialization, and queueing. Damage and compression can reduce producer ingress. The saved server baseline replayed full raw rasters, so even a small edit incurred a surface-sized transfer from the server to each viewer. The scene records the preceding commit as the raster base and tracks both the bounds of all tile and SHM writes and a cover of up to eight rectangles. The server considers damage only when the viewer has ACKed the exact base and has no outstanding commits. Deferred delivery uses the overall damage bounds when this condition holds. Joins, stale or missing ACKs, skipped updates, and invalidated bases such as after a resize use a full snapshot. For eligible immediate updates the server compares the sparse cover with one bounding box using raw bytes including headers at the viewer’s tile limit. It merges nearby rectangles when this adds no bytes and uses multiple regions only for a strict saving. The scene still retains a full raster.

RFB similarly sends changed rectangles against a valid framebuffer, with refresh requests controlling delivery @rfb. n2t uses its existing per-attachment ACK and credit to establish a safe base for server push. THINC and the earlier remote display studies motivate prompt delivery and limiting bulk traffic in the shared stream @thinc @yang-display. n2t preserves stream order, so queued tiles can still precede interactive messages. @path-evaluation measures both legs with a single viewer. The server tests exercise snapshot recovery after credit exhaustion and verify that a paused replay retains the correct pixels when a later commit replaces the raster.

== Wire protocol and handshake

The version 1.0 frame uses a 12-byte little-endian header with a 32-bit payload length, 16-bit opcode and flags fields, and a 32-bit target ID. Version and capability negotiation begins with `HELLO` and `HELLO_ACK`. Peers match the major version, select the lower minor version, and intersect capability masks. They exchange payload limits through `CAPABILITIES` and use the smaller limit, with a protocol ceiling of 16 MiB. Session and surface messages address server-assigned IDs. Explicit lengths let readers validate the payload and walk commands without relying on aligned C struct casts.

The #repo("protocol/n2t.json", [schema]) and #repo("tools/n2t-gen", [generator]) drive the checked-in C, Lua and Zig codecs. Direct binary fields allow borrowed receive slices with buffer-scoped lifetimes. A general-purpose serializer would provide an existing tooling ecosystem. The explicit frame instead keeps codecs independent of a serialization runtime and makes the project responsible for compatibility, dispatch rules, and validation. The #repo("libn2t/n2t_frame.c", [framer]) handles partial I/O, and the draw iterator validates nested clips. #repo("tests/test_protocol.c", [Codec]) and #repo("tests/test_framing.c", [framing]) tests cover wire formats, lengths, and invalid commands.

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

Separate viewer windows can delegate workspace placement to the OS. An embedded tree shares layout across viewers and requires server-side hit-testing and event routing. SDL shares rendering and callback structure across native and browser builds. The GUI uses a local pixel-density transform, a configurable Gogh-derived palette, and dirty texture uploads from staged pixels. Physical HID transitions and repeats are separate from committed UTF-8 text, so shortcuts and text entry can coexist. The GUI gates clipboard synchronization on focus and acknowledges applied commits before presentation. Routing input to the owner supports arbitrary plugins and shared interaction. Mosh-style local echo requires terminal-specific prediction and correction @mosh. See the #repo("gui/n2t_gui_input.c", [event mapper]), #repo("gui/main.c", [GUI]), #repo("tests/test_gui.c", [GUI tests]), and #repo("tests/test_pubsub_sharing.c", [sharing tests]).

== Input and connection decisions

*Keyboard identity.* The SDL viewer sends bare scancodes. The terminal also accepts page 7 in the upper half of the 32-bit usage. Enter (`0x28` or `0x70028`) reaches the same #repo("plugins/term/vt_backend.c", [key lookup]). Masking every page would turn unrelated controls into shortcuts. Text commits cannot recover missing control keys. The #repo("tests/test_vt_backend.c", [encoder tests]) check Enter, application cursor mode and page 9 rejection. The #repo("tests/test_term.c", [PTY test]) exercises page-qualified Ctrl+C through press, repeat and release. The #link("review-bs1.typ")[keyboard review] compared synthetic encodings, leaving desktop shortcut delivery (B1) open.

*Address fallback.* After synchronous resolution the native SDK gives TCP dialing ten seconds, separate from protocol setup. Refusals advance immediately. After 250 ms of silence a second socket can try the other family or another address of the same family. With both slots active, the oldest eligible attempt can yield after two seconds if its family has a successor and the scheduled replacement leaves at least 250 ms. This protects a family's last chance but can discard a slow success. Only the winner continues. The lower-level asynchronous connect keeps its descriptor on deferred failure. #repo("tests/test_client_sdk.c", [Wrapped socket tests]) simulate refusals, stalls and deadlines. The #link("review-bs3.typ")[transport review] uses controlled readiness, so these checks establish selection order without predicting Internet setup times.

*Duplex progress.* Draining output first delays keys. Always returning input first can starve replies. C SDK `step` offers up to 16 KiB of frame bytes per write with active input and 128 KiB after a would-block read, then probes again on progress. It can group eight short reads before a bulk write and gives complete frames a write opportunity even under continuous input. Explicit flush and the final half-close write follow separate rules. SDK tests inject input just after an empty probe, fragment pipe reads, block writes and check descriptor ordering. These limits bound individual attempts. The caller still drives I/O.

== Managed application lifecycle

The #repo("tools/cli/native/command.cpp", [native CLI]) starts or contacts a #repo("tools/cli/native/manager.cpp", [separate supervisor]) through a private local Unix socket. The supervisor creates or reuses a server session, starts one app plugin with its numeric session ID, and tracks the process and viewer leases. The server continues to own surfaces, replay, and input routing. Users can list, attach, stop, and change persistence by session name or ID. Pinning can assign a new management name while the live server session retains its wire identity.

An explicit name pins a session by default. With the shipped defaults, unnamed local sessions are temporary except for Neovim and the whiteboard, and remote sessions are persistent. Launch flags override these defaults. Closing the last managed viewer ends a temporary app immediately. When the CLI observes a lost viewer, the last lease release starts a configurable grace period of 30 seconds by default. Reattachment cancels that deadline. Deliberate detach pins the affected sessions as their leases are released. A pinned app can survive all viewer exits while its supervisor, server, and producer continue to run. Persistence preserves a live process, so recovering its application state across host or server restarts would require an application-specific checkpoint.

With `--host`, the CLI sends management requests as JSON over SSH to the remote CLI, which uses its local supervisor and launches the plugin on that host. The local SDL viewer uses its own SSH display connection through `n2t-bridge`, as described above. This keeps viewing and process management independent and reuses SSH login policy for both. It requires the remote CLI, app binaries, and bridge. Starting a display connection and replaying its state add work when opening or switching a remote tab.

== Universal tabs and picker

The v0.2 native window takes over the tab workflow from the terminal-specific multiplexer. Each tab represents one named app session and the CLI coordinator holds a lease for each managed tab. Only the active session has a display connection from that window. Background apps continue to run and can still be viewed through other attachments. On a switch the GUI clears the previous session's surface and input state, opens a fresh display connection, and attaches to the selected session in the same SDL window. The server then replays retained state. This limits the window's display subscriptions to one app at the cost of connection setup and replay on each switch. Tabs show one session at a time, with embedded surfaces handled by composition within that session.

The #repo("tools/cli/native/tabs.cpp", [CLI coordinator]) owns tab membership and lifetime policy. The native GUI handles rendering, input, and #repo("gui/n2t_gui_leader.c", [leader shortcuts]) and exchanges tab actions and switch requests with the coordinator over an inherited Unix packet socket. A private window socket lets a child CLI hand a newly opened session to the same coordinator. Opening a session already present selects its tab. A different host or a read-only attachment uses a separate window. With the default Ctrl+Space leader, users can open a terminal tab, cycle or select tabs, open the picker, change the active session's persistence, or detach the group. When space permits, the window draws a tab strip. The active tab has a highlighted background. Removing brackets keeps the label width constant as the selection moves. Closing the window releases its leases. A confirmed stop ends the current app, and the window can switch to a remaining tab. On detach the coordinator can record tab order in private runtime state. Attaching again can restore the group from matching sessions that are still running and pinned. Tab control is local to the native client. The server and browser viewer continue to use session and surface messages.

Waiting for a system confirmation dialog used to block the SDL callback that handled the stop shortcut. The viewer now draws the confirmation over the active tab and returns to the event loop. It can process window events and incoming frames while the user decides. Cancel is the default. The #repo("tools/cli/native/tabs.cpp", [coordinator]) compares the requested session’s wire name with the active one before acting, rejecting delayed requests for a different wire name.

== Native picker after v0.2

The #repo("ROADMAP.md#v02-release-checklist", [frozen v0.2 archive]) shipped a Tk picker with an optional Pycairo thumbnail renderer. The current picker reuses the viewer's SDL3 stack. A preview must interpret the same drawing commands, raster tiles and embedded surfaces as a full viewer. Sharing that implementation removes a second place to maintain composition semantics and drops the Tk and Pycairo dependencies. The picker now requires a native executable alongside the native CLI.

For the standalone picker, the #repo("tools/cli/native/picker.cpp", [coordinator]) calls the #repo("tools/cli/native/command.cpp", [CLI dispatcher]) in process for `list`, launch, attach, toggle and stop. No local action recursively starts another CLI process. Remote management still uses SSH. The coordinator validates IDs, groups sessions in Tree, supplies application forms in All and Running, then pipes NUL-delimited fields to the native picker and validates the returned action and key. F5 refreshes the snapshot and reopens the picker.

The #repo("tools/cli/native/manager.cpp", [local RPC client and supervisor]) share a C++17 executable. The client sends one JSON request per connection. For a managed local viewer, the supervisor also watches the connection for an unexpected exit. A tab transfer passes the open descriptor to the receiving coordinator. A hidden tab keeps its lease even when the launching process returns.

Commands and picker actions share launch validation, SSH policy and tab management. The CLI invokes Lua for a trusted configuration file when present. The standalone picker still incurs process startup and pipe I/O costs.

The #repo("plugins/picker/window.c", [C window]) handles SDL events and passes labels with their aliases to the #repo("plugins/picker/picker_core.c", [shared picker core]). The core uses #repo("thirdparty/fstr.h", [fstr]) to filter and rank fuzzy matches and maps hits back to row indices. The window builds an n2t draw list locally for the #repo("gui/n2t_gui_render.c", [viewer renderer]). Neither keystrokes nor picker drawing require a server round trip.

After SDL initializes video, All and Running set the overridable hints `SDL_RENDER_DRIVER=software` and `SDL_FRAMEBUFFER_ACCELERATION=0` only if SDL selected X11. A software renderer can still use an accelerated window surface. On Wayland, disabling acceleration can leave the window without framebuffer support. Tree keeps SDL defaults for previews.

In five randomized rounds after warmup under Xvfb (X11, software GL), the standalone All picker with fixed application rows mapped in a median 251 ms at SDL defaults and 40 ms with both hints. Median RSS 450 ms after mapping fell from 106 to 14 MiB. Either hint alone left RSS near 106 MiB. These noisy spawn-to-`MapNotify` samples exclude discovery and Python. They measure neither first paint nor final CLI latency and may differ on hardware GPUs.

== Tree preview lifetime

All and Running show compact lists. Tree receives only existing sessions, grouped by the current window, saved tab groups and remaining sessions. The picker preserves tab order when filtering. A collapsed group keeps keyboard focus and clears the preview so Enter cannot attach to a hidden session. The leader followed by S opens Tree in the current SDL window. Choosing a session selects its existing tab or adds one. The coordinator retains the app leases and sends the grouped list over the tab socket. Tree itself needs no managed session. The standalone `n2t picker --tree` command still creates its own window.

Only Tree opens a #repo("plugins/picker/preview.c", [live preview]). After a session stays selected for 150 ms, a worker connects over a local Unix socket or uses the #repo("libn2t/n2t_client.c", [C SDK]) to run `n2t-bridge` over SSH and request remote replay. The worker negotiates spectator access. The SDL thread then attaches read-only, processes up to 128 messages per step and acknowledges committed frames. The preview holds no manager lease and sends neither application input nor resize events.

Changing selection clears the scene and requests cancellation. The worker handles the blocking handshake and client destruction, including waiting for the #repo("libn2t/n2t_transport.c", [SSH transport]) to reap its child. The picker joins the old worker before starting another and joins any remaining worker on exit. This bounds concurrent previews to one per picker, but slow cleanup can delay the next preview or window closure.

For live previews, Tree uses the #repo("gui/n2t_gui_render.c", [viewer’s regular and bold fonts]) and the producer’s cell geometry. It caches glyphs across selections and scales a native-size texture of the first configured surface and its children. Search edits can reuse that texture. This adds no wire traffic, though changed frames still require full-size rendering. Roots above 16,384 pixels per axis or 24 million pixels total are rejected. The #repo("tests/native/picker.cpp", [pixel test]) compares a half-size preview with a scaled viewer capture. Archived timings predate this change.

== A shared text grid

The terminal originally used 10 × 20 pixel cells while Neovim and the immediate-mode toolkit defaulted to 8 × 16. Some controls estimated the font size from row height. The viewer also selected a face by application, so changing tabs could change the strip itself. A font’s pixel size and its line height are distinct. At 29 px, the configured Iosevka NFM face needs a 37 px row.

The #repo("plugins/imgui/n2t_grid.h", [shared grid]) converts rows and columns to surface coordinates and emits ordinary fills and text runs. A zero run size selects the viewer’s font size. The native renderer fits these glyphs to the same cells as terminal text. Terminal and Neovim retain their cell commands for per-cell styling. The viewer can reuse cached glyphs across controls. The grid leaves document pixels, browser painting and freehand strokes in their own coordinates.

The #repo("tools/cli/native/command.cpp", [CLI]) reads the terminal profile for each new window, including All and Running. This adds configuration work before the first list appears when a Lua profile exists. The manager passes geometry at launch, including over SSH. A remote producer needs the cell dimensions to place controls and interpret input. The viewer loads font files locally. Reattaching with different settings can leave an existing producer on its old grid. The historical picker timings above predate this change.

In an Xvfb check with SDL software rendering, a repeated lowercase m in terminal output, a Neovim buffer and the tab labels used the same cached glyph texture across a switch. The default face on this host was Adwaita Mono at 16 px with 10 × 20 cells. With the local profile, the same check gave Iosevka NFM at 29 px with 15 × 37 cells. The picker windows used the corresponding face and spacing. Both Tree views reused the preview texture during search. These checks cover rendering and cache reuse. They give no estimate of hardware presentation latency.

== Plugin boundaries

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

- *Leader input and discovery (B1–B2).* The prefix leaves the title and tab strip unchanged while the viewer waits up to three seconds for a command. The native viewer consumes leader commands before forwarding input to the app. The CLI supplies the session list for both the standalone picker and the Tree tab.
- *Text state (B3–B4).* Changed-row submissions dropped earlier terminal output across commits. Terminal and Neovim now emit complete visible grids for changed views. Coverage includes retained rows, idle updates and reattach, and a live Neovim redraw that checks every cell in its fixture. This preserves replay at the cost of full-grid traffic.
- *Raster and shared input (B5–B6).* Bounded resize history lets the scene recognize stale tiles and SHM damage through the next commit after shrink. Per-viewer pointer sources keep overlapping whiteboard gestures independent, with cancellation on leave or loss of the routed target. Scene, server, and board tests cover resize races, interleaved drags, disconnect, and focus loss.

*Nested Wayland.* The #repo("plugins/picker/window.c", [picker]) passes dialog results to the SDL event loop. Initializing the full user event gives cancellation a null path and prevents an invalid free. On Qt Wayland under Xvfb, the GTK portal and Zenity returned the selected file and folder paths and left the form editable on cancellation. The #repo("tests/native/tabs.cpp", [tab suite]) also checked Foot selection colors and opening a tab with right Ctrl+Space followed by `c`. On Hyprland 0.57.2 under headless labwc at scale 1, the #repo("tests/test_hyprland_headless.sh", [focused window test]) measured 15 × 37 pixel cells and opened a tab without a keyboard leave event. Separate checks covered both Ctrl keys, all 16 palette entries, selection, the block cursor and pointer visibility. Physical input on the original desktop remains unverified.

*Packet loss.* A separate #repo("tests/native/network_loss.sh", [Linux loopback test]) ran TCP raster replay in fresh network namespaces. With netem configured for 1% loss, three runs recorded 493, 483 and 552 packet drops. Controls recorded zero drops. TCP retransmissions occurred in both conditions. In each run, both raw and Zstd viewers completed three rounds of tiny, noisy and full-frame updates. Reconstructed pixels, application byte counts and tile counts matched the reference throughout. This checks replay integrity while TCP remains connected. WAN latency and recovery from WAN outages remain unmeasured.

*Managed SSH recovery.* The display bridge and the lease release use separate SSH commands. In the #repo("tests/native/ssh_cli.cpp", [local OpenSSH fixture]), interrupting the spectator bridge while blocking the release left two leases for one visible window. The CLI now keeps the lost token in private runtime storage. On the next non-release request to the same host it retries the release. The supervisor ignores tokens it has already removed. The count fell to one and the writer updated the terminal. Interrupting the writer bridge reduced the count to zero. Explicit reattachment restored the updated frame with the same launch identity. Cleanup depends on the client retaining the token and reaching the supervisor again.

*Sidecar reconnect.* In a loopback-only namespace the #repo("contrib/n2t-tsnet/tailnet_test.go", [two-node test]) used temporary tsnet identities and local control and DERP servers. The native server allowed one client. After a half-close and EOF, a second connection received a new client ID. Both connections negotiated capabilities and exchanged ping and pong. This verifies slot reuse. Production login, access rules and raster replay over tsnet remain untested.

The checked-in bindings cover C, Lua and Zig. The editor uses a single grid. Fixed-canvas letterboxing, durable sessions, per-session user authorization, and live tailnet verification remain open. The release evidence covers Linux, with X11 and nested Wayland terminal runs, separate browser and CEF paths, and an offline sidecar relay.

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

= Conclusion

n2t lets applications choose display representations per surface while viewers share a retained scene. In the archived P7.2 trials, structured text reduced viewer egress and compressed damage reduced producer ingress in their respective workloads. In the recorded two-leg C server comparison with both legs shaped, raw damage replay lowered raster input-to-commit p50 from #shaped-p50 and p95 from #shaped-p95 while preserving the reconstructed frames. The ACK requirement gives the server a known base for small updates, and full snapshots let viewers join or recover after skipped commits. For the remaining pixels, the archived page sample favors Zstd over gzip in both bytes and CPU. LZ4 trades more bytes for less CPU. The synthetic key delays warrant a controlled comparison with viewer decoding isolated from input timing and current scheduling. The local C SDK experiment covers WebSocket upgrade and input delivery with queued output. Deployment measurements under sustained multi-viewer load remain open.
