#set page(paper: "a4", margin: 22mm)
#set text(size: 10.5pt)
= Socket setup costs in the native transport layer

A Unix stream pair exposed a setup failure before any protocol bytes
could travel. The sandbox permitted `socketpair`, but denied
`getsockname` with `EPERM`. The library asked the kernel to identify
each endpoint as though it had come from a caller. The constructor
therefore failed and the SDK skipped its queued input and descriptor
transfer test.

== Which facts can a constructor reuse?

The transport now tracks how it obtained the socket during construction.
A new Unix stream socket has a known family, type and default ancillary
options. An imported socket or a connection accepted from a caller's
listener still needs validation and the existing handling of
`SO_PASSPIDFD`. Every TCP stream still gets `TCP_NODELAY`.
The table counts eliminated calls by inspection on Linux with atomic
socket flags and `SO_PASSPIDFD` available, assuming successful setup.

#table(
  columns: (2fr, 1fr, 1fr),
  align: (left, center, center),
  table.header([*Construction path*], [*Flag reads*], [*Other calls*]),
  [Unix pair, both ends], [4], [6],
  [Unix outbound], [4], [3],
  [TCP outbound, including WebSocket and encrypted TCP], [4], [0],
  [Unix or TCP listener], [2], [0],
  [Unix or TCP accept via `accept4`], [2], [0],
  [Imported descriptors, SSH and stdio], [0], [0],
)

Each redundant flag check read both descriptor and file status flags.
Outbound sockets previously went through this twice. The other calls
queried family and type and disabled an already inactive option.
Reusing creation flags depends on keeping nonblocking and close-on-exec
flags together. The fallback configures them explicitly. A test build
forcing this fallback passed the socket-pair tests.

== Measuring the flag checks

The original constructor failed here, so a direct timing comparison
would mix failure and success. A local C harness compiled with `cc -O2`
timed creation and destruction of both endpoints using
`CLOCK_PROCESS_CPUTIME_ID`. The control added `F_GETFD` and `F_GETFL`
on each endpoint immediately after construction. After 100 warm-up
batch pairs, 1,000 pairs alternated execution order, with 128 lifecycles
per batch. Median batch means were 4.957 µs per lifecycle with the checks
and 4.204 µs without them. The median paired saving was 0.776 µs
(interquartile range 0.726–0.830 µs). The control also includes descriptor
access and flag tests. These measurements cover local CPU cost only.
The wire exchange and round-trip count remain unchanged.

== Verification limits

Normal and address/undefined-behavior sanitizer runs covered socket pairs,
descriptor passing, queued input, stdio, simulated SSH, framing, crypto
and WebSocket codecs. Sanitizer runs disabled leak detection. The sandbox
blocked imported Unix socket checks, PID descriptor options, listeners
and TCP refusal tests. To repeat the two affected suites without skips
from the repository root in an unrestricted local test environment, run

```sh
d=$(mktemp -d /tmp/bs3-verify.XXXXXX) &&
make BUILD_DIR="$d" TEST_DIR="$d" GHOSTTY="$PWD/build/ghostty-vt" \
  "$d/test_transport" "$d/test_client_sdk" &&
env -u N2T_ALLOW_SANDBOX_SKIP "$d/test_transport" &&
env -u N2T_ALLOW_SANDBOX_SKIP "$d/test_client_sdk"
```

== When the first address fails asynchronously

For a host with several addresses, the timing of a refusal used to
determine whether the SDK could connect. An immediate refusal advanced
to the next address. But if `connect` first returned `EINPROGRESS`, the
constructor released the address list. A subsequent refusal reported by
`SO_ERROR` ended setup even when a second endpoint was available.

I reproduced this distinction with two synthetic addresses and Unix
stream pairs as pollable descriptors. Linker wrappers supplied the
resolver and TCP outcomes. In the delayed refusal case the previous SDK
made one attempt and returned `ECONNREFUSED`. With the change it made
two attempts and succeeded. Immediate refusal followed by success took
two attempts in both versions. An injected timeout took two poll calls
before the change and one afterwards. These are counts from controlled
execution, with no inference about elapsed network time.

The synchronous SDK now keeps the list until a TCP connection succeeds
or candidates run out. It waits directly for writability and reads the
socket error once per completed attempt. It closes each failed socket
before advancing. Raw TCP, WebSocket and encrypted TCP share this path.
Only the successful socket receives `TCP_NODELAY`. Protocol negotiation
and authentication start after address selection, so their failures
never trigger a retry on another address.

The ten-second TCP budget starts after synchronous resolution. This
first revision tried addresses sequentially. An unresponsive first
address could still consume the entire budget. The later section on
dual-stack setup revisits that case. The public asynchronous transport
continues to expose one stable descriptor and preserve its terminal
error across repeated completion calls.

The optional test uses GNU linker wrapping and real polling on socket
pairs except for an injected timeout. It checks first-address success,
fallback, exhaustion, timeout, descriptor cleanup and the asynchronous
API. It passed normally and under address and undefined-behavior
sanitizers. Real dual-stack connection timing remains unverified because
the sandbox denies TCP listeners. Run the isolated regression in Bash
from the repository root with

```sh
d=$(mktemp -d /tmp/bs3-dial.XXXXXX) &&
make BUILD_DIR="$d" TEST_DIR="$d" "$d/libn2t.a" &&
cc -O2 -Ilibn2t -Iprotocol -Iserver -DN2T_TEST_TCP_FALLBACK \
  tests/test_client_sdk.c "$d/libn2t.a" \
  -Wl,--wrap={getaddrinfo,freeaddrinfo,socket,connect} \
  -Wl,--wrap={getsockopt,setsockopt,poll} \
  -lsodium -lzstd -llz4 -pthread -o "$d/fallback" &&
"$d/fallback"
```

#pagebreak()

= Interactive input during bulk output

A nonblocking write can still copy a substantial amount of data before
returning. The SDK previously offered the entire pending queue to the
transport before checking input, including after reading the last byte
of a complete input frame. A Unix stream pair accepted 219,264 bytes
from a 512 KiB clipboard transfer before the application could handle
an already waiting one-character text event.

