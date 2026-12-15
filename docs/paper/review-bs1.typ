#set page(paper: "a4", margin: 22mm)
#set text(size: 11pt)
= Keyboard input and redundant mux frames

This historical review records the commands used at the time. For the current terminal checks, run `make smoke-terminal smoke-terminal-wayland`.

The mux formerly marked the surface dirty on every decoded input event.
Each repaint rebuilds the status bar and all visible terminal grids. An
ordinary key press, its layout text and its release could therefore send
three complete snapshots before the shell produced any output. The same
work occurred when mux deliberately discarded the text paired with a
shortcut.

== Decision

Track the need for a repaint where mux consumes keyboard events. Entering
prefix mode requests the banner immediately. A command requests another
frame, including an unbound command that clears the banner. Modal controls
such as the tree and folder picker conservatively request frames even when
a particular key has no effect. Each event can set the pending flag and
none can clear an earlier request in the same batch.

Keys forwarded to the terminal still reach its encoder, including releases.
Writing input to the PTY leaves the displayed grid unchanged. Reading back
echo or application output through `n2t_mux_poll` requests the redraw.
This preserves the existing public entry points and wire format. A future
local echo or other visual effect in the input path would need to request
a frame explicitly.

== Controlled replay

A local C harness called the plugin's `dispatch` with encoded protocol
messages. It finished and counted one draw list whenever the pending flag
was set, then cleared the flag. Both runs started with a 1000 by 620 pixel
mux, working directory `/tmp`, and `/bin/sh` with an empty prompt. Each
event had a separate chance to paint. PTY reads were deferred throughout.

#table(
  columns: (1fr, auto, auto, auto, auto),
  align: (left, right, right, right, right),
  table.header([Sequence], [Lists before], [Lists after], [Bytes before], [Bytes after]),
  [Prefix and new tab], [8], [2], [416,173], [104,051],
  [Twenty letters], [60], [0], [3,119,760], [0],
)

The first sequence pressed left Ctrl and Space, supplied a space, released
Space and Ctrl, pressed physical C, supplied Cyrillic U+0441 and released C.
It opened exactly one new tab. The second repeated a physical A press,
lowercase text and release twenty times. Bytes count finished draw lists
before compression. Event batching and transport backpressure can already
coalesce frames. These figures isolate avoidable rendering work and give
no direct estimate of either network leg's traffic or end-to-end latency.

== Verification limits

The GUI test supplies synthetic SDL events. The mux test exercises right
Ctrl, paired multibyte text, repeat suppression, pending redraws and an
actual shell that sets a title after receiving the next command. Physical
HID bindings remain unchanged. Live Wayland and X11 delivery, compositor
shortcuts and input method interception remain unverified here. B1 requires
a trace on the affected desktop.

Mux, terminal, VT and GUI tests passed. Address and undefined behavior
sanitizers passed for mux with leak detection disabled. LeakSanitizer
reported a fatal error under sandbox tracing. The blocked verification was
`/tmp/bs1.zwXPeUpD/asan/test_mux` with default sanitizer options.

== Overlapping keys and pointer input

A further prefix test holds Space through the next key press. It releases
Space before the shifted physical 1 key supplies U+00A1. The mux selects
tab one and discards the paired character. A shell reading two bytes in
that tab sees only the subsequent letter o and newline. This checks event
ordering after translation. It cannot establish the order delivered by a
particular desktop.

Pointer motion exposed a second source of full mux frames. The terminal
already records when a drag crosses a cell or a selection must be erased.
Both event loops now use this flag after processing the pointer event.
Coordinates and application mouse reports still reach the terminal. The
mux also requests a frame for pane activation and conservatively repaints
the folder picker. A pending frame survives later motion in the batch.

With the same geometry and shell as the keyboard replay, a single pane
received an initial move at (0, 100) and a forced paint. After resetting
the counters, the harness dispatched 100 encoded moves at successive
integer x positions from 1 through 100 with y fixed at 100. No button
was held. PTY reads remained deferred.

#table(
  columns: (1fr, auto, auto),
  align: (left, right, right),
  table.header([Mux dispatch], [Draw lists], [Uncompressed bytes]),
  [Before], [100], [5,196,500],
  [After], [0], [0],
)

The standalone terminal already checked for visible changes before
sending a frame. Its benefit here is avoiding that check on idle motion.
No standalone traffic reduction was measured. The mux test also verifies
selection redraw and clipboard delivery, unchanged drag cells, pane
focus and the exact ten bytes received by a PTY with all-motion tracking
and SGR mouse encoding enabled. Pointer events still traverse the input
path on both legs.

#pagebreak()

= Copying wrapped text and scrollback

A shell printed a seven-letter prefix, a space, a double-width character,
the letter z and a hard line break followed by `end`. The test resized
the PTY from 80 to 8 columns at 24 rows and dragged backwards from the
last letter to the first. The space at column eight became the boundary
of a soft wrap. Copying physical rows discarded that space and inserted a
newline. Copying the second cell of the wide character added another
space before z. The regression test now checks the exact UTF-8 bytes
including the original space and the single hard break.

== History boundaries

