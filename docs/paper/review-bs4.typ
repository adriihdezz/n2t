#set page(paper: "a4", margin: 22mm)
#set text(size: 10.5pt)
#set heading(numbering: none)
#set par(justify: true)
#let ink = rgb("#174d58")
#show heading: set text(fill: ink)
#text(fill: ink, weight: "bold", size: 9pt)[N2T  /  SERVER REPLAY  /  BS4]
= Sparse raster updates after an acknowledgement

Two one-pixel writes at (1, 1) and (510, 510) on a 512 × 512 surface previously
caused the server to send the entire 510 × 510 rectangle between them. The viewer
had acknowledged the previous image. It already held all 260,098 intervening
pixels. Sending the two writes separately reduced the measured raster traffic
from 2,145,060 bytes to 84 at a deliberately small 62-byte payload limit.

== Measurement

The raw pipe test in `tests/test_scene_session.c` counts the 12-byte n2t header
and decoded payload length for each server-to-viewer raster tile. It checks every
row against the expected RGBA image and checks the following commit separately.
The totals exclude the common 20-byte commit, ACK, setup, geometry and transport
framing. The producer still sends the same two tiles. The original measurements
come from the pre-change replay test at the small limit. The default-limit
bounding costs below are calculated from the original splitting rule.

#table(
  columns: (1fr, auto, auto, auto),
  align: (left, right, right, right),
  stroke: none, inset: 5pt,
  fill: (_, y) => if y == 0 { rgb("#dcecee") } else if calc.even(y) { rgb("#f2f6f7") },
  [*Writes*], [*Payload limit*], [*Bounding bytes*], [*Measured bytes now*],
  [Distant pixels], [62 B], [2,145,060], [84],
  [Distant pixels], [16 MiB], [1,040,438], [84],
  [Five pixels in a 4 × 3 box], [62 B], [124], [96],
  [Five pixels in a 4 × 3 box], [16 MiB], [86], [86],
)

A tile costs 38 fixed bytes plus four per pixel. At 62 bytes of payload only nine
pixels fit. Each 510-pixel row therefore needs 57 tiles. At the default limit the
server caps a tile at 1 MiB of payload, enough for the entire crop. The smaller
4 × 3 example explains the per-viewer decision. Packing two rows at a time
requires a second header for the third row. When all three rows fit, the seven
unchanged pixels cost less than that header.

== Selection and correctness

The scene retains the bounding rectangle and up to eight regions for raster
and shared-memory writes. A write joins an existing region if expanding it
adds at most the area of the write. When a separate write would exceed the
limit, the server considers merging any pair among the nine rectangles.
It minimizes the increase in total rectangle area. For each eligible viewer
the server then tries to combine nearby regions using its actual row splitting
rule. It keeps the single bounding box if that costs the same or less.

Only a viewer with the exact base ACK and no outstanding commit can use the
regions. The viewer keeps its own rectangle list and position during backpressure.
Every tile reads the final committed pixels. All regions share one commit and
one credit. Tests replace a scene during a replay larger than the 1 MiB output
threshold, then verify the remaining old pixels and the deferred snapshot.
They also cover resize, reconnect, overlapping writes and exhausted credit.

#pagebreak()
= When the ninth write arrives

The earlier sparse algorithm kept the first eight regions and expanded one
of them to cover the next write. A test intended to exercise backpressure
exposed the cost. Eight one-pixel writes occupied alternating columns from
15 down to 1 on row 1. Adding a pixel at (415, 401) expanded the rightmost
region to 401 × 401. The other seven pixels still needed separate tiles.

The table reports decoded raster traffic on the same 512 × 512 pipe fixture.
The earlier measurements used the distant pixel last. The updated test
checks both arrival orders for that pixel, compares each tile against the
retained image and verifies one commit per frame.

#table(
  columns: (1fr, auto, auto, auto),
  align: (left, right, right, right),
  stroke: none, inset: 5pt,
  fill: (_, y) => if y == 0 { rgb("#dcecee") } else if calc.even(y) { rgb("#f2f6f7") },
  [*Payload limit*], [*Earlier sparse replay*], [*Current replay*], [*Tiles now*],
  [62 B], [1,329,208 B], [174 B], [3],
  [16 MiB], [643,536 B], [140 B], [2],
)

== Two decisions at different stages

At capacity the scene can recover a slot by combining two earlier writes.
Here the nearest pair costs just one extra pixel, leaving a separate slot for
the distant write. This adds at most 28 comparisons between earlier regions
when the incoming write would overflow the list. The storage bound stays
at eight rectangles.

At delivery the server visits the regions in order. It joins each to the first
prior group whose combined cost is no greater than sending them separately.
At 62 bytes the cluster becomes two runs of nine and five pixels. Joining them
would transmit a gap pixel without saving a header. At 16 MiB one 15-pixel
run saves a header. The distant tile costs 42 bytes in either case.

== Backpressure and limits

A separate test writes a dense 405 × 405 square and a trailing pixel. The
square alone exceeds the 1 MiB output threshold at the smaller limit. A new
commit changes the trailing pixel before the viewer drains the first frame.
The test checks the old pixel before ACK and the new pixel in the following
snapshot. This keeps the backpressure test independent of excess traffic
from sparse writes.

The grouping remains greedy and order dependent. The scene uses area as a
proxy because viewers can have different limits. A forced merge may still
cover large gaps. Each viewer makes at most 28 pair comparisons, and the
test does not measure CPU time. Extra messages can add encryption or
WebSocket overhead. These pipe measurements establish protocol byte counts
only. Wall time, texture uploads and producer traffic require separate
measurements.

#pagebreak()
= A waiting key behind a burst