== Scheduling the two directions

The SDK now checks buffered frames first and otherwise tries one read.
It gives output one write opportunity even if input is ready. While
input is active each opportunity covers at most 16 KiB of frame data,
plus a one-byte marker if a descriptor is due. This puts the
two writes associated with a typical local header and body within the
size of one 32 KiB receive buffer. Local streams separate these reads
to preserve descriptor boundaries. A buffered frame needs no read and
allows one output turn. Additional short reads can allow more writes.

If a read would block, the SDK offers the whole pending span up to the
next descriptor marker. An earlier trial always limited the first write,
which split bulk transfers even with idle input. Reading first avoids
that split. Explicit flushes retain their original behavior. Data stays
in FIFO order, including descriptor markers and encrypted records.

== Local measurements

A C harness built with `cc -O2` queued a clipboard message with MIME type
`text/plain` on a Unix stream pair. In the interactive cases the peer
flushed a one-character text event before the timer started. The harness
timed one `n2t_client_step(c, 0)` with `CLOCK_MONOTONIC`, checked its
return value, then counted bytes readable by the peer. It flushed and
drained any remainder outside the timed interval. Each pair of processes
ran the previous and revised libraries in alternating order. Each process
reused one socket pair for 64 calls, dropping the first four.

The table reports medians of 60 paired differences between process
medians. Positive values indicate faster returns. The final column gives
the interquartile range of those differences.

#table(
  columns: (1.3fr, 1fr, 1fr, 1fr, 1.3fr),
  align: (left, right, right, right, right),
  table.header([*Payload*], [*Bytes before*], [*Bytes after*],
               [*Saved (µs)*], [*IQR (µs)*]),
  [512 KiB], [219,264], [32,768], [33.85], [31.51 to 68.48],
  [128 KiB], [131,102], [32,768], [12.52], [12.27 to 29.46],
  [128 KiB, idle input], [131,102], [131,102], [−0.49], [−1.79 to 2.35],
  [32 bytes], [62], [62], [−0.08], [−0.46 to 0.11],
)

Timing varied substantially. The idle and small cases showed no clear
direction. The byte counts include framing. Returning earlier defers work
to subsequent calls and can increase write counts during sustained
bidirectional traffic. These measurements cover local SDK dispatch only.
Input arriving just after an idle check can still wait behind a large
write. A read or decoding error can surface before pending output gets
a write opportunity. The following half-close test distinguishes stream
EOF from those errors.

The bulk regression failed against the previous library. It checks
progress on each turn, the two-write byte budget for preloaded input,
and exact reconstruction of the clipboard and following text. A pipe
test fills the output direction, checks input delivery, then releases
capacity and verifies the queued reply. Both passed normally and with
address and undefined-behavior sanitizers. The listener and imported
socket restrictions and verification command above still apply.
End-to-end latency over two network legs remains unmeasured.

== A final reply after peer half-close

The two directions of a session can close independently. I used separate
pipes for the SDK's input and output, queued the text `final`, then closed
the peer's sending end while keeping its reader open. After one
`n2t_client_step(c, 0)` and client destruction, I counted the bytes on
the peer's reader. All three versions reported `-ECONNRESET`. The
write-first loop delivered 21 bytes, the first input-first implementation
delivered zero, and the corrected loop delivered 21. The SDK test also
decodes the 12-byte header, four-byte length and five text bytes.

The read helper now preserves a zero return from a stream or descriptor
read. On EOF the scheduler makes one nonblocking output turn if output
is pending, then reports the original EOF status even if the write fails.
There is no interactive input left to delay, so this attempt uses the
ordinary idle write size. A second test filled the outgoing pipe and left
its reader open. Even with an infinite step timeout, the SDK returned the
EOF error without the reader releasing space.

One attempt can stop at a descriptor boundary or a short write. Callers
that require a drained queue still need an explicit flush before shutdown.
The tests cover local pipes. They establish neither remote delivery nor
acknowledgment. Both cases passed in normal and address and
undefined-behavior sanitizer runs, with the sandbox exclusions and
verification command listed above.

== Receiving a final diagnostic after a failed write

A terminal plugin can have input queued when the server sends a reason
for refusing it and closes the stream. The SDK used to report the failed
write even if the read in the same step had obtained a complete diagnostic.
On a Unix stream it could also stop between the header and body, leaving
the reason in the socket. The SDK requires callers to destroy the client
after an I/O failure, so those callers lost the reason in both cases.

I queued the text `pending` and sent an `ERROR` frame for `TEXT_INPUT`
with code `-EACCES` and message `read only` from the peer. The peer closed
before the first `n2t_client_step(c, 0)`. For the truncated case it kept
the sending pipe open without writing the last byte. The table gives
observed step results from the same probe linked against the two libraries.

#table(
  columns: (2fr, 1fr, 1fr, 1fr),
  align: (left, right, right, right),
  table.header([*Stream*], [*Bytes sent*], [*Before*], [*After*]),
  [Separate pipes], [31], [`-EPIPE`], [1],
  [Unix socket pair], [31], [`-EPIPE`], [1],
  [Separate pipes], [30], [`-EPIPE`], [`-EPIPE`],
)

After input progress, the SDK saves a concurrent `-EPIPE` or
`-ECONNRESET` from writing. It can finish the current frame with
nonblocking reads within the original deadline. It stops writing and
never polls for more input after that failure. Both complete cases
decoded the diagnostic. The next flush on pipes and the next step on
the Unix pair reported the saved `-EPIPE`. Output remained queued.

This gives the application one successful step to drain available frames
with `poll_frame`. The next step reports the error even if more frames
remain in the kernel. A truncated frame cannot delay failure while
waiting for another byte. The tests cover local broken writes. They do
not establish which bytes survive a TCP reset. The four assigned suites
and address fallback test passed normally and under address and
undefined-behavior sanitizers with the sandbox exclusions described above.

#pagebreak()

== Partial input while an SSH pipe is full