The shell cleared history and printed the numbers 00 through 34, one per
line, with a final newline. The mux had 29 visible terminal rows. Starting
on the second digit of 34, the test anchored a selection, moved left and
requested 50 upward movements. The mux formerly advanced the selection
anchor even after the viewport reached the top. During extraction it also
assumed that a request to scroll down by a full viewport always succeeded.

#table(
  columns: (auto, auto, 1fr),
  table.header([Implementation], [Copied rows], [Order]),
  [Previous], [51], [00 through 28, then 07 through 28],
  [Revised], [35], [00 through 34 once each],
)

The revised test also selects downwards, leaving the anchor above the
viewport. Both directions yield the same 104 bytes. The third check
enters and leaves copy mode while a raw PTY reader awaits ten bytes of
mouse input. The first ten bytes still describe the next pointer movement.

== Implementation and limits

Mux copy mode scrolls the local viewport directly and moves the anchor by
the observed change in scrollbar offset. It reads the cursor from the VT
and resolves the two selection endpoints against the full grid at copy
time. Drag and keyboard selections share Ghostty's plain text formatter
with unwrapping enabled. The formatter trims trailing blanks. A final
pass restores selected padding and any missing hard breaks when the
selection ends on a blank row. This case can require checking each
selected row. A copy exceeding the mux clipboard message budget leaves
the clipboard unchanged and logs the error.

With ordinary display paints deferred, the upward replay leaves the
terminal frame sequence unchanged. The old extraction built local draw
lists and decoded their cells. Removing this work does not establish a
network saving. Regular copy-mode highlights still require visible frames.

These initial tests kept output stable during selection. The following
experiments introduce application output and layout changes between
placing the anchor and requesting the clipboard.

#pagebreak()

= Copying while the shell produces output

The shell wrote `keep` on the last row and waited for input with echo
disabled. The test selected those four cells and released the shell by
writing a newline directly to the PTY. The shell appended `next` and
`last` on separate lines, then changed its title to acknowledge completion.
The mux processed the output before receiving the copy command. A second
test placed a mouse anchor on the bottom row of a standalone terminal,
appended one line and released the button after the shell exited.

#table(
  columns: (1fr, auto, auto),
  table.header([Mux event during selection], [Previous clipboard write], [Revised write]),
  [Two appended lines], [`last`], [`keep`],
  [Neighboring pane exited], [Two spaces], [None],
)

In the second mux case a split pane had 59 columns. The shell printed
59 spaces and `XY`. Both letters wrapped onto the next row. After the
selection started, the other shell exited. The surviving pane expanded
and the letters moved to the first row. The former selection coordinates
then covered blank cells.

== Holding a viewport

A tracked Ghostty reference follows the top row visible when the drag or
copy mode begins. After each PTY poll with new output, the terminal resolves
that row and subtracts the distance scrolled in copy mode. This accounts
for history pruning that renumbers retained rows. PTY reads continue
throughout. The terminal stores a reference instead of duplicating a grid
and its history. It still pays for resolving the reference and for repainting
when output arrives.

Releasing a drag or leaving copy mode resumes live output if the terminal
was following it on entry. If the user was already reading history, the
terminal restores the entry row when available. A switch to the alternate
screen can hide the primary viewport before restoration. The VT defers
restoration until the primary screen returns, even if a separate selection
was made in the alternate screen.

== Failure behavior and limits

A burst of 12,000 line feeds exceeded the mux history budget. The test
verified that copy mode stayed active and the next yank left the clipboard
unchanged. When the saved view or an earlier anchor is lost, or a sibling
exit changes the pane layout, the mux shows `[LOST]` and consumes the
dismissal key. A drag ends on focus loss, wheel input or resize. The
conservative policy can discard a selection whose text still survives
below a pruned viewport origin. In-place edits to retained cells can
still change copied text.

Both PTY tests passed in ten consecutive runs. VT and GUI tests passed.
Address and undefined behavior sanitizers passed for terminal, mux and
VT with leak detection disabled. These checks cover local behavior.
They do not measure transport traffic or latency.

= Reconnecting with the session tree open

A viewer joining a session receives the server's retained draw list.
The last viewer leaving and a new viewer gaining focus can each generate
a focus event at the mux. A viewport announcement can also produce both
`SURFACE_CONFIGURE` and `RESIZE_EVENT` for the same dimensions. The mux
previously requested a complete snapshot on every one of these events.
This could duplicate the retained image on both the producer connection
and the server's fan-out to viewers.

== When the retained image suffices

The mux now compares the pixel dimensions before laying out panes. A
changed viewport requests a frame and a duplicate notification preserves
any pending work. The mux uses fixed pixel cell sizes, so a change of
scale alone does not change its draw list. An explicit surface attach
still requests a full frame. This optimization depends on the server
retaining the last commit across ordinary viewer changes.

Focus reports still reach applications that enable them. The mux requests
a frame when focus loss clears a prefix banner or a visible drag, and
when focus gain resumes a detached workspace. PTY output continues to
request its own frames. The standalone terminal uses the same drag
invalidation check on focus changes.

Tree navigation now checks the selected index, visible row count and
whether the tree closed. Folding changes the row count because every
live session has a tab and every tab has a pane. A wheel step or repeated
key at the last row can leave the image unchanged. This check would need
revision if navigation ever allowed scrolling independently of selection.

== Controlled replay