Two viewers sent input to the same plugin. One had 97 key presses ready,
the other a single Ctrl-modified key. With the busy viewer first in the
server’s client list, wrapping its input in WebSocket frames or encrypted
records put all 97 presses ahead of the other viewer’s key. The server
already limited each client to 64 reads per turn. That limit had very
different effects across transports.

== Measuring the order at the plugin

The pipe fixture in `tests/test_server.c` writes the entire burst before
the second viewer’s send advances the event loop. Both descriptors are
readable at the same poll. The second viewer and the plugin use raw
connections throughout. The table counts complete key events received by
the plugin before the Ctrl-modified key. Each forwarded event takes 19 bytes.

#table(
  columns: (1fr, auto, auto, auto),
  align: (left, right, right, right),
  stroke: none, inset: 5pt,
  fill: (_, y) => if y == 0 { rgb("#dcecee") } else if calc.even(y) { rgb("#f2f6f7") },
  [*Burst transport*], [*Keys before*], [*Keys now*], [*Bytes moved behind key*],
  [Raw], [32], [32], [0],
  [WebSocket], [97], [32], [1,235],
  [Encrypted], [97], [32], [1,235],
)

The measured encrypted burst used two records split five bytes into the
71st header. The regression test moves the split to the 38th header to
exercise two distinct pauses. At the first pause another record is buffered.
At the second pause only decrypted bytes remain. The test checks all 97
key codes in order, requires the competing key within the first 33 events
and checks a subsequent ping. No new input is needed to finish the burst.

== Choosing where to yield

A raw key needs a header read and a payload read. Keeping those boundaries
also preserves descriptor passing. The server now gives each wrapped peer
32 units per turn. Each WebSocket frame costs one unit, including fragments
and control frames. Each complete encrypted message costs one unit, with
a minimum charge of one per record even for partial messages. A reusable
buffer of up to 64 KiB per encrypted connection holds authenticated bytes
across turns. This replaces a temporary stack buffer and avoids decrypting
a record twice.

When a peer yields with bytes buffered, the next poll uses zero timeout.
The server visits other ready peers and resumes buffered work even if the
pipe is empty. An incomplete record can cause one extra poll before the
server waits for more input.

== Limits

The test measures delivery order. Total traffic stays the same. Bursts may
need more polls, and a large encrypted transfer can now process at most
32 full records per turn. Message costs still vary with decompression,
rendering data and viewer count. Multiple busy peers can each contribute
work ahead of the waiting key. Wall-clock latency and sustained throughput
on live sockets remain unmeasured.

== The first encrypted record can be empty

Moving plaintext off the stack introduced a setup regression. The pipe test
sent a valid 20-byte encrypted record with zero bytes of plaintext immediately
after the transport handshake. Before the fix the server closed the connection.
The buffer had never held data, so reserving zero bytes left the decoder
without a destination. An empty record later in the session could succeed
because an earlier message had already allocated storage.

The server now requests at least one byte of capacity. The buffer allocator
starts at 256 bytes, and the 64 KiB limit stays in force. The decoder still
authenticates the record and charges one unit of work. The test observes
an open, quiet pipe, then completes protocol negotiation and two ping
exchanges. This checks continuity across the empty record. TCP listener
tests were blocked by the sandbox.

#pagebreak()
= Keeping a frame alive for paused viewers

A 4096 × 4096 RGBA image occupies 64 MiB. During a raster update, the
scene holds the committed image and a writable pending image. If any viewer
was still reading the committed image, the server previously made a third
image at commit time. All paused viewers shared that one copy. Removing
it saved about 64 MiB at peak in a four-viewer pipe experiment.

== Ownership and delivery

The scene now stores a reference count alongside each raster allocation.
Each replay takes a reference to the committed pixels and remembers the
original stride. A subsequent commit or resize releases the scene’s reference.
The old pixels remain readable until the last replay finishes encoding or
detaches. The output queues own the encoded bytes, so a replay can release
its pixels before the viewer acknowledges the commit.

This also removes the separate search for paused viewers before each
raster replacement. Pixel writes still target the pending image. The
protocol, tile selection and acknowledgement rules are unchanged.

== Measuring the replacement

A temporary harness used the raw pipe helpers from `tests/test_server.c`
and an optimized build (`-O2`). The plugin wrote the bottom-right pixel
and committed three times, changing its red value each time. The second
update copied the first image into a fresh buffer, touching the full image.
After commit two, four viewers attached with the default payload limit.
Each read its geometry and then stopped reading. The control omitted the
viewers. Each cell below reports the median of 18 fresh processes, nine
per build in separate batches and nine alternating the builds.

#table(
  columns: (1fr, auto, auto, auto, auto),
  align: (left, right, right, right, right),
  stroke: none, inset: 5pt,
  fill: (_, y) => if y == 0 { rgb("#dcecee") } else if calc.even(y) { rgb("#f2f6f7") },
  [*Paused viewers*], [*Peak before*], [*Peak now*], [*Commit before*], [*Commit now*],
  [0], [131.0 MiB], [131.0 MiB], [5.04 ms], [5.41 ms],
  [4], [203.8 MiB], [139.8 MiB], [71.24 ms], [0.031 ms],
)

Peak resident memory comes from `getrusage(RUSAGE_SELF)` after commit
three, including the pipe fixture and output queues. The monotonic clock
covered the third commit send and its synchronous server step. The tile
had already been processed. With four viewers that interval ranged from
60.705 to 129.527 ms before and from 0.021 to 0.076 ms afterward.
With no viewers the server frees the old allocation during that step.
The control timings overlap and give no evidence of a speedup.

== Limits and checks

The last reader still pays the cost of releasing the allocation. Viewers
paused on different generations can keep multiple full images alive. Each
allocation adds a counter, and each replay updates it twice. The counter
relies on single-threaded scene access. The experiment excludes network
latency, encryption and the time to finish draining those queues.