The SDK used to retry a blocked write after each short read and again
before waiting for the next byte. On SSH and stdio pipes, each attempt
also blocks `SIGPIPE` in the calling thread, checks pending signals and
restores the signal mask. The wait already watched both descriptors, but
the caller discarded the distinction between input and output events.

I filled the outgoing pipe, queued the text `reply` and delivered a
17-byte text frame containing `x` over the other pipe. GNU linker wrappers
counted SDK transport writes during one step. In the first case a wrapper
injected one byte before each real poll. In the second it limited each
read to one byte of a frame that was already in the pipe. Both versions
decoded the input and kept the reply queued.

#table(
  columns: (2fr, 1fr, 1fr),
  align: (left, right, right),
  table.header([*Input pattern*], [*Writes before*], [*Writes after*]),
  [One byte per poll], [34], [2],
  [Continuous one-byte reads], [17], [3],
)

The first failed write now starts a retry interval local to that step.
An input-only wakeup renews the interval. Any event on the output
descriptor ends it, including a hangup or error. A complete frame still
gets a write opportunity. In a separate run I drained the full pipe
after six input bytes and supplied no further input until the next wait.
The second write succeeded and the peer decoded the reply.

Continuous reads can prevent polling. In that case the SDK retries every
eight successful reads, at most 256 KiB with the current receive buffer.
This choice bounds the work between probes while avoiding most failed
writes. Space becoming available during those reads may go unused until
the next probe. The interval ends on return, so repeated nonblocking
calls can still retry a full pipe. Explicit flushes are unchanged.

These counts describe controlled fragmentation on local pipes. They
do not establish a typical SSH read size or a remote latency improvement.
The four suites, address fallback and partial input tests passed normally
and under address and undefined-behavior sanitizers with the sandbox
exclusions above. To reproduce the wrapped SDK tests, run

```sh
d=$(mktemp -d /tmp/bs3-partial.XXXXXX) &&
io="-Wl,--wrap=poll,--wrap=n2t_transport_read,--wrap=n2t_transport_write" &&
make -sj4 BUILD_DIR="$d" TEST_DIR="$d" CPPFLAGS=-DN2T_TEST_PARTIAL_IO \
  LDFLAGS="$io,--wrap=n2t_transport_send_fd" \
  "$d/test_client_sdk" &&
N2T_ALLOW_SANDBOX_SKIP=1 "$d/test_client_sdk"
```

#pagebreak()

= Encoding bulk SDK messages into the output queue

The client used a 128-byte stack buffer for generated encoders. When a
message did not fit, it allocated and freed successively larger buffers
until encoding succeeded. Even a warm transmit queue then received a
second copy of the complete payload. For a 512 KiB paste, the four-byte
text length pushed the final temporary buffer to one MiB.

== How much work occurs before the first write?

A local C harness built with `cc -O2` timed batches of
`n2t_client_send_text` using `CLOCK_PROCESS_CPUTIME_ID`. Each batch
queued repeated ASCII text on one end of a Unix socket pair. Flushing,
draining and checking the byte count happened outside the timed interval.
GNU linker wrappers counted calls to `malloc` and `realloc` during
enqueue. Ten pairs of processes alternated version order. Each process
discarded ten warm-up batches and reported the median of 100 batch
means. The table shows medians across processes, per send.

#table(
  columns: (auto, auto, auto, auto, auto),
  align: (left, right, right, right, right),
  table.header([*Text*], [*Batch*], [*Allocations before / after*],
               [*Before*], [*After*]),
  [1 byte], [4,096], [0 / 0], [65.1 ns], [63.4 ns],
  [4 KiB], [256], [6 / 0], [535 ns], [320 ns],
  [512 KiB], [8], [13 / 0], [114.5 µs], [60.9 µs],
)

The 4 KiB and 512 KiB cases previously requested 16,128 and 2,096,896
temporary bytes per send respectively. These are cumulative requests.
Only one temporary payload buffer was live at a time. Neither version
grew the queue in measured batches. The one-byte difference was small
relative to run variation. The measurements include allocation counting
overhead and establish no change in network latency or wire size.

== Exact reservation and ownership

For large text, clipboard data, event publications and raster tiles, the
generated encoder first validates the slices. On a short buffer, a second
call with empty slices measures the fixed fields including length prefixes.
Adding the slice lengths gives the exact payload size. This costs an extra
small encode but avoids maintaining a second set of layout constants.
The client checks the negotiated limit and target before reserving space.
It advances the raw queue length only when the encoder returns the expected
size. The caller can still reuse its data immediately. Queue growth,
compaction and raster compression can still allocate or copy data.

WebSocket masking and encrypted records use disjoint input and output.
They now share one temporary allocation for header and plaintext payload.
A separate harness substituted Unix socket pairs for TCP dialing and
decoded two consecutive 70,000-byte text sends per transport. On the
second send, both paths fell from ten `malloc` calls and one `realloc`
to one `malloc` and zero `realloc` calls. The receiver checked one masked
binary message or two encrypted records per send. Real TCP was unavailable.

== Regression coverage

The SDK test decodes both sides of the 128-byte boundary, exercises all
four message types, changes source bytes before flushing and checks
rejection one byte over the negotiated limit. The optional allocation
assertion failed with the earlier library and passed after this change.
The four suites and the three wrapped SDK regressions passed normally
and under address and undefined-behavior sanitizers with leak detection
disabled. The sandbox exclusions and unrestricted verification commands
in the socket setup section still apply. To run the allocation check, use

```sh
d=$(mktemp -d /tmp/bs3-alloc.XXXXXX) &&
make -sj4 BUILD_DIR="$d" TEST_DIR="$d" CPPFLAGS=-DN2T_TEST_BULK_ALLOC \
  LDFLAGS="-Wl,--wrap=malloc,--wrap=realloc" "$d/test_client_sdk" &&
N2T_ALLOW_SANDBOX_SKIP=1 "$d/test_client_sdk"
```

#pagebreak()

= Reusing receive queues