The local harness dispatched encoded events into a 1000 by 620 pixel
mux with one shell in `/tmp`. It finished an initial frame, deferred PTY
reads and counted finished draw lists before compression. In the batched
case focus loss had its own paint opportunity. Focus gain, configure and
resize shared the next one. In the separate case each event had its own
opportunity. Both used the original dimensions. The tree trial started
with the only pane selected at the bottom of the tree.

#table(
  columns: (1fr, auto, auto, auto, auto),
  align: (left, right, right, right, right),
  table.header([Sequence], [Lists before], [Lists after], [Bytes before], [Bytes after]),
  [Batched reconnect], [2], [0], [103,930], [0],
  [Separate reconnect events], [4], [0], [207,860], [0],
  [Twenty Down repeats], [20], [0], [1,047,280], [0],
  [One Up press], [1], [1], [52,364], [52,364],
)

The initial frame remained 51,965 bytes. The table excludes the server's
retained replay, which the new viewer still needs. Transport compression,
batching, flow control and application responses determine the actual
traffic. Neither network leg was measured.

== Verification

A raw PTY received the six bytes `1b 5b 4f 1b 5b 49` for focus loss and
gain without either event requesting a repaint. Tests also exercised
drag cancellation, prefix removal, detached workspace resume, a changed
viewport, duplicate size notifications and navigation through folded
tabs. Ten successive mux runs passed. Terminal, VT and GUI tests passed.
All four suites passed address and undefined behavior sanitizers with
leak detection disabled.

The live test highlights the first tab while the second is active, replaces
the GUI and checks that Enter switches input to the original first shell.
The sandbox denied the server socket and the private display could not
open. These commands remain unverified here.

```sh
timeout 0.3 "/tmp/bs1.ZHaIzCQE/n2t-server" --socket "/tmp/bs1.ZHaIzCQE/check.sock"
TMPDIR=/tmp/bs1.ZHaIzCQE timeout 15 xvfb-run -a \
  -s "-screen 0 1024x768x24" sh -c \
  'N2T_TEST_DISPLAY="$DISPLAY" python3 -B tests/smoke_terminal.py \
  /tmp/bs1.ZHaIzCQE TerminalGUI.test_tree_reconnect'
```

= Focus while the viewer is away

An active pane can exit during a disconnect. The mux still has to lay out
its successor, update the tree and publish the working directory. Giving
the successor application focus at that point caused an extra focus gain
when the viewer reconnected. An explicit mux detach followed by viewer
loss had the opposite problem. Both paths sent focus loss to the same PTY.

The mux now remembers an explicit surface focus loss independently of the
selected pane. Until focus returns, switching panes and handling exits
leave application focus alone. Detaching already sends a loss, so a later
surface loss only clears transient input state. Startup retains the
existing local focus behavior until the first surface focus event.

== PTY trace

The first shell enabled mode 1004 and read nine bytes in raw mode. In
one trial a second tab exited with the tree open after focus loss. In
the other trial the user detached before disconnecting. Each trial ended
with focus gain and the input `XYZ`. The table shows the first nine bytes
as three groups. Loss is `1b 5b 4f`, gain is `1b 5b 49` and `XYZ` is
`58 59 5a`.

#table(
  columns: (1fr, 1fr, 1fr),
  table.header([Sequence], [Before], [After]),
  [Active tab exits], [Loss, gain, gain], [Loss, gain, XYZ],
  [Explicit detach], [Loss, loss, gain], [Loss, gain, XYZ],
)

The extra report displaced the typed bytes beyond the sample. This
observation does not establish that the PTY dropped any user input.

== Server replay with two successive viewers

A temporary harness connected the mux and two SDK viewers to the server
through local pipe pairs using the raw transport. With two shell tabs
at 1000 by 620 pixels, the first viewer opened the tree, highlighted
the first tab while the second was active and disconnected. In four
runs the next viewer received one byte-identical 52,528-byte draw payload
with the same commit sequence as the departing viewer. Focus and a
same-size resize produced zero further commits during a 150 ms quiet
interval. After Enter, the shell that recorded the test line had the
original first tab's PID in every run.

The count excludes protocol headers. Path lengths and shell contents
affect the draw payload. These trials exercised server replay and input
routing without a desktop, network delays or transport compression.

= Clipboard denial and terminal lifetime

The server requires a writable viewer attachment for clipboard writes.
The standalone terminal connects as a producer. Its first OSC 52 request
elicited a nonfatal permission error that the terminal treated as fatal,
ending the shell. The terminal now logs a decoded global `-EACCES` for
`CLIPBOARD_SET` once during normal operation and suppresses further writes
from OSC 52 and pointer selection for that connection. Setup errors,
malformed errors and failures of other operations still propagate.

The producer role stays fixed across viewer changes. This policy avoids
a second handshake and a viewer subscription that would replay session
surfaces. A denied copy leaves the clipboard unchanged. A server that
can grant the same producer permission later would require a reconnect
to retry.

A local pipe replay ran the standalone terminal against the server with
a shell issuing three four-byte clipboard writes 150 ms apart. Before
the change the terminal exited with status 1 before the final shell
marker. Afterward the SDK received one write request, the shell wrote
the marker and the terminal exited with status 0.