The scene test verifies that two readers share the same address and that
the original bytes survive replacement and scene destruction. The pipe
test disconnects a spectator during the first replay and resizes during
the second. It checks the last pixel of each image and requires the new
geometry to arrive after the second commit.

#pagebreak()
= Staging a complete shared-memory replacement

The image plugin can supply a whole RGBA surface in shared memory. The
web plugin uses BGRA. When the first raster write of a frame covers the
whole surface, copying the previous pixels into staging wastes a full
image copy. Previously the server also held a separate copy of the input
rectangle until painting finished. With a 4096 × 4096 surface this meant
three concurrent 64 MiB allocations inside the server.

The server now reads a complete four-channel replacement into a private
reference-counted allocation. It skips source row padding and swaps red
and blue in place for BGRA. The allocation becomes the pending raster
only after all reads succeed. A short read followed by end of file
discards the allocation. A paused viewer can still read the old frame.
The server continues to copy from the producer at submission time, so
later changes to the backing file cannot alter the submitted image.

== Scene measurements

A temporary C harness linked the optimized scene object (`-O2`). It
filled a 4096 × 4096 committed image, retained four references to simulate
paused readers and wrote a separate packed image to a Linux memory file.
It timed one call to `n2t_scene_shm_damage` with the monotonic clock,
then committed and checked both generations. Peak process RSS came from
`getrusage` after commit. The input file was never mapped into the process.
Each cell reports the median of 12 fresh processes per build and format,
alternating which build ran first.

#table(
  columns: (1fr, auto, auto, auto, auto),
  align: (left, right, right, right, right),
  stroke: none, inset: 5pt,
  fill: (_, y) => if y == 0 { rgb("#dcecee") } else if calc.even(y) { rgb("#f2f6f7") },
  [*Format*], [*Peak before*], [*Peak now*], [*Read and stage before*], [*Read and stage now*],
  [RGBA], [194.1 MiB], [130.1 MiB], [125.63 ms], [57.44 ms],
  [BGRA], [194.1 MiB], [130.1 MiB], [157.81 ms], [79.00 ms],
)

The 64 MiB reduction matches the removed temporary image. Timing varies
with host load. For BGRA the ranges overlap at 106.49–224.29 ms before
and 55.36–149.29 ms afterward. This experiment excludes viewer queues,
transport and display latency. The four references model pixel lifetime
only. Partial rectangles, RGB input and frames with earlier raster writes
still use temporary storage.

The padded BGRA test truncates the second row, retries successfully,
then truncates the file again before a second submission. It verifies
that both failures preserve the appropriate image, checks the committed
damage bounds and reads the old pixels after scene destruction.

#pagebreak()
= Returning to the original size during replay

A slow viewer could retain an obsolete image indefinitely after two
resizes. The server clears the retained raster whenever either dimension
changes. The GUI makes the same decision from the configurations it
receives. During raster replay, the server delays configuration messages
until the old commit so that every tile fits the viewer’s surface.
Previously, it remembered only that a configuration was pending. When
the final dimensions matched the original ones, the viewer saw no
dimension change and kept the old pixels. A later commit containing
only drawing commands or no layer updates could leave those pixels
visible.

== Reproduction and control

The raw pipe test in `tests/test_server.c` negotiates a 30-byte payload
limit. Each 256 × 256 replay therefore requires 65,536 single-pixel
messages, exceeding the 1 MiB output threshold. While the second replay
is paused, the producer doubles the scale, reduces the height to four
and finally restores the initial scale and sets the final dimensions.
A ping exchange confirms that the server processed all three changes
before the viewer drains the tiles.

The table lists the dimensions in configuration messages received after
commit 2 and before the next ACK. The original build failed the assertion
for the intermediate height. A separate run against the original server
objects confirmed the single final configuration in both cases.

#table(
  columns: (1fr, 1fr, 1.6fr),
  stroke: none, inset: 5pt,
  fill: (_, y) => if y == 0 { rgb("#dcecee") } else if calc.even(y) { rgb("#f2f6f7") },
  [*Final size*], [*Before*], [*After*],
  [8 × 4], [8 × 4], [8 × 4],
  [256 × 256], [256 × 256], [256 × 4 then 256 × 256],
)

The test checks the last pixel of both generations and the order of
tiles, commits and configurations. Commit 3 carries no replacement
pixels. The test verifies the wire sequence. The effect on retained
pixels follows from the dimension check in `n2t_gui_renderer_configure`.
This experiment did not capture a displayed frame.

== Bounded state and cost

Each replay records its original width and height and keeps the most
recent configuration with different dimensions. A scale change alone
cannot trigger raster invalidation. If the final size would conceal a
resize, the server sends that saved configuration immediately before
the final one. The extra message costs 24 protocol bytes, including
the 12-byte header. All other cases still require at most one deferred
configuration. Memory use per attachment is independent of the number
of resizes. The old replay still runs to completion, so a slow link can
delay the correction. The change leaves credit and snapshot rules intact.

#pagebreak()
= Encrypted replay during a resize

A one-pixel tile costs 42 bytes in the n2t stream. Sealing each tile
individually added a four-byte length and a 16-byte authentication tag
per tile. The encrypted transport defines an ordered plaintext stream,
so multiple complete tiles can share one authenticated record. WebSocket
keeps its separate requirement of one n2t frame per binary message.

== Measurement

The encrypted pipe test in `tests/test_server.c` counts record lengths,
including the length fields, for the server-to-viewer raster traffic.
It opens each record, feeds the plaintext to the frame reader and checks
tile coordinates and RGBA bytes. Both builds ran the same test against
their respective server objects. The table excludes control messages,
the producer leg and any TCP overhead.