Each SDK read used a 32 KiB staging array. Encrypted records then
passed through another 64 KiB plaintext array. The reader now accepts
bytes directly in unused queue space. It checks all newly complete
headers before advancing either the queue length or the next header
position. Decryption reserves space only after the complete bounded
record arrives. This can grow the queue before authentication succeeds,
but a failed record exposes no plaintext. Empty records still require
authentication. The wire and plaintext buffers remain disjoint.

== Pipe measurements

A C harness used a nonblocking stdio transport over a local pipe.
It wrote up to 4,096 bytes at a time, called `step` with zero timeout
after each write and popped each completed frame. Frame sizes include
the header. A separate GNU linker wrapper counted bytes passed to
`memcpy` on warm queues. This excludes inline copies, queue compaction,
kernel transfers and work inside shared libraries.

#table(
  columns: (auto, auto, auto, auto, auto),
  align: right,
  table.header([*Bytes*], [*Batch*], [*Copied before / after*],
               [*Paired CPU saving*], [*Middle 50%*]),
  [128], [512], [128 / 128], [−7 ns], [−14 to −1 ns],
  [32,768], [32], [32,768 / 0], [632 ns], [267 to 819 ns],
  [65,548], [16], [65,548 / 0], [545 ns], [106 to 835 ns],
  [524,300], [2], [524,300 / 0], [724 ns], [−5,380 to 6,852 ns],
)

Timing used `cc -O2` and `CLOCK_PROCESS_CPUTIME_ID`. Renaming the
original client and framing symbols allowed alternating batch order
within one process on separate pipes. Five runs each discarded 20
warm-up pairs and retained 150 pairs per size. Values are median
differences of batch means per frame, including writes. Small frames
incurred a slight cost. The largest case showed no clear timing gain.

Requiring room for a full 32 KiB read left seven of eight chunks
staged in the 32,768-byte case and slowed it down. For raw input the
SDK now permits less read-ahead when at least 4 KiB remain in the
current body and the whole remainder fits. Appending a 12-byte frame
to the final write increased successful reads from eight to nine for
the pair. Descriptor streams still stop at each boundary. Short tails
otherwise use staging to avoid growing queues on idle probes.

== Wrapped transports and regression checks

A Unix socket pair substituted for TCP dialing. For a second 70,016-byte
frame, counted copies dropped from 140,092 bytes to zero with encryption
and from 140,042 to 70,016 with WebSocket. The encrypted stream included
an empty record and two data records. WebSocket still copies the decoded
message into the reader. These local tests establish no change in wire
size, real SSH throughput or two-leg latency.

The partial I/O test above now checks the final read destination. This
assertion failed against the earlier library. The ordinary SDK test
also checks rollback on a malformed second header. The address fallback
test now covers empty encrypted records, a split header and a corrupt
final tag. All four suites and three wrapped tests passed normally and
under address and undefined-behavior sanitizers with leak detection
disabled. The socket setup section lists the remaining sandbox exclusions
and the exact commands to run without skips.

#pagebreak()

= Descriptor lifetime across session replacement

On Unix streams a shared-memory attachment consists of a frame followed
by a one-byte marker carrying a descriptor. A receiver must read the marker
with `recvmsg`. The SDK previously returned to the event loop between
the frame and its marker when input was ready. On EOF, destruction after
the final output turn closed the queued duplicate before the peer could
receive it, even with ample socket capacity.

== What the peer could use

I queued an attachment on a Unix socket pair and ran one sender step.
In the first case a buffered pong was available and text followed the
attachment in the output queue. In the second case a linker wrapper
returned EOF from the sender's read, then I destroyed the sender.
Writes and descriptor passing used real sockets in both cases.
The table gives the peer's first zero-timeout step result.

#table(
  columns: (2fr, 2fr, 2fr),
  table.header([*Sender input*], [*Before*], [*After*]),
  [Buffered pong], [0, still waiting], [1, attachment ready],
  [Injected EOF], [`-ECONNRESET`], [1, attachment ready],
)

The sender now attempts the marker as soon as the byte count reaches
its position. This can add one nonblocking `sendmsg` to an input turn.
It preserves the stream layout and stops before the next queued frame.
A blocked marker retains its duplicate and position for retry. A short
write or blocked marker can still prevent delivery at EOF. The change
does not guarantee a drained queue or a peer acknowledgment.

== Ownership checks

The SDK regression passes a pipe writer and closes the original after
queueing. The reader reports hangup only after the last reference closes.
Each fresh pair exercises a different teardown point, with the writer
queued, in the socket, received but unclaimed, transferred to the caller,
or sent at EOF. A claimed writer still works after both clients are gone.

A separate local harness added two cases that forced the first marker
send to return `-EAGAIN`. One abandoned the transfer and the other retried
it. Across 1,000 batches of seven socket pairs, the entry count in
`/proc/self/fd` returned to its starting value after every batch, both
normally and under address and undefined-behavior sanitizers. This checks
descriptor retention after teardown, leaving peak usage unmeasured.

All four suites and three wrapped SDK regressions passed in both builds
with leak detection disabled and the sandbox exclusions described above.
The sandbox also denied `shutdown(SHUT_WR)` with `EPERM`. The partial I/O
command above exercises injected EOF. The unrestricted verification
command in the socket setup section runs the actual Unix half-close.

#pagebreak()

== Descriptor pressure while the peer stops reading

I measured the sender's descriptor cost in a separate Linux process
with a soft limit of 1,024 open descriptors. Both clients shared that
process. Each request passed the same pipe writer with a distinct
surface ID, followed by a zero-timeout flush. The peer did no reads
during enqueue. Counts from `/proc/self/fd` exclude the directory
handle used for counting.

#table(
  columns: (3fr, 1fr),
  table.header([*First run, after flush where applicable*], [*Open descriptors*]),
  [Before setup], [3],
  [Socket pair and pipe open], [7],
  [Attachment 140, first `-EAGAIN`], [8],
  [Attachment 512], [380],
  [After teardown], [3],
)

The 373 extra descriptors correspond to one duplicate per unsent
attachment. The kernel also holds references in transit that do not
appear in these counts. In a separate run continuing to exhaustion,
request 1,157 returned `-EMFILE`. These thresholds depend on socket
capacity and the process's other open files.