Ten successive mux runs passed. Terminal, GUI and VT tests passed, and
all four suites passed address and undefined behavior sanitizers with
leak detection disabled. The private X display failed to open for the
following desktop checks.

```sh
TMPDIR=/tmp/bs1.Iycc2HR3 timeout 15 xvfb-run -a \
  -s "-screen 0 1024x768x24" sh -c \
  'N2T_TEST_DISPLAY="$DISPLAY" python3 -B tests/smoke_terminal.py \
  /tmp/bs1.Iycc2HR3 TerminalGUI.test_tree_reconnect TerminalGUI.test_clipboard_denial'
```

#pagebreak()

= Wheel bursts and button motion

== When a wheel event needs a frame

A wheel event can change local scrollback, cancel a selection or send
mouse input to an application. The mux previously requested a complete
frame for all three cases, including attempts to scroll past the oldest
or newest row. Both terminal event loops now keep any pending repaint,
include selection cleanup and compare viewport offsets around local
scrolling. Application mouse reports still go to the PTY immediately.
The application can trigger a repaint through subsequent output.

Local scrolling costs two scrollbar queries per event. Application
reports bypass both queries. Mux copy mode and detached sessions ignore
wheel input without requesting a frame. The folder picker still requests
a frame because it manages its own scrolling and highlighting.

A C harness opened one 1200 by 620 mux pane in `/tmp`. A raw shell with
echo disabled cleared the screen and history and printed `seq 35`.
The harness painted once, then called `n2t_mux_dispatch_scroll` and
finished a draw list whenever the pending flag was set. It deferred
PTY reads during each burst. The last trial enabled modes 1002 and
1006 and waited for the shell to consume 1,000 bytes.

#table(
  columns: (1fr, auto, auto, auto),
  align: (left, right, right, right),
  table.header([Input], [Frames before], [Frames after], [Bytes avoided]),
  [100 steps down at bottom], [100], [0], [6,245,900],
  [One event to top], [1], [1], [0],
  [100 steps up at top], [100], [0], [6,242,800],
  [One event to bottom], [1], [1], [0],
  [100 steps up to application], [100], [0], [6,245,900],
)

These uncompressed draw-list counts assume one paint opportunity per
event. A single batch of 100 events could already share one frame.
Transport compression, backpressure and simultaneous PTY output affect
the savings. The replay measured neither network bytes nor elapsed
input latency. The standalone terminal already checks for visible changes
before committing a frame.

== Button motion in terminal applications

SDL motion events include the buttons held at the time of each move.
The GUI omitted that state, so mode 1002 treated drags as hover. A
synthetic SDL replay alternated between adjacent cells 100 times with
the left button held after a press. With SGR encoding enabled, the VT
encoder produced zero reports before the change and 100 reports totaling
1,000 bytes afterward. The existing pointer message carries one button.
For simultaneous presses the GUI favors left, then middle, then right.
Side buttons stay absent from motion to avoid wheel codes.

A separate mux test checked the exact PTY bytes for press, drag,
release, silent hover, two wheel steps and a typed marker. The terminal
test checked selection cleanup without scrollback. Ten mux runs and the
terminal, GUI and VT suites passed. All four passed address and undefined
behavior sanitizers with leak detection disabled. Synthetic SDL input
leaves desktop event delivery unverified.

#pagebreak()

= PTY service during continuous input

Both producers drained the client until it ran out of messages. Even
though each read was nonblocking, a steady supply of pointer events
could keep a ready PTY waiting indefinitely. Suppressing redundant
pointer redraws alone left this scheduling problem intact.

== Scheduling decision

Each pass now accepts up to 128 messages per connection, matching the
GUI's batch size. The mux gives its clipboard connection a separate
allowance. Messages for other surfaces count toward the limit too.
After a full batch the producer polls with zero timeout, services
ready PTYs and returns to the client. A transport read can have already
copied several messages into the client. Blocking on the descriptor at
that point could strand the remaining input. The mux keeps its normal
one-second working directory check for idle timeouts only.

Rendering at every batch boundary can be expensive during a drag.
When a full batch leaves a frame pending and the client can send,
the first check starts a four-millisecond window on the monotonic
clock. Subsequent checks keep the same deadline. A drained batch
allows immediate painting. The window leaves time for several PTY
polls and limits intermediate snapshots during long bursts. The
existing check for queued output still applies.

== Replay

A temporary C harness ran each producer's event loop with an 800 by
480 surface, a real PTY running `/bin/cat`, and a pipe feeding the
client's stdio transport. The harness wrote `XYZ` to the PTY and
waited for readable echo before starting the timer. It replenished
the pipe every 128 decoded pointer moves, for 100,000 moves in all.
The endpoint was the first call to send a draw list containing the
echoed X cell. Output went to `/dev/null`.

#table(
  columns: (1fr, auto, auto),
  align: (left, right, right),
  table.header([Producer], [Original time (ms)], [Batched time (ms)]),
  [Terminal], [45.928, 64.567, 57.782], [5.350, 5.390, 5.015],
  [Mux], [55.862, 62.147, 62.430], [4.928, 5.152, 5.180],
)

