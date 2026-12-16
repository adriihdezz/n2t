# The n2t product

This is the intended experience and the design that should guide new work. The [guide](guide.md) describes the software you can run today. In the full source tree the [migration plan](../ROADMAP.md#product-migration) tracks the work between the two. Command examples below describe the target interface. They do not promise that today's CLI accepts every example.

## What success looks like

A developer writes a music player in a language the n2t maintainers have never used. They install it in their user plugin directory. It appears in the same picker as Terminal, accepts a file through the same launch form as other apps, opens in a tab, advertises its shortcuts in the same help popup, and shows a live preview in Overview. They can pin it, rename its session, detach and return to it over SSH. They never patch n2t, link the SDL viewer or ask for an entry in a central application list.

A second developer writes a viewer for another platform. Once it can connect, render the desktop and forward input, it can use that music player, the same picker and the same shortcuts. Its author never implements a music player, a tab strip or a picker.

These two exercises are the main acceptance tests for n2t. A feature that works only because the CLI recognizes an application name or because the SDL viewer implements the interaction has more work left.

## One command, independent components

Users enter through `n2t`. The core executable contains the command interface and the server entry point. The same file can start independent processes with different lifetimes. Starting the server on a machine without a display, SDL, graphics drivers or desktop plugins must work. A headless host can serve a complete desktop to a remote viewer when the relevant server-side plugins are installed.

| User action | Expected result |
| --- | --- |
| `n2t server start` | Start the headless service. Report an already running instance without disturbing it. |
| `n2t gui` | Start the selected local viewer and connect it to the desktop service. |
| `n2t` | Open the default desktop experience. A normal installation starts in the picker and keeps the same window when an app opens. |
| `n2t music song.ogg` | Resolve the installed app on the target host and launch it with the requested file. |
| `n2t --host studio music song.ogg` | Use the catalog, file, configuration and app on studio. Display the result in the local viewer. |
| `n2t list` and `n2t attach work` | Inspect running sessions and reconnect by a permitted name or ID, independently of the current desktop layout. |

The default GUI ships separately as a replaceable viewer plugin. A user who installs a different viewer can keep the same command line and desktop. The server can outlive every viewer. Local use follows the same protocol as remote use, with local transport optimizations where available.

### What gets distributed

- **Core.** The command and headless server. A minimal installation can run the service, report status and explain which components are missing. It must not import a graphics toolkit just to parse a command.
- **Standard plugins.** A normal desktop distribution includes a viewer, the default desktop components and useful apps. Their dependencies belong with the components that need them. Omitting the browser must leave a usable terminal installation.
- **User plugins.** A separate user directory accepts additional apps and alternative implementations of standard components. Updating the standard distribution leaves these files and user preferences alone.
- **Developer tools.** Publish the protocol, example exchanges, bindings and conformance tests independently of the runtime. An SDK can make the protocol convenient. A developer can also implement it directly.

The unit of integration is a public interface. A bundled component and its replacement use the same operations, events and error paths. A package may eventually carry bundled plugins inside a larger artifact if they remain independently selectable, replaceable and optional. The first distribution should make those boundaries easy to see.

## Who does what

| Component | Responsibility | What it should never have to know |
| --- | --- | --- |
| CLI | Select the host, request service operations, resolve installed commands and present results | Which file formats a new app opens or which arguments a particular editor supports |
| Server | Own connections, identities, sessions, desktop state, input routing, composition and delivery | What a click on Play means or how to draw the music player's controls |
| Desktop plugins on the server host | Provide the tab manager, picker, Overview, shortcut handling, help, confirmations and other replaceable interactions | Which viewer toolkit is connected or how an application stores its data |
| Application | Handle its events, own its state and draw into the space it is given | The viewer platform, physical window position or whether an SSH link is involved |
| Viewer | Create a native output, report its geometry, capture input, render received updates and acknowledge presentation work | The installed app list, desktop shortcuts, session grouping or app-specific behavior |

The server has the authoritative view of each desktop and applies changes consistently. Desktop plugins request changes through public operations and supply the drawings for their own UI. For example, a tab manager can ask to show a session in a rectangle. The server checks that the session is available to this desktop, applies the placement and routes subsequent input to the correct surface. The exact division of layout and focus policy between the server and a replacement window manager remains open. Replacing the default tab experience must be possible without changing the viewer.

A user can replace one component at a time. A replacement picker should be able to launch an app into the existing tab manager. A replacement Overview should be able to display available sessions and request focus without implementing session persistence. These components need independent interfaces even if a distribution starts several together.

## The path of one interaction

Consider a click on Play while another person is looking at the same music player.

1. The viewer reports an input event associated with its connection and output. It supplies coordinates, button state and relevant device information. It has no application hit boxes.
2. The server resolves the viewer's desktop, visible layers, clipping, focus and pointer capture. It maps the event into the receiving surface's coordinates. If a picker covers the player, the picker receives the click.
3. The app receives the event in its own coordinate system. It decides that the user clicked Play, starts playback and updates its controls. An app can use a widget library or implement the interaction itself.
4. The app submits drawing operations or changed raster regions and commits the update. The server retains a coherent version of the surface.
5. The server composes each affected desktop independently. One viewer might see a full-size player, another a small Overview preview and a third no visible change at all.
6. Each viewer renders the updates it received. The same app state is visible wherever that session is shown. Desktop focus, picker queries and private overlays stay with their respective viewers.

The example describes input and graphics. Audio transport is a separate question.

### Composition and rendering

The server decides what is visible, where it appears, which parts are clipped and how surfaces overlap. The viewer can execute drawing commands on its GPU. Server composition does not require the server to rasterize every frame or send a full-screen image after each keypress.

Preserve the existing strengths of the [drawing API](../libn2t/n2t_draw.h). Text, cell grids and geometry should stay compact. Images, PDFs and browser content can update damaged pixel regions. Use local shared memory where supported and negotiated wire representations elsewhere. A viewer must be able to draw a new app using existing drawing primitives without an app-specific renderer.

A new connection needs a consistent initial frame. A slow viewer must be able to catch up without blocking another viewer or exposing partially committed content. Bounds, scale, clipping and input transformations must agree at fractional display scales. The server can use viewer-reported font and output metrics while the viewer handles native text input, glyph rendering and physical display scaling.

### Input and commands

The viewer forwards key transitions, text composition and committed text, pointer events, wheel input, focus changes and size changes. Physical keys and text are distinct. Typing an accented letter, pasting text or pressing a shortcut must not produce duplicate characters. Local device integration such as clipboard access remains subject to local user controls.

The server routes events in the context of the viewer's desktop. An active modal receives input before the covered app. Desktop bindings apply in their declared contexts. The focused app receives ordinary input and interprets its own commands. A consumed binding must also consume the corresponding text and repeat events. Losing focus cancels an incomplete leader sequence. The terminal must never see a stray character from opening help.

The default desktop provides a configurable leader and **Leader+?**. Help combines commands from the desktop, active component and focused app. Each command needs a stable identity, a human-readable description, its applicable context and its default bindings. The active binding is what help displays. A disabled command disappears from the relevant shortcut list. A conflict should identify both commands and the affected context. A search box must accept letters that navigate the surrounding list.

Apps can advertise commands that only exist in a particular mode. For example, a player can expose Pause while playing and Play while paused. A terminal can expose its own paste command without claiming to know the shortcuts of every program running inside it. Lua configuration can remap declared commands without editing a plugin or recompiling the core. Apps may be written in any language.

## Installing and developing a plugin

### Discovery

A standard plugin directory and a user plugin directory are the two starting points. The host that runs a component discovers it. The server host advertises apps and desktop components. The local machine discovers its viewers. A remote app never needs a local copy for its name, help, launch form or preview to appear.

Prefer a single executable that can describe itself through a documented, versioned interface. A separate manifest is an option if a platform, runtime cost or trust decision makes executable discovery unsuitable. Exact directory paths, file naming and metadata encoding are implementation decisions. Users should be able to inspect which component was selected and where it came from.

Discovery must have predictable behavior.

- Installing an app and refreshing the catalog makes it available in the CLI and picker together. Removing it removes new launch choices. A previously launched process remains addressable by its session identity while it runs.
- A missing optional plugin leaves other apps usable. A missing default role gives an actionable explanation and a way to choose a replacement. A server with no viewer installed must still work.
- Two plugins claiming the same name must not win by filesystem enumeration order. Make conflicts visible and support deliberate user overrides. Reserve the core management commands.
- A slow, broken or incompatible plugin must not freeze startup or hide healthy plugins. Discovering metadata must not open a window or start a normal app session. Executing a descriptor runs code, so establish which locations and plugins the user trusts before probing them.
- Remote metadata describes remote actions. A local viewer should never execute a command supplied in a remote app description.

### What an independent author needs

The public contract should answer the following questions without requiring a checkout of the CLI, server or viewer.

| Stage | What the developer needs to know |
| --- | --- |
| Describe | How to declare an ID, version, roles, display name, launch arguments, defaults, help, commands and required capabilities |
| Launch | How to receive the selected host context, working directory, arguments, configuration and connection information, and report a useful launch failure |
| Connect | How to negotiate protocol support, establish the intended session and identify the correct launch |
| Draw | How to obtain available space and scale, create a surface, send text, geometry or pixels, commit a frame and handle backpressure |
| Interact | How to receive focus, resize, key, text, pointer and scroll events, expose commands and publish state changes |
| Cooperate | How to discover supported services, request an operation, subscribe to an event and handle a missing or restarted provider |
| Exit | How to close a surface, distinguish viewer detachment from app shutdown, and release resources without affecting unrelated sessions |

For example, the music player declares an optional file argument. The CLI uses it for usage text and argument validation. The picker offers an appropriate field and resolves paths on the host running the app. Launching with no file can open an empty library. A missing file produces an error in the user's current workflow. Neither the CLI nor the viewer contains a branch for music players.

A new app should need only the parts of the protocol relevant to it. A simple counter needs a surface, drawing and input. A custom desktop manager needs additional operations for listing sessions, arranging views and requesting focus. Supporting either must not require private tab packets, a particular parent process, a C ABI or knowledge of another plugin's memory layout.

### Compatibility

Keep the [schema](../protocol/n2t.json), [generator](../tools/n2t-gen), bindings and [wire specification](rfc/n2t-protocol.typ) aligned. Identify which features are required, which are optional and what to do when a peer lacks one. An older drawing client should still be able to present a surface when it does not advertise application metadata. An unsupported desktop operation should fail explicitly without disrupting an existing session.

Publish runnable examples for an app, a desktop component and a viewer. At least one example should be built outside the source tree in another language using only the public materials. Test it against an installed release. This is how we find undocumented requirements that an in-tree example can accidentally satisfy.

## The desktop people use every day

### Desktops, sessions and tabs

A **desktop** is the workspace presented to one viewer, with its own focus, visible apps, layout, overlays and interaction state. The server maintains it on the host the user connects to. A **session** identifies a running app and its surfaces. A **tab** is one way a desktop presents a session. A **preview** is a view of already committed content.

These distinctions matter when a user opens the same terminal in two desktops. Both people can see the shell output. Typing in the shared terminal can change that output for both. Opening Overview, searching for a folder, selecting a different tab or changing the order of tabs on one desktop must leave the other desktop alone. A read-only viewer must not acquire write access through a shortcut, preview, reconnect or substitute desktop component.

A session can appear at different sizes. The server applies the negotiated resize policy for the session and maps pointer positions consistently. An Overview preview must never resize a terminal, take keyboard focus, increment the count of interactive viewers or keep a temporary app alive by accident.

A session name is a label people can change. A launch identity distinguishes a running instance from a later process with the same name or numeric ID. Delayed actions, saved groups and reconnect attempts must check that identity. Renaming a session keeps its process, current work and pin state. Folder names keep dots. User-supplied names can contain slashes without being interpreted as filesystem paths.

### The standard experience

The default desktop should preserve the useful behavior of today's [tabs and picker](guide.md#tabs-and-picker) while moving its implementation out of the viewer.

- Start with a searchable list of installed apps and accessible sessions. Open a choice in the same window. A failed launch leaves the user able to correct it or choose something else.
- Open All, Running, Folders or Overview without destroying the active session. Esc restores the previous context. Search, text fields and prompts support Unicode editing and paste.
- Show a tab strip and a visible persistence marker. Use a shape as well as color. Preserve tab order, session identity and the selected app while editing another tab.
- Show live previews in grouped rows. Keep the selected card centered, show neighbors where available and update only the visible previews. A missing preview must still leave a selectable entry.
- Let users move tabs between groups, rename, pin, detach or request a stop. A single-tab detach keeps the app running. Stopping a session affects everyone using it, so show the target and default to cancellation.
- Provide the current keyboard workflow as defaults. In Overview, hjkl moves focus, Shift+hjkl moves the selected tab, g/G jumps within a row, r renames, p toggles persistence, d detaches and x asks to stop. Leader+Shift+d detaches the active tab and Leader+d detaches the window. A replacement component may choose other interactions.

The user should be able to install a different Overview that presents exactly the same permitted sessions as a list. A person using that desktop from a different viewer should immediately see the chosen Overview. A person using a separate desktop should retain their own selection and search state.

### Persistence and recovery

Keep four operations distinct throughout the migration.

| Event | Behavior to preserve while evaluating the final policy |
| --- | --- |
| Close one view | Release that view. Preserve other viewers and pinned apps. Today a temporary app stops on its last normal close. |
| Detach | Keep the intended app or group running. Confirm persistence before releasing the affected views. Leave other tabs alone on single-tab detach. |
| Lose a connection | Treat the loss separately from a requested close. Preserve the opportunity to reconnect under the applicable lease and timeout rules. Discard stale input and verify the original launch and access mode. |
| Stop a session | End that specific running instance after confirmation. Remove stale references and inform affected desktops. Do not silently relaunch it through continuation history. |

**The permanent behavior after the last normal close is undecided.** Keep the [current policy](guide.md#persistence-and-ssh) as a regression baseline while using n2t daily. Record cases where people lose work, unexpectedly leave processes running, or want an entire desktop restored. Decide separately what should happen to temporary apps, desktop layout and continuation history. Reattaching to a live process, relaunching a command and restoring state after a reboot are different promises.

## Remote use and collaboration

The destination host provides the desktop, plugins, applications, mappings, user configuration and session state. The local computer supplies the viewer, physical input and output, and the connection to the destination. Establishing an SSH connection can require local interaction before a remote desktop exists. Once connected, desktop interactions follow the same path as a local connection.

For example, a laptop has a terminal and a viewer. The studio machine has a graphics app, a custom picker and a different leader. Connecting to studio shows its picker, its shortcuts and its available apps. Selecting a file uses studio's filesystem. The laptop does not need the graphics app, the picker implementation or a matching Lua profile. Mounting a local folder or transferring a local file would require a distinct, explicit feature.

Multiple viewers can connect to the same host. Each gets an independent desktop by default. Sharing an app grants access to that app according to the sharing policy. It must not reveal another viewer's private Overview, other sessions, help popup, pending confirmation or typed search.

**Follow mode is a possible future feature.** A demo attendee might choose to follow a presenter's tab switches. Before implementing it, decide what becomes visible, whether input is allowed, how the presenter consents, and how the attendee returns to their own desktop. Ordinary attachment must remain independent.

### Responsiveness and failures

Moving the picker and shortcuts to the destination will add a server round trip to interactions currently handled in the viewer. Measure opening help, typing into search, switching tabs and submitting app input under local and delayed connections. Track time to the first useful frame, tail latency, bytes sent and server cost per viewer. Compare with the [existing measurements](../tools/bench/native/README.md) using the same workload. Optimize delivery and reuse of retained content while keeping desktop behavior on the server host.

A disconnected viewer can show a generic connection status. It must not invent a successful tab switch, replay old keystrokes or apply an action to a replacement process. A failed picker should be restartable without killing the user's shell. Failure of an optional app must leave other sessions and desktop controls usable. Diagnostics should identify the failing component, host and operation.

## Decisions still to make

| Question | How to decide |
| --- | --- |
| What survives the last normal close? | Daily-drive local and SSH desktops. Compare explicit detach, viewer close, loss and continuation before changing defaults. |
| Where does window management policy live? | Prototype a second layout provider. Identify which focus and placement decisions it needs to replace while the server maintains a consistent scene. |
| Which components may inspect or control other sessions? | Specify access for ordinary apps, desktop components, spectators and administrators before exposing new management operations. Decide how users grant and revoke those capabilities. |
| How should executable discovery work? | Compare a single executable that reports metadata with a sidecar manifest. Test startup cost, trust, platform support, failure isolation and user installation effort. Prefer one file when practical. |
| Should there be a follow mode? | Try presenting an independent shared app first. Define consent and privacy boundaries if sharing the whole desktop would add value. |

## How to review a proposed feature

1. Can an independent developer implement the feature using the published interfaces? If something is missing, describe the smallest operation another app could also use.
2. Can a different viewer display and interact with it without a feature-specific change?
3. Does it use the destination host's configuration, catalog and filesystem over SSH?
4. Can one person use it without changing another person's private desktop?
5. What happens when the component is absent, crashes, is replaced, or meets an older peer?
6. Can we demonstrate the behavior with a component outside this repository and measure the cost on a real connection?

The project is ready for independent plugin development when an external author can answer these questions from the published documentation and tests alone.