#table(
  columns: (1.45fr, 1fr, 1fr, 1fr, 1fr),
  stroke: none, inset: 5pt,
  fill: (_, y) => if y == 0 { rgb("#dcecee") } else if calc.even(y) { rgb("#f2f6f7") },
  [*Workload*], [*Records before*], [*Records after*], [*Bytes before*], [*Bytes after*],
  [Paused snapshot], [65,536], [43], [4,063,232], [2,753,372],
  [Sparse update], [2], [1], [124], [104],
)

The first viewer negotiates a 30-byte payload limit. A 256 × 256
snapshot crosses the 1 MiB queue threshold even after batching. The
owner shrinks the surface to 8 × 4 before the viewer drains the tiles.
The viewer receives the original final pixel, commit 1 and then the
resize. The measured 32.2% saving reflects an extreme payload limit.

A second viewer joins at the default limit and acknowledges commit 2.
The owner writes one pixel in each of two opposite corners. Both tiles
fit in a single record, saving 20 bytes on commit 3. Neither workload
changes the number of tiles or their plaintext bytes.

== Queue accounting and limits

The server uses the existing frame writer to gather up to 65,536
plaintext bytes. The output threshold includes the pending record and
its overhead. The server seals the batch before a larger tile would
overflow it, before the commit, and whenever replay yields. It never
waits for future updates to fill a record. The number of partial records
depends on how much the transport accepts at each write.

A receiver must obtain the entire record before it can authenticate the
first tile. An isolated tile still incurs the full record overhead.
These measurements establish byte savings on pipes. They leave the
effect on live TCP input latency and time to display a resize open.

#pagebreak()
= Encrypted input on the plugin leg

The server can receive a group of keys in one encrypted record, then
forward every key to a plugin in a separate record. Each 19-byte key
frame used another 20 bytes for its record length and authentication
tag. The server already attempted one transport write per client per
turn. Combining records within that write reduces transmitted bytes
and authentication operations.

== Measurement

The pipe test `input_burst` in `tests/test_server.c` connects an
encrypted plugin to two viewers. One encrypted viewer sends 97 keys
in two records, with a header split between records. A raw viewer
sends one competing key. The test counts the lengths of records
received by the plugin and authenticates them before checking event
order and content. A separate pointer move generates a source
identification frame followed by the event on the same connection.

#table(
  columns: (1.45fr, 1fr, 1fr, 1fr, 1fr),
  stroke: none, inset: 5pt,
  fill: (_, y) => if y == 0 { rgb("#dcecee") } else if calc.even(y) { rgb("#f2f6f7") },
  [*Workload*], [*Records before*], [*Records after*], [*Bytes before*], [*Bytes after*],
  [98 keys], [98], [4], [3,822], [1,942],
  [Pointer move], [2], [1], [98], [78],
)

These counts cover only server-to-plugin traffic. Both builds delivered
the competing key after at most 32 burst keys. The revised server
saved 49.2% on the key workload and 20.4% on the pointer move.
A zero-timeout poll found the pointer output readable immediately
after the turn that processed the move.

== Boundaries and latency

The server groups complete key, text, scroll and pointer frames,
including pointer source metadata, in its existing writer. It seals
pending input before unrelated messages and before the transport write.
No timer waits for additional input. A lone key still costs 39 bytes.

A receiver must authenticate the whole record before acting on its
first key. The 4 KiB grouping limit bounds how much subsequent input
can accompany that key. It is a design choice, smaller than the 64 KiB
raster limit. Larger individual text frames keep the existing streaming
path. A regression test sends three 1,500-byte text strings together
and checks that the first two share one record and the third starts
another.

The sandbox denied TCP and Unix listener creation. Pipe measurements
leave live network latency, packet counts and event loop wakeups
unmeasured.

#pagebreak()
= Input while a viewer stops reading

An encrypted viewer can keep typing while its display stream is full.
Each key wakes the server to forward input to the plugin. Previously,
each of these turns also retried the blocked raster write, even though
`poll` had already checked that output descriptor for space.

== A paused snapshot and 128 keys

The `test_encrypted_replay` case in `tests/test_server.c` reads the
geometry and title of a 256 × 256 surface, then leaves the remaining
snapshot in the pipe and server queue. The viewer sends one encrypted
key per turn. After each send, the test checks the raw plugin's pipe
with a zero-timeout poll before decoding the key and checking its
position in the sequence. Finally the viewer drains the snapshot and
checks the pixels, commit and deferred resize.

For each build, a temporary linker wrapper around
`n2t_transport_write` counted all calls and returns of `-EAGAIN`
during the key loop. The counts include the test peer's sends.
A separate count restricted to writes larger than 65,536 bytes
isolated the queued replay from the small key messages.

#table(
  columns: (2fr, 1fr, 1fr),
  stroke: none, inset: 5pt,
  fill: (_, y) => if y == 0 { rgb("#dcecee") } else if calc.even(y) { rgb("#f2f6f7") },
  [*During the key loop*], [*Before*], [*After*],
  [All write attempts], [384], [256],
  [Replay attempts], [128], [0],
  [Returns of `-EAGAIN`], [128], [0],
  [Keys readable in the same turn], [128], [128],
)

Both runs delivered the full snapshot in 43 encrypted raster records
totalling 2,753,372 bytes. The savings came from removing one failed
transport call per key. The 128 input turns still took place.

== Readiness and latency

The server now retries a queued write when its descriptor reports
`POLLOUT`. A queue that was empty when the poll began had no write
interest, so the server still tries newly generated output immediately.
It continues sealing encrypted input and checking replay limits even
when a write must wait.

Space may become available between the poll and the write phase.
In that case a backlog can wait until the next poll. The pipe test
measures delivery in loop turns and leaves wall-clock latency and TCP
readiness thresholds unmeasured. The sandbox denied listener creation.

#pagebreak()
= Room policy on reconnect