All original runs processed every move before submitting the echo.
The revised loops submitted it after 4,224 to 8,704 moves and still
consumed all 100,000. A separate 10,000-event replay began each group
of 128 with a left press followed by motion. A trial with only the
count limit produced 79 terminal and 78 mux draw lists. Adding the
window reduced both counts to one in that trial. These counts depend
on scheduling and when the test sends surface destruction.

A 300-message burst with no further input also drained on each
producer and on the separate mux clipboard connection. The terminal
suite checks deadline expiry and early draining without timing sleeps.
Ten terminal and mux runs passed, together with GUI and VT tests.
All four suites passed address and undefined behavior sanitizers with
leak detection disabled.

The window is checked between batches. A costly dispatch, PTY work,
rendering or a blocked output queue can extend the observed delay.
The replay isolates producer scheduling. It leaves network transfer,
viewer presentation and end-to-end keystroke latency unmeasured.

#pagebreak()

= Empty cells in retained terminal frames

A standalone terminal sends a complete draw list on each visible
change. The server keeps the latest commit for replay and the viewer
replaces its previous list. A changed-row list alone would lose older
text. The leading clear, however, already describes a large part of
a typical shell screen.

== Encoding decision

After clearing the surface, the first implementation omitted a cell only when
its grapheme is empty, its style flags are zero and its resolved
background matches the clear color. It kept literal spaces explicit.
Comparing the resolved color matters because OSC 11 can change the
terminal background while the theme used for the clear stays fixed.
An erased screen with a hidden cursor can consist of just the clear.
Cursor and selection rectangles still follow the grid.

The public VT draw function and the terminal's incremental and dense
rendering paths retain their existing behavior. An incremental update
may need a blank cell to erase a previous glyph or cursor. Only the
retained frame path can rely on its own clear for that operation.
The frame budget still assumes a fully populated screen.

== Payload and replay checks

A temporary C harness launched a shell on an 80 by 24 PTY with 8 by
16 pixel cells. Each script set the title to signal readiness after
writing its fixture. The harness forced a retained frame and measured
the finished draw list, including its length field and visible cursor.
The table reports bytes per frame before and after the change.

#table(
  columns: (1fr, auto, auto),
  align: (left, right, right),
  table.header([Contents], [Original], [Revised]),
  [Empty screen], [34,622], [40],
  [`first` and `second` on separate lines], [34,633], [271],
  [1,920 ASCII digits], [36,542], [36,542],
)

Each omitted empty cell saves 18 bytes. When no cells remain the
22-byte grid command also disappears. The smaller list can travel
on both the producer and viewer connections. These figures exclude
transport headers and commits. The experiment did not measure live
traffic or latency. The producer still visits every cell, and fully
occupied screens receive no size reduction.

A second temporary harness rendered dense and compact lists through
the SDL software renderer on a 96 by 48 pixel surface. All ten RGBA
buffers matched their dense references byte for byte. Cases included
cursor movement, erasure, a colored blank region, an underlined space,
wide and combining characters, inverse video and background changes.
The terminal regression tests reconstruct each retained frame from
its clear, check a clear-only commit and fill a 384 by 108 grid for
the large-frame test. VT tests cover colored erasures and OSC 11.

#pagebreak()

= Repeated PTY repaints

An application can move home, rewrite its display and leave the cursor
exactly where it started. Ghostty then reports dirty rows even if every
draw command matches the preceding frame. The standalone terminal used
to send a new draw list and commit for each such repaint.

== Comparing complete commands

The terminal now compares the commands it appended against a private
copy of its preceding retained frame. Equality includes the clear, cell
styles, cursor and selection overlays. On an exact match the terminal
restores the builder's original length and keeps the frame sequence
unchanged. This leaves any earlier commands in the builder intact.
Title updates travel independently. Forced frames on attach, changes
in surface dimensions and intervening incremental or dense draws
invalidate the comparison.

The cache grows on demand up to 1 MiB per terminal. This accommodates
a full 384 by 108 ASCII grid while limiting memory held by idle sessions.
A larger frame or a failed allocation leaves the reference empty and the
frame eligible for delivery. Comparing bytes avoids the risk of losing a
real change to a hash collision. The producer still encodes dirty frames
and pays for comparison and copying changed commands.

== Controlled replay

A temporary shell fixture disabled echo on an 80 by 24 PTY and wrote
decimal digits starting at the home position. A changing OSC title
marked completion of each write. The harness waited for that title
before rendering and requested the next write only after rendering.
Each row excludes the initial frame and counts 100 subsequent writes.
Bytes include the draw-list length field.

#table(
  columns: (1fr, auto, auto, auto),
  align: (left, right, right, right),
  table.header([Fixture], [Frames before / after], [Bytes before], [Bytes after]),
  [12 fixed digits], [100 / 0], [29,000], [0],
  [1,920 fixed digits], [100 / 0], [3,654,200], [0],
  [Last digit alternates in 1,920], [100 / 100], [3,654,200], [3,654,200],
)

A separate 384 by 150 run produced all three repeated lists of
1,094,462 bytes each, exercising the size fallback. The regression
test also checks forced replay, a one-pixel resize, equal-length
text replacement and a return to retained rendering after an
incremental update. Ten terminal runs and the VT suite passed.
Both suites passed address and undefined behavior sanitizers with
leak detection disabled.