Ten consecutive sessions reached descriptor exhaustion and tore down.
The same process then ran 100 sessions of 512 requests, alternating
immediate destruction with draining in order and closing every returned
descriptor. Every session returned to the starting count and the pipe
reader observed hangup. This sequence passed in regular and sanitized
builds. It checks recovery after destruction. A stalled producer can
still consume slots needed to open a replacement connection beforehand.
The SDK now documents this cost. A fixed per-client limit would change
which requests succeed and would still leave the process-wide budget
dependent on other clients.

The partial I/O regression above now injects `-EAGAIN` on descriptor
sends while keeping frame writes real. It appends a second attachment
after the first frame leaves the byte queue. Abandoning the connection
releases both writers. Resuming delivers the two markers in order,
verified with distinct pipes. All four suites and three wrapped tests
passed normally and under address and undefined-behavior sanitizers
with leak detection disabled and the same sandbox exclusions.

#pagebreak()
= Short writes with a sustained reverse stream

A full contiguous queue can make a short write surprisingly expensive.
After a write releases 2,176 bytes at the front of a 1 MiB queue,
replacing those bytes used to move the other 1,046,400 bytes to the
front. A steady backlog repeated that move on every refill.

== Two local pipe legs

A temporary harness forwarded a changing one-character text input
through two SDK connections in sequence. Each used two real pipes.
GNU linker wrappers limited each receiver to one byte per read and
128 bytes per reverse write. The 17 reads of each input frame allowed
17 short writes. The harness checked the input byte, drained exactly
2,176 reverse bytes and queued a text frame of the same size on each
leg. Each timed cycle included both refills. The queues started with
one bulk frame each, outside the timer.

For each backlog, 32 pairs of processes alternated execution order.
Each process timed 500 cycles with the monotonic clock. The table gives
medians of batch means in microseconds per cycle. The last column
takes the difference within each pair before computing its median.

#table(
  columns: (auto, auto, auto, auto),
  align: right,
  [Backlog per leg], [Before], [After], [Paired saving],
  [1,024 KiB], [306.25], [90.04], [207.16],
  [1,000 KiB], [116.66], [108.16], [10.27],
  [768 KiB], [98.85], [94.80], [1.42],
)

At 1 MiB all 32 pairs improved. A wrapper around `memmove` counted
1,046,400,000 bytes per batch before the change and 8,371,200 after it.
At 1,000 KiB the counts fell from 83,789,568 to 6,130,944 bytes.
At 768 KiB both versions moved 6,274,048 bytes and only 18 pairs
improved. There is little evidence of a benefit at that occupancy.
These counts exclude any internal copying by the allocator. The
experiment measures local processing under controlled fragmentation.
It cannot establish remote SSH latency or how often these queue
occupancies occur.

== Space and failure behavior

When compaction would suffice but more than seven eighths of capacity
remains occupied, the buffer now tries to grow by a quarter within
its configured limit. This reserves room for many short writes while
keeping one contiguous unread range. The thresholds are heuristics.
The 1 MiB case retains an extra 256 KiB per leg. Growth can briefly
increase latency if the allocator moves the buffer. At the hard limit,
repeated compactions remain possible.

The framing regression checks byte order and capacity over 256 refills
of 256 bytes with a 64 KiB backlog. With room to grow, the previous
implementation failed the bound of eight compactions. A second case
keeps the hard limit equal to the backlog. A separate fault injection
test denied `realloc` after filling 4 KiB. Replacing one consumed byte
succeeded by compaction and appending a further byte returned `-ENOMEM`.

All four suites and three wrapped SDK checks passed normally and under
address and undefined-behavior sanitizers. The unrestricted verification
command in the socket setup section covers the same sandbox exclusions.
LeakSanitizer failed under tracing. To repeat that check outside tracing,
run from the repository root in Bash

```sh
d=$(mktemp -d /tmp/bs3-leaks.XXXXXX) &&
make -sj4 BUILD_DIR="$d" TEST_DIR="$d" GHOSTTY="$PWD/build/ghostty-vt" \
  CFLAGS="-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer" \
  "$d/test_client_sdk" &&
ASAN_OPTIONS=detect_leaks=1 "$d/test_client_sdk"
```

#pagebreak()
= A reply between an empty read and a short write

The earlier final diagnostic test closed the peer before the first
read. An empty read left a second timing window. The peer could send
its last frame and close just before a write. In that case the SDK
treated the earlier lack of input as current and returned the write
failure. The caller could discard a complete reply during teardown.

The wrapped partial I/O test now limits the first write of `pending`
to one byte. After two empty reads, immediately before the second
write, the peer drains that byte, sends a 21-byte text frame containing
`final` and closes. The transport performs the actual failing write.
The wrapper limits each client read to one byte. This imposes the
ordering without requiring a thread to win a scheduling race.

#table(
  columns: (2fr, 1fr, 1fr, 1fr),
  align: (left, right, right, right),
  table.header([*Stream*], [*Prior step*], [*Revised step*], [*Next step*]),
  [Separate pipes], [`-EPIPE`], [1], [`-EPIPE`],
  [Unix socket pair], [`-EPIPE`], [1], [`-EPIPE`],
)

Both cases took two writes. The revised step made 23 reads including
the two empty probes, made the frame available to `poll_frame` and
preserved the failure for the next call. The SDK now rechecks input
after a broken write even when the previous read found nothing. The
first empty read after failure ends the step. In a control with a
closed output reader and a silent open input, an infinite timeout
returned `-EPIPE` after two reads without polling. That extra probe is
the cost on an idle broken stream. Successful writes are unchanged.

The four suites and three wrapped SDK checks passed in regular and
address and undefined-behavior sanitizer builds with leak detection
disabled. The earlier partial I/O command includes these regressions.
The socket setup section records the unrestricted verification command
for sandbox exclusions. The experiment establishes ordering on local
streams. It leaves TCP reset behavior and the delivery of later frames
still in the kernel unresolved.

#pagebreak()
= An interrupted idle wait at the deadline