A viewer that stayed connected learned when the session owner locked
the room. A viewer that joined the same room later received geometry
first and missed the lock. The server still rejected input. In the GUI,
however, the first configuration of a focused window with a valid output
size could trigger both a focus event and a resize request. Both failed.

== Ordering the snapshot

On a new membership the server now sends the current `SHARE_POLICY`
before traversing the scene, including when the room has no surfaces yet.
The message carries the room lock and resize rule. A viewer's private
read-only request stays local to that attachment. Existing members
already receive policy changes, so repeating the attach request does
not repeat the message.

The replay uses the existing sharing capability and adds a 12-byte
header and two payload bytes for a non-default room. Writable rooms
with active-client resizing retain their previous startup sequence.
This relies on the viewer starting unlocked, as the GUI does on a
fresh connection and when leaving a session.

== A locked terminal window

A temporary raw pipe probe linked against each server build made ten
fresh viewer connections to one locked room with active-client resizing.
The room held one 8 × 8 surface with an empty title and no committed
frame. The peer followed the GUI's first-configuration decision for a
focused 800 × 600 window. It sent focus and resize only when it had
received no lock, and checked both error replies in that case.

#table(
  columns: (2fr, 1fr, 1fr),
  stroke: none, inset: 5pt,
  fill: (_, y) => if y == 0 { rgb("#dcecee") } else if calc.even(y) { rgb("#f2f6f7") },
  [*Per attachment*], [*Before*], [*After*],
  [Viewer to server], [50 B], [13 B],
  [Server to viewer], [84 B], [54 B],
  [Rejected requests], [2], [0],
  [Both directions], [134 B], [67 B],
)

All ten trials per build gave the same counts. They include n2t headers
and payloads from session attach through the last response, excluding
handshake and transport framing. The plugin received no input in either
case. The probe models GUI behavior without running SDL. A viewer that
already suppresses input pays the extra policy bytes without these
savings. Live socket latency remains unmeasured.

The regression in `tests/test_server.c` received geometry where it
expected policy before the fix. It now checks ordering after disconnect,
key rejection while locked, key delivery after unlocking, and a private
read-only reattachment. A second case checks an initially empty room
locked by server configuration.

= Choosing the right tree on reconnect

Embedding the original session root under a newer surface promotes
the outermost parent to session root. The server previously replayed
top-level trees in creation order. An unrelated older tree could then
receive the first configuration, which the default GUI uses to choose
its window contents and direct initial focus and resize requests.
The server now visits the recorded session root first and preserves
creation order for the remaining trees.

== A selected subtree behind a large raster

A viewer can also name a surface explicitly. During session discovery
the GUI skips placements addressed to other surfaces until it receives
the selected surface's configuration. A large ancestor frame could
delay that configuration while placements continued down the wire.
Even a second copy from an explicit surface attachment could arrive
too early. The viewer could retain the child but lose its link to
the grandchild.

The server now queues each initial configuration during tree traversal.
A flag suppresses the matching configuration when the initial snapshot
runs. Each deferred surface can therefore add 24 bytes to the queue
above the raster high-water mark. Titles and frames still wait, the
hard output limit still applies, and the frame credit rules are unchanged.

== Wire observations

A raw pipe probe reconnected after surface 3 became the parent of
surface 1. Surface 2 remained independent. The viewer requested the
session and then surface 1, which contained surface 4 and its child 5.
The 768 × 768 parent raster occupied 2,304 uncompressed tiles at a
1,050-byte payload limit. Five repetitions per build gave identical
counts within each build.

#table(
  columns: (2fr, 1fr, 1fr, 1fr),
  stroke: none, inset: 5pt,
  fill: (_, y) => if y == 0 { rgb("#dcecee") } else if calc.even(y) { rgb("#f2f6f7") },
  [*Observation*], [*Original*], [*Root first*], [*Both fixes*],
  [First configured ID], [2], [3], [3],
  [Tiles before ID 1 configuration], [2,304], [2,304], [988],
  [Placements of ID 5 after ID 1 configuration], [0 of 2], [0 of 2], [2 of 2],
)

All three builds sent 2,447,278 bytes per trial including n2t headers
and a diagnostic pong, excluding negotiation. The regression test
checks delivery order, tile coordinates, titles and commits. The probe
models the GUI's selection rule from message order. It does not measure
presentation time or exercise a live network. Explicit attachment still
repeats placements, and earlier geometry can prompt input before a
subtree has finished rendering.

#pagebreak()
= Encoding replay tiles in the output queue

For a 1920 × 1080 RGBA snapshot the server used to copy 8,294,400
uncompressed pixel bytes into temporary tile payloads and then copy
them again into the frame writer. The largest temporary payload could
approach the 1 MiB replay threshold. Small payload limits traded that
peak for repeated allocations.

The server now reserves the complete frame in the writer after deciding
whether to seal the preceding encrypted record. It obtains the output
address after reservation, since growth or compaction can move the
queue. The generated header and tile encoders write into adjacent
ranges. Only after both lengths match does the writer expose the frame.
The source is always separate storage owned by the retained image, row
packer or compressor. This specialized append path assumes a raster
opcode and either zero flags or Zstd. Other messages continue through
the general frame writer.

== Cost per snapshot

A temporary C probe built with `-O2` called `replay_pixels` on a raw
connection and cleared the queue after each yield, retaining capacity.
The image byte at index $i$ was $floor(i / 32) mod 256$. The probe
timed runs with `CLOCK_PROCESS_CPUTIME_ID`, including commit encoding
and excluding image setup. Each row gives the median of eight fresh
processes per build, alternating which build went first. The runs used
64, 64, 32 and 16 snapshots per process respectively. Separate single
snapshots matched byte for byte including the final commit.