Suppression occurs before the producer sends a draw list, so it can
avoid downstream replay work as well. These measurements exclude
title events, commit messages, transport framing and compression.
Live traffic on either connection and viewer latency remain unmeasured.

= Input behind a blocked terminal paste

A nonblocking PTY can accept part of a paste and then return
`EAGAIN`. The terminal already preserved the unwritten suffix, but
each later input event immediately retried the same write. Even a
one-byte text event could pay for a failed system call while the
application was busy producing output.

== Queue and retry policy

An empty queue still triggers an immediate write. When bytes remain,
new text, focus reports, key sequences, pastes and terminal replies
append in order. The existing PTY poll retries the queue. A reader
that resumes during a batch may therefore wait until the next poll.
If an append would exceed the 32 MiB limit, the terminal first tries
to free space by writing. A persistently full queue can still return
an error and terminate the session.

Ghostty modifies the source while sanitizing a paste. The terminal
keeps one mutable copy and gives the encoder the reserved tail of the
queue as its destination. Only a successful encode advances the queue
length. This removes one paste-sized temporary region and one copy
while preserving the caller's bytes and both bracket markers.

== Paused-reader replay

A temporary C harness stopped a raw, echo-disabled shell after it
enabled bracketed paste. It submitted an 8 MiB paste including the
12 framing bytes, then 100,000 one-byte text events. It called
`n2t_term_poll_pty` after every 128 events and after the final partial
batch, even without readiness. A linker wrapper counted calls to
`n2t_pty_write`. All five runs per version returned the same count
of blocked writes during the text burst. Times and process peak
resident memory are medians across those runs.

#table(
  columns: (1fr, auto, auto),
  align: (left, right, right),
  table.header([Measurement], [Before], [After]),
  [Blocked writes during text burst], [100,782], [782],
  [Text burst including forced polls], [201.65 ms], [5.84 ms],
  [Initial paste submission], [49.25 ms], [29.44 ms],
  [Peak resident memory], [36,664 KiB], [28,476 KiB],
)

The forced polls isolate retry costs. The standalone loop checks
descriptor readiness and can skip those calls. These local API
measurements exclude transport, desktop clipboard routing and the
time to consume queued bytes.

A separate regression test resumes a stopped reader after a 256 KiB
paste, focus loss, UTF-8 input and a second paste. The reader issues
a status query before consuming the stream and checks the exact
sequence including the sanitized escape byte, newline and final
reply. Ten terminal runs and the VT suite passed. Both suites also
passed address and undefined behavior sanitizers with leak detection
disabled.

= Keeping a stalled terminal alive during repeated pastes

The per-event optimization reduced retries but still accepted input
until the 32 MiB queue overflowed. The standalone event loop now stops
receiving frames when pending PTY input reaches 8 MiB. Checking before
each frame leaves room for a maximum 16 MiB payload, the two paste
markers and nearly 8 MiB of terminal replies. This threshold is a
capacity choice. It has not been tuned against network latency.

The loop continues to poll the PTY in both directions. A nonblocking
client flush advances outbound messages while reads are suspended.
Once the pending byte count falls below the threshold, the next loop
iteration checks the client's buffered frames before waiting for socket
readiness. No wire messages or public API changes are required.

== Local replay

A temporary harness drove the standalone loop over a Unix socket pair.
The raw PTY reader enabled bracketed paste and waited one second.
The sender submitted five clipboard frames, each containing 7 MiB
of a different repeated ASCII letter. Before the change the loop
returned `-EMSGSIZE` with input still queued. After the change the
reader verified all 35 MiB in order, including a separate pair of
markers around each paste. The loop returned zero with no input pending.

In three additional runs the sender waited after the second frame.
The child emitted an OSC title and stopped itself before reading.
In all three runs the sender received the title, resumed the child
and delivered the remaining frames. The reader again verified the
complete stream. A regression test separately checks that a 9 MiB
paste pauses dispatch and that subsequent text reaches the resumed
reader. Ten terminal runs and the VT suite passed, as did both suites
under address and undefined behavior sanitizers with leak checks off.

== Limits

The pause delays every incoming frame on this ordered connection,
including focus, resize and surface destruction. A child that never
reads can keep the connection paused. A sustained stream of terminal
queries can still exhaust reply space. The socket pair excludes both
the server's own queue limits and network delays, so the replay does
not establish end-to-end delivery through a congested server.

= Terminal colors over a retained raster

The earlier sparse encoding used the startup theme for the surface
clear. After an OSC 11 background change, each blank cell then needed
an explicit background. The grid covered only whole cells, so the
remaining strips on the right and bottom kept the startup color.
The terminal now clears the entire surface with the resolved VT
background. It uses that same color to decide which empty cells the
retained frame can omit. An incremental background change also
requires a clear to repaint those strips.

== Color changes without text edits

A 12 by 3 VT replay first wrote a single character, then changed the
cursor, default foreground and default background separately using
OSC 12, 10 and 11. Before the fix each change passed the visible-change
check, yet each incremental draw produced just the four-byte list
header and left the change pending. Ghostty supplied updated colors
without marking rows dirty.