The SDK used to retry an interrupted `poll` only while time remained.
If a signal handler finished at or after the deadline, the retry loop
exited with the interrupt error still in hand. A caller treating
negative step results as fatal could then close a healthy session.
The same wait helper serves a flush blocked on output capacity.

The loop now checks the remaining time against the original monotonic
deadline before each poll. An expired wait returns the ordinary timeout
result. An earlier interruption resumes the wait, including when the
timeout is infinite. Other polling errors still propagate. This also
avoids starting a zero-duration poll if the budget runs out between
the caller's check and entry to the helper. In that case readiness
can be observed on the next call.

== Signals on a pair of pipes

A local probe ran 20 sessions per build with separate input and output
pipes. Each timed wait had a 10 ms budget. A one-shot alarm set for
2 ms invoked a handler that spent 12 ms reading the monotonic clock.
This deliberately kept the handler running across the deadline. The
flush case filled the outgoing pipe before queuing a text reply.
For a control, the handler instead wrote a complete session-list
header to the input pipe during a 100 ms step.

#table(
  columns: (2fr, 1fr, 1fr, 1fr),
  align: (left, right, right, right),
  table.header([*Expected result*], [*Value*], [*Prior*], [*Revised*]),
  [Idle step expires], [0], [0/20], [20/20],
  [Blocked flush expires], [`-EAGAIN`], [0/20], [20/20],
  [Early signal with input], [1], [20/20], [20/20],
)

All 40 prior failures returned `-EINTR`. These counts measure a forced
ordering. They give no estimate of signal frequency, remote throughput
or the number of sessions affected in ordinary use.

The partial I/O regression above reproduces both timeout paths without
installing signal handlers. It injects an immediate interruption, waits
out the remaining budget with real polling, then injects a second
interruption. The same client receives two input frames and delivers
the queued reply once the peer drains the pipe. Linking this test with
the prior library reproduced both failures.

All four suites and three wrapped SDK checks passed in regular and
address and undefined-behavior sanitizer builds with leak detection
disabled. The socket setup section gives the unrestricted command for
the sandbox exclusions, including Unix half-close and listener tests.

#pagebreak()
= Waiting for the SSH child on close

The transport gave the child nineteen 5 ms intervals after sending
`SIGTERM`. Each interval ended with a nonblocking wait for exit. With
a Linux PID descriptor, the kernel could already wake the parent on
exit. Worse, an interrupted poll followed by an interrupted sleep
consumed an entire interval even if very little time had passed.

The revised loop uses one monotonic 95 ms deadline. It waits on the
PID descriptor for the remaining time and retries interruptions against
that deadline. After a timeout it checks for exit before escalating to
`SIGKILL`. The final blocking reap remains unchanged. If PID descriptor
polling fails or is unavailable, the transport checks at intervals of
up to 5 ms against the same deadline. It retains any existing PID
descriptor for signaling.

== Local measurements

A private executable standing in for SSH acknowledged startup before
close. GNU linker wrappers counted calls from the first child-specific
`waitpid` through successful reaping. Each row represents ten runs per
build. The counts in each cell held for all ten runs.

#table(
  columns: (2fr, 1fr, 1fr, 1fr, 1fr),
  align: (left, right, right, right, right),
  table.header([*Child*], [*Prior poll timeouts*], [*Revised poll timeouts*],
               [*Prior waits*], [*Revised waits*]),
  [Exits promptly], [0], [0], [2], [2],
  [Ignores termination], [19], [1], [21], [3],
)

For a separate stress test the child ignored termination and slept
65 ms after acknowledging startup. A periodic alarm interrupted the
parent every millisecond. Previously all ten children died from
`SIGKILL` after 38–39 ms of parent waiting. All ten revised runs
finished without a kill after 65–66 ms. Each took two `waitpid` calls.
The alarms still woke the parent. These measurements cover local
teardown only. They do not measure production SSH behavior, scheduler
wakeups during connected idle time or end-to-end session latency.

== Regression check

The optional test injects up to 40 immediate interruptions during
shutdown of a child that ignores termination. It checks a conservative
90 ms lower bound and at most one poll timeout. The prior build failed
the lower bound. Run from the repository root in Bash with

```sh
d=$(mktemp -d /tmp/bs3-wait.XXXXXX) &&
make -sj4 BUILD_DIR="$d" TEST_DIR="$d" GHOSTTY="$PWD/build/ghostty-vt" \
  CPPFLAGS=-DN2T_TEST_SSH_WAIT LDFLAGS="-Wl,--wrap=poll,--wrap=nanosleep" \
  "$d/test_transport" &&
N2T_ALLOW_SANDBOX_SKIP=1 "$d/test_transport"
```

The check passed with PID descriptors and with `SYS_pidfd_open`
undefined at build time. All four suites and three wrapped SDK checks
also passed normally and under address and undefined-behavior sanitizers
with leak detection disabled. See the socket setup section for the
unrestricted command covering the sandbox skips.

#pagebreak()
= Dual-stack setup when the preferred address stays silent

A refusal gives the SDK a reason to try another address immediately.
Silence supplied no such event. In a controlled test, an IPv6 address
stayed pending while an IPv4 address was ready to connect. The earlier
SDK requested a 10,000 ms poll on the first socket and returned
`ETIMEDOUT` without attempting the second address.

== Bounding the wait for the other family

The synchronous SDK follows resolver order until an attempt stays pending
for 250 ms and another address family is available. It then starts the
first remaining address of that family. Each family can have one pending
socket and progresses through its own remaining addresses on failure.
Both use the original deadline. The preferred family wins when a single
poll reports two successes. The SDK closes the other socket before
starting any WebSocket, encryption or n2t exchange.

The 250 ms interval is a design choice. It avoids starting a second
connection on fast paths while leaving most of the ten-second budget
for recovery. A slower healthy path may incur an extra TCP connection
visible to the server. No application request is replayed. A stalled
single-family list can still time out, and synchronous DNS time remains
outside the budget. The public asynchronous API retains its single
poll descriptor.

== Controlled measurements