#table(
  columns: (1fr, auto, auto, auto),
  align: (left, right, right, right),
  stroke: none, inset: 5pt,
  fill: (_, y) => if y == 0 { rgb("#dcecee") } else if calc.even(y) { rgb("#f2f6f7") },
  [*Payload limit and codec*], [*CPU before*], [*CPU after*], [*Wire bytes*],
  [16 MiB, raw], [2.712 ms], [1.887 ms], [8,294,724],
  [65,562 B, raw], [1.903 ms], [1.603 ms], [8,299,550],
  [1,050 B, raw], [2.510 ms], [1.837 ms], [8,622,740],
  [16 MiB, Zstd], [17.595 ms], [19.345 ms], [261,084],
)

At the default limit without compression, median peak resident memory
from `getrusage` fell from 13.53 to 12.43 MiB for the whole probe.
At 1,050 bytes it rose from 11.55 to 11.73 MiB. The smaller allocations
give no evidence of a general memory saving at every limit.

== Compression and limits

Zstd retained its scratch buffer and saved far fewer copy bytes.
A second comparison with twelve processes per build and 32 snapshots
each gave 17.885 and 18.528 ms respectively. The ranges overlapped
(15.573–22.701 and 14.740–21.330 ms). Both medians were slower with
the new path, so a compression regression remains possible. The probe
excludes socket I/O, transport wrapping and viewer rendering.

The encrypted pipe regression queues a compressed 32 × 32 tile followed
by eight raw rows in one record. The second append grows the queue.
The test decodes both tiles, checks all pixels and verifies that the
commit follows separately.

#pagebreak()
= Decoding a replacement image into staging

A producer sending one compressed 2048 × 2048 RGBA tile could leave
three 16 MiB images resident during an update. The scene held the
committed image, the decoder filled a temporary image and the first
paint copied the committed pixels into staging before overwriting
every row.

The decoder now allocates the future staging image when the first
raster write covers the current surface at the origin with tightly
packed RGBA8 or BGRA8 rows. Only an exact decode transfers ownership.
Shared memory and compressed input use the same in-place BGRA conversion
and damage recording. The previous image stays available to paused
readers. Partial tiles, padded rows, RGB8 and writes to existing staging
still use the general decode path. A full paint also skips the copy of
the previous frame, including for uncompressed input.

== Cost of one replacement

A temporary C probe built with `-O2` timed the server's `raster` call
using `CLOCK_PROCESS_CPUTIME_ID`. Input byte $i$ was
$floor(i / 32) mod 256$. The probe compressed the input before timing,
filled the old image with sevens and held a reference across commit.
After timing it checked every byte of both images. This pattern has
equal red and blue channels, so a separate pipe test used unequal
channels to verify conversion. That test also checked padded rows,
visibility only after commit and rejection of a short decoded image.

#table(
  columns: (1fr, auto, auto, auto, auto),
  align: (left, right, right, right, right),
  stroke: none, inset: 4pt,
  fill: (_, y) => if y == 0 { rgb("#dcecee") } else if calc.even(y) { rgb("#f2f6f7") },
  [*Input*], [*CPU before*], [*CPU after*], [*RSS before*], [*RSS after*],
  [LZ4 RGBA], [36.07 ms], [13.61 ms], [50.80 MiB], [34.64 MiB],
  [LZ4 BGRA], [43.25 ms], [17.96 ms], [50.70 MiB], [34.74 MiB],
  [Zstd RGBA], [58.92 ms], [36.27 ms], [51.51 MiB], [35.68 MiB],
  [Zstd BGRA], [64.28 ms], [41.69 ms], [51.52 MiB], [35.57 MiB],
)

Each cell reports the median of ten fresh processes with alternating
build order. Peak RSS from `getrusage` includes input preparation.
The decoded size equals the 16 MiB protocol ceiling. Smaller negotiated
limits may require multiple tiles and lose the direct staging benefit.
The probe excludes network transport and viewer replay.

== Replay context experiment

A separate prototype reused one level-one Zstd compression context
per server. With the preceding 1080p pattern, median CPU per snapshot
fell from 16.08 to 12.13 ms at a 4,122-byte payload limit but rose
from 19.85 to 20.17 ms at the default limit. These exploratory medians
cover four processes per build, ten small-limit or twelve default-limit
snapshots per process. Single snapshots matched byte for byte. The
mixed timing results and extra retained workspace led me to leave
context reuse out of this change.

#pagebreak()
= Replacing an image in two horizontal bands

The first tile of a new frame used to copy the entire committed image
into staging even when it immediately replaced half the rows. A compressed
tile also occupied a temporary decoded buffer. On the single server thread,
both copies consumed time before another peer's input could be dispatched.

For the first full-width band the scene now copies only the rows above
and below the write. A fresh surface keeps transparent pixels there.
Packed compressed RGBA8 and BGRA8 bands decode into their final row
positions in a private allocation. Shared-memory reads can do the same
even with source padding because each read can omit the padding.
Conversion touches only newly written rows. The allocation becomes
pending only after all reads or the exact decode succeed.

== CPU cost through commit

A local C probe called the server raster handler twice on a 2048 × 2048
RGBA8 surface. It submitted the bottom half first and the top half second.
Each 8 MiB band used the low byte of the byte index divided by 32
with integer division before truncation. Both bands used the same input.
The probe retained the previous image filled with byte value 7 to
simulate a paused viewer. After commit it checked every byte of both
revisions. Compression of the input and these checks were outside the
timed interval.

#table(
  columns: (1fr, auto, auto, auto, auto),
  align: (left, right, right, right, right),
  stroke: none, inset: 4pt,
  fill: (_, y) => if y == 0 { rgb("#dcecee") } else if calc.even(y) { rgb("#f2f6f7") },
  [*Input*], [*First before*], [*First after*], [*Both before*], [*Both after*],
  [Raw], [18.67 ms], [15.44 ms], [20.34 ms], [16.99 ms],
  [LZ4], [28.08 ms], [16.57 ms], [36.21 ms], [26.42 ms],
  [Zstd], [37.00 ms], [25.35 ms], [55.76 ms], [45.32 ms],
)