The grid walk now repaints every row when either default changes,
including for incremental snapshot callbacks. It records the defaults
only after successful consumption, so a failed callback can retry.
Changing just the visible cursor color restores the underlying cell
before drawing the translucent cursor. The three draws measured 70,
701 and 701 bytes respectively, with no pending change after each.

A separate replay selected five characters on the first row and
recolored the cursor on the third row. Restoring just the cursor cell
and blending the highlight again would compound its opacity. While a
highlight is active, an incremental visual update now reconstructs
the base from a clear and a compact grid before drawing the overlays.
This can cost a full grid on dense screens. An unchanged view still
emits no commands.

== Frame sizes and composition checks

A shell on an 80 by 24 PTY set the background to `#173452` and
signaled readiness by changing the title. The surface measured
641 by 385 pixels with 8 by 16 pixel cells. The cursor was visible.
Finished retained draw lists measured as follows, in bytes.

#table(
  columns: (1fr, auto, auto),
  align: (left, right, right),
  table.header([Contents], [Startup clear], [VT clear]),
  [Empty screen], [34,622], [40],
  [`hello`], [34,627], [157],
)

A temporary SDL software renderer harness placed a white raster under
the terminal commands and compared each result with a dense full
redraw. All five RGBA buffers matched byte for byte. The cases covered
the new background, selected text, cursor recoloring, foreground
recoloring and an OSC 111 background reset. The harness independently
checked every pixel of the last row and column against the requested
background or the reset theme. Ten consecutive runs of both terminal
and VT tests passed. Both also passed address and undefined behavior
sanitizers with leak detection disabled.

The terminal continues to send vector commands only. The raster was a
test fixture. The wire format and public interfaces are unchanged.
These payload counts exclude compression, framing on the two network
legs and transport timing. The software renderer check does not cover
hardware backends.

#pagebreak()

= Space padding in retained terminal frames

A shell wrote `same`, returned to column zero, filled the row with 80
spaces and rewrote the word at its original position. The cursor ended
in the same place. The earlier encoder distinguished the 76 trailing
spaces from untouched cells and sent another frame. With the revised
encoder this rewrite leaves the frame sequence unchanged.

The SDL renderer skips the glyph for a single ASCII space. When the
resolved background matches the preceding clear and all style flags
are zero, the terminal can omit that cell just as it omits an empty
cell. This decision happens during draw encoding, leaving the original
text available for copying. A space with a combining mark remains a
complete grapheme. Underlining, strikethrough and contrasting backgrounds
also require explicit cells. Incremental draws without a clear still
emit spaces to erase previous glyphs.

== Payload measurements

A temporary harness used an 80 by 24 PTY with a visible cursor. A title
change signaled that each fixture was ready. Each table row below gives
bytes before and after the change for one finished draw list. The
padded fixture repeated a six-character item label, 70 spaces and a
four-digit number on each of 24 rows. The dense control filled the
screen with zeroes.

#table(
  columns: (1fr, auto, auto, auto),
  align: (left, right, right, right),
  table.header([Contents], [Raw], [LZ4], [Zstd level 1]),
  [1,920 spaces], [36,542 → 40], [7,786 → 42], [1,797 → 49],
  [Padded table], [36,542 → 4,622], [7,995 → 1,237], [2,221 → 492],
  [1,920 digits], [36,542 → 36,542], [7,785 → 7,785], [1,797 → 1,797],
)

The harness applied each library compressor directly to every list.
The 40-byte list grew under both codecs. Transport compression decisions,
headers, commits and traffic on both network legs remain unmeasured.
The producer still traverses the full grid.

== Composition and regression checks

Five SDL software renders over a white raster matched dense redraws
byte for byte at 641 by 385 pixels. The sequence covered an OSC 11
background change, a selection across padded text, cursor and foreground
recoloring and a background reset. The fixture included colored,
underlined, struck and inverse spaces and a space with a combining acute
accent. The check also verified the partial margins after each draw.
Hardware rendering remains untested.

The terminal and VT suites each passed ten consecutive runs and a run
with address and undefined behavior sanitizers, with leak detection
disabled. Regression tests cover the redundant rewrite, the retained
exceptions and an incremental space overwriting a visible glyph.

#pagebreak()

= Shell exit with an open PTY slave

A background process can inherit the slave end of the terminal. If the
shell exits first, that extra reference can keep the PTY master from
reporting a hangup. After draining the last bytes, the standalone plugin
could then wait indefinitely with a dead shell and a live surface.

== Lifetime decision

The directly launched process owns the standalone session. On Linux the
terminal opens a process descriptor for that child and includes it in
the same blocking poll as the PTY and transport. A stopped shell keeps
the session alive. Exit wakes the loop even if the master is quiet.
The loop takes a final bounded PTY pass, paints pending changes and
flushes the connection. Normal destruction reaps the child and closes
the descriptor. The public PTY polling contract and protocol stay unchanged.

This costs one descriptor per terminal when available. If the kernel
or runtime denies `pidfd_open`, the original PTY hangup behavior remains,
including the risk of a delayed exit. A wrapper that intends another
process to keep the surface alive must wait for it or use `exec`.
Later output from descendants after the final pass is outside the
session. That pass retains the existing limit of 64 reads of up to
8 KiB each.

== Controlled replay