A timing variant of the wrapped address test used real polling on Unix
stream pairs. It cleared the first socket's requested events on every
poll and left both peers open. The second socket was writable immediately
on creation. Monotonic millisecond readings bracketed the SDK constructor.

#table(
  columns: (2fr, 1fr, 1fr, 1.5fr),
  align: (left, right, right, right),
  table.header([*Strategy*], [*Successes*], [*Attempts per run*], [*Elapsed per run*]),
  [Sequential], [0 of 1], [1], [10,010 ms],
  [Staggered], [10 of 10], [2], [250–251 ms],
)

These results measure a local wait with simulated address selection.
They give no estimate of production packet loss or dual-stack latency.
The repeatable regression uses the wrapped Bash command in the earlier
address fallback section. It injects the timeout directly and checks
the requested interval. It also covers delayed success of the original
socket after a refusal, simultaneous completion, expiry of both attempts,
a third address after two failures and closure of unused descriptors.
The earlier library failed the new second-attempt assertion.

The four assigned suites, three wrapped SDK checks and wrapped SSH
shutdown check passed normally and with address and undefined-behavior
sanitizers. Leak detection was disabled. The socket setup section gives
the unrestricted command for the sandbox exclusions.

#pagebreak()
= Recovery when only one address family has candidates left

The first dual-stack revision reserved a socket for each family.
This left capacity idle in two cases. With two IPv4 addresses, the
second address had to wait for the first to fail. With two IPv6
addresses and one IPv4 address, an IPv4 refusal left the SDK waiting
on the silent first IPv6 address. The remaining IPv6 address never
got a turn before the deadline.

== Sharing the two available sockets

The synchronous SDK now starts the 250 ms timer whenever another
candidate exists. If the first attempt is still pending when the timer
expires, the SDK prefers an address from the other family. When one
family runs out of candidates, either socket can take the next entry
from the remaining list. Advancing a shared cursor for that list keeps
the resolver's order within each family and consumes each entry once.
A single address still gets the full connection budget.

The two-socket limit bounds resource use. If both attempts stall,
later candidates may still go untried. A slow healthy server may see
an extra connection even on an IPv4-only network. The SDK closes the
unused socket before protocol setup. Neither the wire exchange nor
the asynchronous transport API changes.

== Observations

I repeated the preceding real-poll experiment with two simulated IPv4
addresses. The first stream stayed silent and the second was immediately
writable. These times measure local scheduling and polling.

#table(
  columns: (2fr, 1fr, 1fr, 1.5fr),
  align: (left, right, right, right),
  table.header([*Strategy*], [*Successes*], [*Attempts per run*], [*Elapsed per run*]),
  [Reserved by family], [0 of 1], [1], [10,010 ms],
  [Shared capacity], [10 of 10], [2], [250–251 ms],
)

The wrapped address fallback command above covers both failure cases.
The prior implementation failed each new assertion independently.
A separate temporary harness kept the first of five addresses pending
and varied all 32 family sequences, 16 masks for immediate or delayed
refusal, and five outcomes (one of the four later entries succeeds,
or none succeeds). A success overrides its refusal mask bit, so some
runs exercise equivalent outcomes. All 2,560 runs per build passed
checks for selection, order within each family, no repeated entry,
at most two polled sockets and closure after client destruction.

The four assigned suites, three wrapped SDK checks and wrapped SSH
shutdown check passed in regular and address/undefined-behavior
sanitizer builds with leak detection disabled. The sandbox exclusions
and exact unrestricted verification command appear in the socket
setup section. Real network latency and packet loss remain unmeasured.

#pagebreak()
= When two connection attempts stay silent

With both sockets occupied, a reachable third address could wait out
the entire SDK connection deadline. I reproduced this with a resolver
returning IPv6, IPv4 and another IPv6 address. The first two remained
pending. Only the third could connect.

== Giving later addresses time to connect

The SDK still starts the second attempt after 250 ms. Once both slots
are in use, a pending socket can yield its slot after two seconds from
its own start if another address of the same family remains. The oldest
eligible attempt goes first. This keeps the only IPv4 path alive while
IPv6 advances, and vice versa. Two sockets can still serve one family.
The timer uses monotonic time so interruptions leave each start time
intact. The SDK skips a scheduled replacement if it would leave less
than 250 ms before the original ten-second deadline.

Two seconds is a design choice that leaves room for several attempts
while giving a slow path longer than the initial stagger. It can cost
a connection that would have succeeded later, particularly if its
replacement refuses immediately. Long address lists can still exceed
the budget. The maximum remains two concurrent sockets. Only the
winner proceeds to protocol setup.

== Results and limits

A temporary variant of the wrapped address test used real polling on
Unix stream pairs. It cleared the requested events for the first two
attempts during each poll and left the third writable. Monotonic
millisecond readings bracketed the synchronous TCP constructor.

#table(
  columns: (2fr, 1fr, 1fr, 1.5fr),
  align: (left, right, right, right),
  table.header([*Policy*], [*Successes*], [*Attempts per run*], [*Elapsed per run*]),
  [Wait for either socket], [0 of 1], [2], [10,009 ms],
  [Replace stalled socket], [5 of 5], [3], [2,000–2,002 ms],
)

The wrapped Bash regression in the address fallback section injects
timeouts. It checks replacement in both families, late success on the
retained socket, final timeout and descriptor cleanup. The earlier SDK
failed the bound on the second poll. A separate virtual clock test
covered 32 family sequences of five addresses, 81 combinations of
stalls and immediate or asynchronous refusals after a silent first
address, and five choices of winner including no success. A winning
address overrides its assigned behavior. All 12,960 cases per build
passed with interruptions injected into long idle polls.

The four assigned suites and four wrapped checks passed in regular
and address/undefined-behavior sanitizer builds with leak detection
disabled. The socket setup section records the sandbox exclusions and
unrestricted command. Real TCP loss and the frequency of successful
connections taking over two seconds remain unmeasured.

#pagebreak()
= Sharing a write opportunity across short reads

The earlier 16 KiB limit applied to each write. On a Unix stream,
the SDK still copied 32 KiB before returning a one-character input
because it read the header and body separately. More short reads
gave bulk output more turns for the same input.