The columns give median process CPU time across ten fresh processes
per build and input with alternating build order and `-O2`. The first
interval ends after the first handler returns. Both includes the first
interval and ends after scene commit. These measurements exclude transport,
viewer replay and actual input queueing delay.

== Failure and memory costs

For compressed bands the first write avoids an 8 MiB temporary and
16 MiB of copying in this workload. The second write still needs scratch
space to protect pending pixels against a short decode. Median process
peak RSS changed by less than 0.1 MiB for each input. A failed first
band can now allocate space for a whole surface before failure is known.
Narrow writes still seed the full image when a prior raster exists.

The server test delays an ACK to force a snapshot after a middle-row
BGRA update, checks both unchanged rows, then checks a one-row delta
and a short decode. The scene test truncates a padded shared buffer
during setup, retries the failed lower-row update, replaces the upper
row with a raw tile and verifies the retained original after destruction.

#pagebreak()
= Key delivery during a compressed raster burst

The read loop allowed a peer 64 reads of at most 64 KiB each. A plugin
could fit eight 1 MiB bands and a ping in less than 800 bytes after
compression. The message count also fell below the limit for wrapped
connections. When the plugin was visited first, its pong reached the
plugin before the key from a viewer already readable at the same poll.

== Scheduling by decoded size

The server now yields after the message that brings a producer's
estimated raster work to 4 MiB in one turn. This matches the upper
bound on raw input bytes per turn. The estimate uses the larger of
decoded source bytes and destination RGBA bytes for a tile. Shared
memory damage counts its RGBA area. On the first write over a committed
image, the estimate includes the full destination since staging preserves
unwritten pixels. The estimate can overcount an update discarded during
a resize.

Raw input resumes at the next header. WebSocket frames left in the
receive buffer and authenticated plaintext left in an encrypted record
reuse the existing deferred input path. Neither requires another write
from the producer. Commit and acknowledgement rules are unchanged.

== Time until the plugin receives a key

A local probe used two pipes per peer and a single server thread.
The raw viewer connected first. The plugin queued eight Zstd bands of
1024 × 256 RGBA pixels filled with byte value 7 and a final ping in
one write. The encrypted case used one record. Timing started immediately
before sending the viewer's key. The probe recorded elapsed monotonic
time on reading the complete key and again after reading both key and
pong. These are medians across 20 fresh processes per build and transport
at `-O2`, reversing build order on alternate pairs.

#table(
  columns: (1fr, auto, auto, auto, auto, auto),
  align: (left, right, right, right, right, right),
  stroke: none, inset: 4pt,
  fill: (_, y) => if y == 0 { rgb("#dcecee") } else if calc.even(y) { rgb("#f2f6f7") },
  [*Plugin*], [*Burst*], [*Key before*], [*Key after*], [*Both before*], [*Both after*],
  [Raw], [732 B], [9.82 ms], [5.44 ms], [9.82 ms], [9.42 ms],
  [WebSocket], [786 B], [9.31 ms], [5.50 ms], [9.31 ms], [9.41 ms],
  [Encrypted], [752 B], [9.33 ms], [5.92 ms], [9.33 ms], [10.68 ms],
)

The key arrived earlier on all three transports. Finishing both responses
took longer in the encrypted case. Yielding adds loop turns and can defer
a following commit. The interval excludes commit, viewer replay and
network delay. The regression test checks order, then commits and verifies
all 16 replay tiles. Timing is outside the pass criteria.

The budget applies separately to each producer. One large tile, a
shared-memory read or a copy of a large committed image can still occupy
the server for more than a typical turn. The measurements cover compressed
input only and do not establish a bound on interactive latency.

#pagebreak()
= Small changes inside distant browser tiles

The web plugin marks a 64 × 64 tile for even a one-pixel invalidation.
The server already avoided sending the gap between distant tiles, but
both tiles still travelled in full. An ACK of the previous image gives
the server a way to identify unchanged edges inside each tile.

== Measured raster traffic

A local pipe probe sent two raw RGBA tiles at (0, 0) and (448, 448)
on a 512 × 512 surface. After the initial snapshot, the producer flipped
one alpha byte in each tile, repeated both tiles unchanged, then painted
a solid 16 × 16 square in each. The viewer acknowledged each commit
before the next update. The backgrounds were either all zero or
pseudorandom bytes from a fixed seed. The probe counted headers and
payloads at the viewer with the default payload limit. Each entry
excludes one common 20-byte commit.

#table(
  columns: (1fr, auto, auto, auto),
  align: (left, right, right, right),
  stroke: none, inset: 4pt,
  fill: (_, y) => if y == 0 { rgb("#dcecee") } else if calc.even(y) { rgb("#f2f6f7") },
  [*Viewer and background*], [*Two pixels*], [*Repeat*], [*Two squares*],
  [Raw, either], [32,844 → 84], [32,844 → 0], [32,844 → 2,124],
  [Zstd, flat], [126 → 84], [126 → 0], [314 → 114],
  [Zstd, noise], [32,844 → 84], [32,844 → 0], [32,844 → 114],
)

The initial snapshot size stayed the same in each comparison.
The producer still sent 32,844 raster bytes per update. These counts
measure only the second leg and exclude transport framing.

== Cost and correctness

The server holds a reference to the previous image during commit.
The first viewer eligible for a delta triggers the comparison. The
server skips matching top and bottom rows and finds the outermost
changed columns across the remaining rows. It shares those bounds
across viewers, then applies each viewer's tile limit. An unchanged
region disappears. Even an empty update carries a commit and consumes
a credit. A two-viewer regression test withholds one ACK and checks
that this viewer receives the full image for the identical repaint.