A temporary harness ran the standalone loop against a socket pair.
A helper held a second slave descriptor until the loop returned or a
400 ms timeout elapsed. The shell waited for a newline, printed a final
marker and title, then exited. Elapsed time ran from loop entry after
submitting the newline to return from the loop.

#table(
  columns: (1fr, auto, auto),
  table.header([Exit detection], [Elapsed range], [Helper timeouts]),
  [PTY alone], [401.426–401.734 ms], [5 of 5],
  [PTY and process descriptor], [0.490–0.597 ms], [0 of 5],
)

The imposed timeout explains the earlier duration. In practice the
wait can last as long as a background job holds the slave. All ten runs
retained the marker in the terminal and delivered the title to the peer.

In five further runs the helper delayed input for 500 ms. A single
blocking poll spanned the idle interval each time (500.110–500.302 ms).
The peer received the final draw list matching a fresh forced render
and a trailing frame commit. This checks wakeups during a quiet interval.
It does not measure CPU utilization or delivery over a live network.

The regression test holds the slave open across shell exit and checks
stop, resume, exit readiness, final text and title, and child cleanup.
The terminal and VT suites passed ten consecutive runs, an address and
undefined behavior sanitizer run with leak detection disabled, and a
build with `SYS_pidfd_open` undefined to exercise ordinary PTY fallback.

= Window titles during a transport stall

The standalone terminal already waits for queued output to drain before
painting another frame. An application that updates its window title
for every progress tick could still fill the client queue. Every PTY
pass with a changed title appended another message. Once the queue
filled, the plugin treated the failed append as fatal and tore down a
live shell.

== Decision

A surface has one current title. While earlier messages are waiting for
the transport, remember that the title changed and leave the string in
the VT. The next writable turn that drains the queue sends the latest
value, even if the PTY has gone quiet. The loop decides whether a frame
can follow using the queue state before adding the title. This keeps a
deferred title from delaying a ready redraw. On exit, append a pending
title before the final frame and use the existing bounded flush.

This adds one flag and no periodic wakeups. Intermediate titles can
disappear and a clipboard write or working directory event can overtake
a delayed title. Those messages retain their original queueing behavior
and can still exhaust the queue independently. A peer that never reads
can still cause the final ten-second flush to time out.

== Stalled peer replay

A temporary harness wrote distinct 480-byte decimal titles using OSC 2
through a PTY slave. It ran the plugin output handler and attempted a
nonblocking client flush after each update. The socket pair peer held
off reading for the full burst of 80,000 changes. Each variant ran three
times.

#table(
  columns: (1fr, auto, auto),
  table.header([Variant], [First failed update], [Titles received]),
  [Queue every title], [67,950], [Unmeasured],
  [Resume with shell live], [None], [169],
  [Resume at shell exit], [None], [169],
)

All three original runs returned `-EMSGSIZE` with the shell still alive.
In the recovery case the peer waited for the latest title before
unblocking the shell. In the exit case the harness waited for process
descriptor readiness and set the loop's completion flag before draining.
All six patched runs delivered the last title before the frame commit.
The count includes updates accepted by the socket before it filled.
Socket buffering affects that count. This experiment measures neither
live network leg nor viewer latency.

The permanent socket pair test checks suppression, recovery and clearing
the title on exit. Both terminal suites passed ten runs and an address
and undefined behavior sanitizer run with leak detection disabled.

A separate check for a peer half-close during paused PTY input remains
unverified. The sandbox denied `shutdown(peer, SHUT_WR)` with
`Operation not permitted`. The exact temporary verification command was
`timeout 3 /tmp/bs1.dxjiaPtN/before`.

= Keyboard usages with an explicit HID page

A sender can represent Enter as the bare usage `0x28` or include the
USB keyboard page and send `0x70028`. The SDL viewer sends bare values.
The protocol tests exercise the longer form and the web plugin already
recognizes both. The terminal looked up the whole 32-bit value in its
keyboard table. Enter, Ctrl+C and arrow keys with an explicit page
therefore produced no bytes. Separate text commits cannot recover these
missing commands.

The terminal now removes the upper half of the usage only when it
equals 7. Simply truncating all usages would let a button on page 9
act as a keyboard shortcut. Normalizing at lookup keeps the existing
layout text rules, modifier handling and negotiated escape sequences
in one place. This changes neither the wire format nor the public API.

== Comparing encoded bytes

A temporary C harness called `n2t_vt_encode_key` without layout text for
every usage from `0x04` through `0xe7`, all 16 modifier combinations and
all three actions. For each of the 10,944 cases per mode it compared
the length and bytes for a bare usage and its page 7 equivalent.

#table(
  columns: (1fr, auto, auto, auto),
  table.header([Mode], [Nonempty bare results], [Mismatches before], [After]),
  [Default], [2,622], [2,622], [0],
  [Application cursor keys], [2,622], [2,622], [0],
  [Kitty flags 3], [4,892], [4,892], [0],
)

Page 9 produced no bytes in either version. This comparison checks
equivalence with the existing encoder. It cannot establish the
correctness of every bare mapping or the frequency of explicit pages
in live traffic. The permanent tests check specific sequences including
Ctrl+C press, repeat and release through a raw PTY. Both suites passed
ten consecutive runs and an address and undefined behavior sanitizer
run with leak detection disabled.