When more than 16 KiB is queued, the SDK now groups up to eight
consecutive reads smaller than 4 KiB. It gives output a turn on
the eighth read, on any larger read (including exactly 4 KiB), or
when a frame becomes available. The seven reads that can defer a
write together carry less than 28 KiB. An empty nonblocking read
still permits a bulk write immediately. A blocked writer retains
its separate retry schedule. The thresholds keep small replies
on their existing path and give large transfers regular opportunities
even if a frame arrives one byte at a time.

== Local dispatch measurements

I repeated the Unix stream experiment from the interactive input
section with the previous 16 KiB scheduler as the control. Each row
uses 60 process pairs in alternating order, 64 calls per process and
four warm-up calls discarded. The timer covered only the nonblocking
step. The fragmented case used a linker wrapper to cap SDK reads at
one byte while leaving peer drains unrestricted.

#table(
  columns: (1.7fr, 1fr, 1fr, 1.4fr),
  align: (left, right, right, right),
  table.header([*Queue and input*], [*Before (µs)*], [*After (µs)*],
               [*Paired saving (µs)*]),
  [512 KiB, text], [8.50], [5.44], [3.06],
  [512 KiB, fragmented text], [63.29], [24.02], [39.11],
  [128 KiB, text], [8.19], [4.99], [3.18],
  [128 KiB, idle], [19.74], [19.68], [0.03],
  [32 bytes, text], [3.13], [3.11], [0.02],
)

Times are medians of process medians. Savings are medians of paired
differences. With 512 KiB queued the middle half of savings spanned
2.50–3.62 µs for normal input and 36.88–42.61 µs for fragmented
input. Median bytes sent before delivery fell from 32,768 to 16,384
and from 212,992 to 49,152 respectively. Both control cases (idle
and small queue) had interquartile ranges crossing zero.

== Progress and verification

The tighter one-write regression failed against the previous SDK.
The revised test checks forward progress per input and reconstructs
the entire clipboard and trailing text. The wrapped variant also
checks three write attempts on the first 17-byte input under one-byte
reads. The four assigned suites and four wrapped checks passed in
regular and address/undefined-behavior sanitizer builds with leak
detection disabled. The socket setup section gives the sandbox
exclusions and exact unrestricted verification command, which also
covers the denied Unix half-close. The wrapped test injects EOF.

Sustained input can require more steps to drain bulk output. A deadline
or read error can also end a step before the deferred write. These
measurements exclude the later drain and delivery across two network
legs. The one-byte case is a stress test.

#pagebreak()
= Input arriving just after an empty read

A nonblocking write can continue copying while another thread drains
the socket. An empty input probe previously let the SDK offer the entire
queue up to the next descriptor. Input arriving just after that probe
could wait through most of a transfer, even on a socket with much less
buffer space than the transfer size.

The revised step offers at most 128 KiB after an empty probe, then
checks input again on progress. Active input keeps its 16 KiB turn.
The limit applies to frame bytes. Descriptor markers, explicit flushes
and the single write at EOF retain their earlier rules. The bound is
on work offered per write. Scheduling delays and the time to finish
reading an input frame remain variable.

== Sustained traffic in both directions

A temporary C harness queued an 8 MiB clipboard payload on a Unix
stream pair. A second thread read up to 32 KiB at a time and flushed
a one-character text frame at each 128 KiB of progress. It polled
when empty. The sender called step and popped each of the 64 frames,
checking their IDs in order. Monotonic timestamps covered the interval
from just before the peer flush to step returning. Drain time ran
from before thread creation until the peer finished reading and
sending replies, excluding clipboard encoding.

Each of 40 rounds rotated the order of four builds. Values are medians
across runs, with the 61st ordered latency per run as its 95th
percentile. The paced peer requested a 50 µs sleep after each read.

#table(
  columns: (1fr, 1fr, 1.2fr, 1.2fr, 1.1fr),
  align: (left, right, right, right, right),
  table.header([*Peer*], [*Idle limit*], [*Median (µs)*], [*p95 (µs)*], [*Drain (ms)*]),
  [Fast], [Whole span], [743.7], [1692.4], [3.80],
  [Fast], [128 KiB], [33.6], [74.2], [4.39],
  [Fast], [256 KiB], [59.5], [111.7], [4.19],
  [Fast], [512 KiB], [114.2], [209.2], [4.12],
  [Paced], [Whole span], [69.2], [104.4], [30.80],
  [Paced], [128 KiB], [69.0], [126.5], [30.57],
  [Paced], [256 KiB], [68.1], [122.7], [30.54],
  [Paced], [512 KiB], [66.6], [115.2], [30.65],
)

At 128 KiB the fast peer saw a lower p95 in every round. The extra
probes and writes cost a median 0.64 ms of drain time in paired
comparisons. With pacing, backpressure already interrupted long
writes. The paired p95 change varied from a 16.9 µs saving at one
quartile to a 42.6 µs loss at the other. The experiment gives no
clear latency win there. These local runs include scheduler noise
and do not model two network legs.

== Choosing the limit and testing the timing window

A separate linker wrapper flushed input immediately before the first
transport write after an empty probe. With 512 KiB queued, I measured
from the return of that flush to the return of the nonblocking step,
then drained the peer and repeated steps and drains until empty.
Each of 24 rotating rounds used 100 measured transfers per variant
after ten warm-ups. Median run medians for the original, 32, 64 and
128 KiB variants were 35.5, 10.9, 16.8 and 24.9 µs respectively.
Median transport write counts through complete drain were 5, 19, 11
and 7. I chose 128 KiB to keep most of the reduction in fast-reader
tail latency while limiting the additional calls compared with the
two smaller sizes.

The wrapped partial I/O regression failed on the old write length.
It injects input on each turn, checks progress within 128 KiB plus
one active turn, and reconstructs the clipboard and trailing text.
All four assigned suites and four wrapped checks passed in regular
and address/undefined-behavior sanitizer builds with leak detection
disabled. The socket setup section records the unrestricted command
for sandbox skips, including the Unix half-close test.