Comparison covers regions of 4 to 256 KiB each, at most eight per
commit. The range leaves small writes alone and limits scanning on
large replacements. A crop can move a compressible patch below the
usual 4 KiB threshold. For affected regions the server tries Zstd
from 64 bytes when the viewer can accept a 4 KiB tile. The same
minimum saving of one eighth applies.

Scanning and smaller compression attempts add CPU work. This probe
did not measure latency. A single rectangle still includes any
unchanged pixels between changes inside it, and compressed size
can vary with content. The limits are engineering choices.

#pagebreak()
= Compressed replay on a full viewer pipe

A full display stream can delay keys travelling in the opposite direction.
The earlier readiness check avoided retrying a blocked write. The server
still refilled the replay queue when its encoded length was below 1 MiB.
For an image of mostly identical pixels, each key could trigger another
megabyte of raw compression work while the viewer took no output. When
the viewer appeared before the plugin in the client list, that work ran
before the plugin write.

== Scheduling rule

Once a client has queued bytes, the flush routine now waits for a
successful write before resuming deferred replay. A partial write counts
as progress. A missing write readiness event, a would-block result or
an interrupted write leaves the previous batch queued for the next poll.
New queues still get an immediate write attempt. This preserves the
order of queued bytes, the replay offset and the original frame credit.

== Local pipe measurements

The regression test attaches a raw viewer with remote Zstd replay to
a 1024 × 2048 zero-filled RGBA surface. The payload limit fits one
4096-byte row and its 26-byte tile prefix. The test fills the display
pipe before attachment, sends a ping, forwards four keys in separate
turns, then sends a second ping. It checks plugin readability in each
key's turn, adjacent ping replies, all 2048 decoded rows in order and
the final commit. The earlier server inserted tiles between the replies.

A temporary variant accepted both reply positions and counted calls to
`n2t_compress_zstd` with a linker wrapper. Times use a monotonic clock.
The table gives medians over 20 processes per build, alternating the
order of the two builds in successive pairs.

#table(
  columns: (2fr, 1fr, 1fr),
  stroke: none, inset: 5pt,
  fill: (_, y) => if y == 0 { rgb("#dcecee") } else if calc.even(y) { rgb("#f2f6f7") },
  [*Measurement*], [*Before*], [*After*],
  [Compression calls during four keys], [955], [0],
  [Raster bytes queued during four keys], [54,435], [0],
  [Rows ahead of second reply], [1,707], [254],
  [Four key sends through plugin reads], [16.97 ms], [0.079 ms],
  [Drain after second ping through commit], [32.84 ms], [62.80 ms],
  [Attach request through commit], [68.13 ms], [68.01 ms],
)

The drain includes reading the pipe filler and verifying every row.
Deferring compression shifts work into that interval and keeps the
retained image alive until encoding finishes or the viewer detaches.
The complete snapshot still travels. Timing includes local test harness
costs and excludes network delay. These measurements cover a highly
compressible image and a fully blocked viewer. The initial batch and
refills after even a small successful write can still delay other clients.

#pagebreak()
= Partial writes with two active viewers

The previous experiment left a scheduling problem. Freeing just 4 KiB
on each of two viewer pipes let both viewers start another compression
batch before the plugin received a waiting key. The server compressed
504 rows in that interval.

== Scheduling change

The server now attempts all eligible client writes before resuming
deferred replay. This keeps the plugin write ahead of refills regardless
of client list order. It costs one extra traversal of the client list.

A second change limits repeated work on a slowly draining stream. When
a paused replay saved at least half the 1 MiB budget through compression,
the server records the byte position at the end of its encoded batch.
That view resumes once the transport has accepted bytes through this
position. Each surface has its own position. New control messages can
follow the batch without extending the wait. The threshold is a heuristic.
For raw output the queue length already limits the size of the refill.

== Pipe measurements

The extended regression test uses the same zero-filled image and row
limit as the preceding experiment. Two viewers alternate four keys
while both pipes are full. Each pipe then releases 4 KiB before the
fifth key. The test checks immediate plugin readability, three adjacent
ping replies per viewer and both complete images and commits. Previously
the third reply followed another 252 rows on each stream.

A temporary variant allowed either reply position and wrapped the Zstd
and transport write functions. A second run freed 16 KiB per pipe,
enough to accept both initial batches in full. Times are monotonic
medians over 20 processes per build per condition with alternating
build order. Key timing starts before sending the fifth key. The
plugin write ends when the server write call returns successfully.

#table(
  columns: (2fr, 1fr, 1fr),
  stroke: none, inset: 5pt,
  fill: (_, y) => if y == 0 { rgb("#dcecee") } else if calc.even(y) { rgb("#f2f6f7") },
  [*Measurement*], [*Before*], [*After*],
  [4 KiB free, calls before plugin write], [504], [0],
  [4 KiB free, key to plugin write], [5.742 ms], [0.022 ms],
  [4 KiB free, key through plugin read], [5.753 ms], [0.025 ms],
  [4 KiB free, setup through both commits], [84.43 ms], [76.08 ms],
  [16 KiB free, calls before plugin write], [508], [0],
  [16 KiB free, key to plugin write], [4.879 ms], [0.025 ms],
  [16 KiB free, key through plugin read], [4.886 ms], [4.706 ms],
  [16 KiB free, setup through both commits], [68.13 ms], [66.06 ms],
)

With 16 KiB free the same 508 calls ran after the plugin write. The
synchronous harness reads only after the server turn returns. A separate
plugin can read earlier, but the next input can still wait for both
refills. Setup includes viewer negotiation and draining includes pixel
verification. Timings vary with host load. Waiting for the batch can
reduce overlap between compression and transport. These local runs
do not establish a throughput gain or measure network latency.
