#set page(margin: 22mm)
#set text(size: 10.5pt)
= Reproducing the two-leg comparison

This historical review preserves the original measurements and commands. The #link("../../tools/bench/README.md")[current drivers] build with `make benchmarks`. Run `make test-bench-native` for the archive checks.

An input crosses the viewer and plugin legs in both directions. The archived
`docs/paper/bench-results/pathbench.json` contains 30 measured raster inputs
per build and profile. Checking each of the 120 rows gave the following
stream bytes per interaction in both the local and shaped profiles.

#table(
  columns: (1fr, auto, auto),
  align: (left, right, right),
  table.header([Direction], [Baseline], [Damage replay]),
  [Viewer to server, including frame ACK], [43], [43],
  [Server to plugin], [19], [19],
  [Plugin to server], [3,130], [3,130],
  [Server to viewer], [196,666], [3,130],
  [*All directions*], [*199,858*], [*6,322*],
)

The recorded reduction is about 31.6-fold over the whole path and 62.8-fold
on viewer egress alone. Each response had one tile. The ACK contributes
to traffic but follows the latency endpoint. These figures describe an
acknowledged, sequential workload. They cannot establish burst latency.

== Controlling the comparison

A zero-fuzz patch accepted an added comment outside its hunks in a temporary
copy of `libn2t/n2t_transport.c`. The edit survived reconstruction.
`tools/bench/build-pair.sh` now checks a digest of a manifest of 35 relative
file names and content hashes against the first successful reconstruction
in this audit. It rejected the altered copy before compilation. A separate
release input permits comparisons while candidate sources evolve. Both
benchmarks can use the same snapshots. Even harmless changes to baseline
comments require investigation under this deliberately strict check.

With GCC 16.2.1 and `-O2 -g`, identical baseline trees in two directories
produced different server SHA-256 prefixes (`667e562b` and `a27bae0f`).
DWARF recorded the absolute compilation directory. Mapping each source
root to `.` with `-fdebug-prefix-map` preserved the extracted baseline
`.text` bytes. Two paired builds in separate directories then matched
byte for byte within each role (baseline `de44dbd9`, candidate `847c6e9b`).
Debuggers may need the source root supplied explicitly.

The baseline SDK executable matched the archived SHA-256. Across two runs,
both builds delivered 500 successes per case in each of four cases, for
8,000 retained attempts. The candidate was a development snapshot. The
manifest excludes the shared Makefile, toolchain and system libraries.
The comparison establishes local repeatability without authenticating the
historical server binary.

#pagebreak()
== Input during an outstanding raster

To test the two directions concurrently without listeners, I linked the
server core and SDK with a small entry point that injects two raw clients.
Each endpoint uses separate read and write pipes. The same four shapers
pace both transports. The test excludes TCP setup and TCP flow control.
The JSON omits connection times and reports negotiation from HELLO through
the readiness probe. The two clients are already present when HELLO begins.

A control run and two burst runs used three warm-ups and 30 measured raster
interactions per build and profile. Each of the 360 measured rows matched
its archived TCP counterpart in tile count, all four byte counts and
frame hash. The initial raster and text command hashes also matched.
The baseline and candidate pipe executables had SHA-256 prefixes
`f496bb1e` and `d32d7c3a`. Rebuilding from the fixed source snapshots
reproduced both pipe executables and both ordinary servers byte for byte.
The candidate manifest digest began `765820f6`. A separate build from
the changing checkout differed in both candidate sources and binaries.

At 10 ms RTT per leg and 10 Mbit/s per direction, the control run's
median input-to-commit times were 187.26 ms for baseline and 30.76 ms
for the candidate. Their nearest-rank p95 values were 188.77 ms and
32.27 ms. Short pipe transfers are sensitive to scheduling. For example,
the unpaced control medians were 1.26 and 1.97 ms respectively.

In each burst run the viewer sent eight distinct keys on observing
progress on the initial full raster. Timing began before sending the
first key and ended at the plugin's decode of key eight. The viewer
drained the frame concurrently. Each burst added 152 bytes on each
input leg and zero bytes on the return path relative to the control.

#table(
  columns: (1fr, auto, auto, auto),
  align: (left, right, right, right),
  table.header([Shaped stream], [Run 1], [Run 2], [Seed bytes left in both]),
  [Baseline], [14.63 ms], [14.44 ms], [163,898],
  [Candidate], [13.31 ms], [15.02 ms], [163,898],
)

The shaper still had 180,282 viewer-bound bytes to forward at submission
in every shaped trial. All keys arrived in order before delivery finished.
In the local runs the shaper had forwarded the entire frame by key eight.
The shaped ordering of the two builds reversed between runs. Two bursts
per build cannot establish a latency advantage. The plugin generated no
visual echo for these keys, and the remaining bytes measure outstanding
stream delivery without locating the backlog inside the server.

== Verification limit

The sandbox denied loopback TCP (exit 2). No new TCP timings were obtained.
For the tested pair, the blocked command was

```bash
bench=/tmp/n2t-baseline.Ee0elo
python3 -B tools/bench/pathbench.py \
  --baseline "$bench/base/n2t-server" --new "$bench/new/n2t-server" \
  --samples 30 --warmup 3 --rtt-ms 10 --mbps 10 > "$bench/path.json"
```

After temporary files expire, rebuild using `tools/bench/baseline.md` and
substitute the resulting directory.

The additional TCP burst check also exited 2. Its exact invocation was

```bash
b=/tmp/n2t-baseline.1xBe8I
d=/tmp/bs2.Pg6end
python3 -B tools/bench/pathbench.py --burst \
  --baseline "$b/base/n2t-server" --new "$b/new/n2t-server" > "$d/tcp.json"
```

The control and burst commands for pipes are in `tools/bench/PATHBENCH.md`.

#pagebreak()
== A regression check under constrained bandwidth

A negative control put the same full-replay binary in both positions
at 100 ms RTT per leg and 2 Mbit/s per direction. The original comparison
returned success. All pixels matched, yet the supposed candidate sent
196,666 bytes to the viewer per patch. Repeating the control with
`--check-damage` returned status 1 and preserved the JSON. It flagged
every candidate response across three local and three shaped interactions.
This check is optional so that comparisons of arbitrary builds remain useful.

The check derives its traffic limits from the encoded workload. Both
profiles must carry the expected key, ACK and plugin patch. The baseline
must return the full raster and the candidate must fit its response
within a single encoded patch and commit. Splitting a patch into multiple
messages can exceed this budget even if the pixels are correct.

A timestamp after plugin decode divides the timed path into two halves.
Each crosses two links with one half-RTT of propagation each. Input
also pays at least the serialization cost of the forwarded key. The
return path pays at least the larger serialization cost of its two
streams because forwarding can overlap. The check rejects observations
below these bounds. Host delays can conceal under-shaping. The shaper
now rechecks delivery deadlines after timer wakeups.

For the same fixed pipe binaries as above, two runs used three warm-ups
and 30 measured interactions per build and profile. All 240 rows passed
the final checks, including a recheck of the saved reports. Times below
are milliseconds on the shaped path. Arrival measures input to plugin
decode. Commit measures input to viewer commit.

#table(
  columns: (1fr, auto, auto, auto),
  align: (left, right, right, right),
  table.header([Build and run], [Median arrival], [Median commit], [p95 commit]),
  [Baseline 1], [102.33], [1006.23], [1007.60],
  [Candidate 1], [102.86], [230.52], [231.80],
  [Baseline 2], [102.68], [1005.74], [1006.99],
  [Candidate 2], [102.70], [230.62], [233.20],
)

The viewer stream saved 193,536 bytes, equivalent to 774.144 ms of
serialization at this rate. Median commit savings of 775.71 and 775.12 ms
are consistent with that explanation. Plugin arrival medians differed
by less than 1 ms in each pair. The check requires a lower shaped median
than full replay. This avoids a fixed machine-specific time limit but
can miss smaller slowdowns and tail regressions. Use the constrained
profile in `tools/bench/PATHBENCH.md` where serialization dominates
scheduling variation. The two runs used a fixed build order.

Loopback TCP again returned status 2. The exact attempted command was

```bash
b=/tmp/n2t-baseline.1xBe8I
d=/tmp/bs2-check.KRVKnW
python3 -B tools/bench/pathbench.py --check-damage \
  --baseline "$b/base/n2t-server" --new "$b/new/n2t-server" \
  --rtt-ms 100 --mbps 2 > "$d/tcp.json"
```

#pagebreak()
== Echo while the viewer has an outstanding frame

The sequential check gives the server an acknowledged base for every
patch. To observe a different credit state I added `--burst-echo N`.
Each trial starts with a new full raster. At first forward progress the
viewer sends eight keys. The plugin checks each key in order and commits
one patch whose colour encodes the final key. Concurrently the viewer
drains and verifies the seed and returns its single credit. The timer
runs from first key submission through decoding the echoed commit after
applying the tiles. The viewer checks the entire result against the seed
with the expected patch. This measures a combined visual response in
memory. Individual keystrokes have no separate echo.

The first trial exposed a limitation in the harness. It rejected a
`SurfaceConfigure` before the echo. In both fixed server sources, a commit
deferred for lack of credit can trigger snapshot delivery on ACK. That
path sends geometry and title before the raster. The echo reader now
accepts one such pair with the original dimensions, scale, surface and
empty title. The sequential reader remains strict.

With `--check-damage`, a majority of shaped trials per build must deliver
key eight while the seed still has bytes outstanding at the viewer-bound
shaper. This checks ordering without a fixed time allowance. The echo
budget permits one full raster plus the 40 bytes of snapshot metadata.
At 100 ms RTT per leg and 50 Mbit/s, neither build achieved overlap in
any of three shaped trials. The check exited 1 despite a faster sequential
candidate median. A full raster takes only about 31 ms to serialize there.
At 5 Mbit/s all four trials per build overlapped and the check passed.

For the same fixed pipe pair I used 100 ms RTT per leg, 2 Mbit/s per
direction, `--burst --samples 3 --warmup 1 --burst-echo 30` and rechecked
the report with the final checks. All 120 echo frame hashes matched
across builds and profiles by trial. Shaped times in milliseconds follow.
Key eight and seed columns report medians.

#table(
  columns: (1fr, auto, auto, auto, auto),
  align: (left, right, right, right, right),
  table.header([Build], [Key eight], [Seed], [Echo median], [Echo p95]),
  [Baseline], [104.72], [721.74], [1612.68], [1614.31],
  [Candidate], [104.70], [721.64], [1612.53], [1614.93],
)

All 60 shaped bursts had 163,898 seed bytes outstanding at key eight.
Both builds sent 196,706 viewer bytes per echo. On the local path the
candidate sent 3,130 bytes in 21 trials and 196,706 in nine. The shaped
sequential median saving of 776 ms did not carry over to this credit
state. One run in fixed order gives limited tail evidence. A useful next
comparison would retain the exact deferred damage when the ACK proves
that the viewer has its base, testing skipped commits separately.

Loopback TCP returned status 2 for the following command.

```bash
b=/tmp/n2t-baseline.1xBe8I
d=/tmp/bs2-echo.zAlXzQ
python3 -B tools/bench/pathbench.py --burst --check-damage \
  --baseline "$b/base/n2t-server" --new "$b/new/n2t-server" \
  --samples 3 --warmup 1 --rtt-ms 100 --mbps 2 \
  --burst-echo 30 > "$d/tcp.json"
```

#pagebreak()
== How much output precedes a ready key?

The archived SDK benchmark limits each write to 1,024 bytes. On the
earlier development snapshot (client source SHA-256 prefix `1ea347d5`)
both runs left socket output pending after 2,048 bytes. With uncapped
writes, the same SDK wrote all 65,551 framed bytes before its first read.
The cap makes partial writes repeatable, but it can also create the
appearance of bounded work before input. A check of the pending flag
alone would miss this distinction. The default benchmark still reproduced
the archived baseline executable hash and all 8,000 attempts succeeded.

I added `sdkbench.py --check-input` as a separate workload. It counts
`writev` attempts and accepted bytes before the first `readv` and through
key delivery. The candidate must read first, attempt output and leave
some queued. An empty stream must accept bytes. A full pipe must return
`EAGAIN`. In one case I also limit reads to one byte and require fewer
write attempts than reads. This tests scheduling without a timing cutoff.

Two concurrent development snapshots differed only in `n2t_client.c`.
Both read first and sent 16,384 bytes on the empty socket and pipe.
With a prefilled 65,536-byte output pipe both attempted one blocked
write for an intact key. For the split key, the earlier policy retried
after each read. The later one probed periodically and at frame completion.
The table reports time in µs from SDK step entry through retrieval of
the 19-byte key, with the full pipe and 19 reads. Each cell for timing
uses 500 retained attempts from ten alternating blocks with five warm-ups
per block. The p95 uses nearest rank.

#table(
  columns: (1fr, auto, auto, auto, auto),
  align: (left, right, right, right, right),
  table.header([Client source], [Run], [Blocked writes], [Median], [p95]),
  [`23e46a0d`], [1], [19], [88.19], [194.28],
  [`b673fa96`], [1], [4], [32.83], [59.98],
  [`23e46a0d`], [2], [19], [72.22], [162.20],
  [`b673fa96`], [2], [4], [24.12], [40.81],
)

All 8,000 retained keys across the four cases arrived intact. As a
negative control I used `23e46a0d` as the candidate. The check exited 1
with exactly 1,000 failures, all in the split case. The later snapshot
passed every candidate check. The SDK changes were separate work.
The following command used frozen source copies for the table.

```bash
d=/tmp/bs2-input.ULqL1kp7
python3 -B tools/bench/sdkbench.py --check-input \
  "$d/live" "$d/retry.json" "$d/retry"
```

All input was ready in advance. One-byte reads impose fragmentation
without network delay. Host scheduling and wrapper overhead affect these
times. Skipping probes can delay renewed output progress if the peer
starts reading during a partial frame. A peer that resumes draining
mid-frame would test that tradeoff.

#pagebreak()
== When does queued output resume?

The fifth case in `--check-input`, `split_drain_pipe64`, keeps all
19 key bytes available and returns one byte per read. After the first
fragment the SDK attempts to write to a full pipe. If that attempt
blocks, the harness removes the entire prefill immediately before the
second read. The peer then stops draining. This isolates retries during
continuous input, when waiting for a descriptor to become writable in
`poll` would give a different scheduling opportunity.

I recorded the number of input reads at the first successful write.
The check requires that output resume before the last fragment. Waiting
until key completion could leave output stalled for the duration of a
longer frame. Requiring a particular retry interval would tie the check
to one SDK implementation.

#table(
  columns: (1fr, auto, auto, auto, auto, auto),
  align: (left, right, right, right, right, right),
  table.header([Client source], [Run], [Reads at first success], [Blocked writes], [Median µs], [p95 µs]),
  [`23e46a0d`], [1], [2], [15], [153.34], [326.68],
  [`b673fa96`], [1], [9], [3], [105.79], [133.32],
  [`23e46a0d`], [2], [2], [15], [152.04], [176.19],
  [`b673fa96`], [2], [9], [3], [106.05], [132.56],
)

Each row summarizes 500 retained attempts using the same alternating
blocks as above. Both builds refilled the 65,536-byte pipe by delivery,
leaving 15 framed bytes pending. The later policy traded seven more
one-byte reads before progress for twelve fewer blocked writes per key.
All 10,000 retained keys across five cases arrived intact. The earlier
build still failed the retry count check on the undrained split pipe.

```bash
b=/tmp/bs2-input.ULqL1kp7
d=/tmp/bs2-drain.fN6KvQKD
python3 -B tools/bench/sdkbench.py --check-input \
  "$b/live" "$d/final.json" "$b/retry"
```

The timing includes the synchronous drain and frame retrieval.
Host load and the cost of copying the prefill limit comparisons across
experiments. The read count measures scheduling order. Translating it
to delay on a network would require measuring real fragment sizes and
arrival times.

For a negative control I moved the drain in a temporary harness copy
from immediately before read 2 to immediately before read 19. With
`b673fa96` on both sides, the first successful write accepted 16,384
bytes at frame completion. The check rejected all 1,000 candidate
drain attempts and exited 1 despite successful key delivery. A check
of total bytes written alone would have accepted this late progress.

#pagebreak()
== Can the upgrade succeed without sending a request?

In a temporary copy of client source `13bda312` I replaced the request
enqueue in `exchange` with a successful return code. The preloaded
benchmark accepted all 1,000 upgrades with zero bytes written. Its two
medians fell from 22.35 and 22.19 µs to 16.56 and 14.33 µs. A missing
request thus looked like a speedup. The default report now counts these
attempts as errors and exits 1 on candidate upgrade failure. The original
C workload and raw sample hashing remain unchanged. A nonzero write alone
cannot establish that the request is complete.

The new `--check-upgrade` mode invokes `n2t_client_connect_uri`. A linker
wrapper substitutes an AF_UNIX stream pair via SDK stdio for the TCP
dial. On the first read wait the peer parses the actual request and
builds the accept from its key. Each subsequent chunk requires another
read wait with the previous chunk consumed. The peer appends a 22-byte
binary WebSocket frame carrying an n2t PONG to the last chunk. After
timing, an external zero-time poll must see readable data and the SDK must
deliver the expected frame immediately.

#table(
  columns: (1fr, auto, auto, auto, auto),
  align: (left, right, right, right, right),
  table.header([HTTP delivery], [Build], [Calls], [Run 1 µs], [Run 2 µs]),
  [Whole], [Baseline], [258], [510.68], [197.06],
  [Whole], [Candidate], [4], [51.04], [19.87],
  [Last two bytes separate], [Baseline], [258], [512.73], [197.96],
  [Last two bytes separate], [Candidate], [8], [59.21], [23.04],
  [One byte per wait], [Baseline], [258], [887.28], [341.58],
  [One byte per wait], [Candidate], [516], [1,208.00], [466.69],
)

Calls sum client `readv`, `recv` and `poll` attempts during setup.
Times are medians of 500 retained attempts per row and run. All 10,000
setups across five cases, including splits before the final one and
three bytes, sent 153 bytes, consumed exactly 129 HTTP bytes and delivered
the PONG. Both builds made 129 reads and 129 polls for bytewise delivery.
The candidate added 258 peeks, one before and one after each wait.
The check requires fewer read and receive attempts than header bytes
where a whole or split header permits batching. It exempts the bytewise
case from this efficiency check. Only candidate failures affect exit status.

```bash
d=/tmp/bs2-setup.dqafIIoe
python3 -B tools/bench/sdkbench.py --check-upgrade \
  /tmp/n2t-bs2.LcP7GT/baseline-src "$d/final.json" "$d/live"
```

Executable hashes start with `9ea31aca` and `8f0eb8a1`. Replacing the
candidate with the missing-request control caused 5,000 errors. A second
control consumed one extra byte after reading the header and failed all
5,000 delivery checks. Both exited 1. The default guard rejected all
1,000 missing requests.

The same comparison command initially hit a sandbox denial with
`send(MSG_NOSIGNAL)` in the peer. Using `write` on the connected pair
allowed the full test. Timing includes nonce generation and synchronous
peer work. Large changes between runs favor call counts for regression
testing. The synthetic chunks deliberately force waits. Their frequency
on TCP, network delay and dial cost remain unmeasured.

#pagebreak()
== How much work does each response chunk require?

The earlier upgrade check compared receive attempts with the header
length. In a temporary harness copy I capped client `recv` at four
bytes. A complete response now took 33 reads, 34 receives and one poll.
The check accepted every attempt because 67 was below 129. This allowed
a 17-fold increase in calls for the same delivery.

I replaced the length threshold with a per-attempt limit of four calls
per peer write. This covers one empty peek, one wait, one successful
peek and one consuming read. The check counts polls too. It allows three
calls when data is ready immediately, accommodating a client that polls
first. It allows six for the forced short read, enough to peek and
consume the remaining bytes again.

#table(
  columns: (1fr, auto, auto, auto, auto),
  align: (left, right, right, right, right),
  table.header([Candidate delivery], [Reads], [Receives], [Empty peeks], [Polls]),
  [Ready on first read], [1], [1], [0], [0],
  [Whole after wait], [1], [2], [1], [1],
  [48, 48, 33 header bytes], [3], [6], [3], [3],
  [Whole with short read], [2], [3], [1], [1],
  [Bytewise], [129], [258], [129], [129],
)

Empty peeks are a subset of receives. The ready peer parses the request
before the first client receive or read wait, whichever comes first.
For the short read the peer supplies everything at once, but the
`readv` wrapper stops the first bulk read just before the final CRLF.
The SDK must handle seeing the terminator before consuming it. In both
runs all 16,000 setups across eight cases and both builds delivered the
expected first frame. The candidate passed every call limit.

```bash
d=/tmp/bs2-frag.afxzkQcy
python3 -B tools/bench/sdkbench.py --check-upgrade \
  /tmp/n2t-bs2.LcP7GT/baseline-src "$d/final.json" "$d/live"
```

Executable hashes start with `9d89f0b5` and `9c2b161a`. The client
source snapshot starts with SHA-256 `f05ef49c`. With the four-byte
control the revised check rejected the batched cases while retaining
the bytewise case, where the cap never binds.

Polling first could save one empty peek per forced wait and add a poll
when the response is already queued. These are call-count projections.
The synthetic delivery schedules give no estimate of their relative
frequency on TCP. The limits assume the current Linux stdio transport
and can also flag extra calls caused by interrupted syscalls.

#pagebreak(weak: true)

= Raster delivery with unequal viewer progress

A single viewer cannot establish whether a stalled participant changes
traffic for the others. I extended the benchmark pipe entry point to
accept additional descriptor pairs and used one plugin and three viewers
on the same surface. Each viewer retained a separate RGBA image. Three
rounds rotated the credit schedules across the same connections.

After a shared seed each round wrote four disjoint 32 by 24 patches on
a 256 by 192 surface. One viewer acknowledged every frame immediately.
The second returned credit for the first frame after the second commit.
The third waited until the third commit, skipping the second frame.
It also sent a key with no frame credit. The plugin had to receive that
key before sending the second patch. Ping replies established ordering
before credit returned. Every delivered commit had to reconstruct the
entire expected image, including the corner changed by the skipped frame.

#table(
  columns: (1fr, auto, auto),
  align: (left, right, right),
  table.header([Stream bytes per four-commit round], [Baseline], [Candidate]),
  [Viewers to server, one key and eleven ACKs], [283], [283],
  [Server to plugin], [19], [19],
  [Plugin to server], [12,520], [12,520],
  [Server to viewers, nine live or resumed updates], [1,769,994], [28,170],
  [Server to viewer, deferred by one commit], [196,706], [196,706],
  [Server to viewer, one skipped commit], [196,706], [196,706],
  [Total], [2,176,228], [434,404],
)

Ten runs per build gave identical reports within each build. The counts
exclude setup, seed and probes. The two recovery snapshots account for
90.6% of candidate traffic. The one-commit delay alone costs 193,576
bytes more than a live patch. This difference is a potential saving
if the server can prove that the acknowledged base, geometry and other
surface state permit damage replay. The skipped case needs the missing
changes as well. Replacing its first snapshot with only the latest patch
in a test receiver produced a stale-pixel failure on viewer 2 at commit 4.
Applying the candidate traffic check to the baseline rejected all 27
live or resumed responses in one run.

```bash
b=/tmp/n2t-baseline.cugpCM
python3 -B tools/bench/fanout.py "$b/base/pipe-server"
python3 -B tools/bench/fanout.py "$b/new/pipe-server" --check-damage
```

SHA-256 prefixes for the pipe executables were `1575052b` and
`57c27f24`. The candidate source manifest prefix was `7fa8b02b`.
These unpaced plaintext pipes isolate credit withholding. The test
keeps reading each connection and cannot predict TCP backpressure,
compressed traffic, display latency or how often viewers fall behind.

#pagebreak(weak: true)

= Input while a viewer's output pipe is full

Withholding credit leaves a server free to finish its current write.
To exercise a partial write, I replaced the first patch in each round
with a full image and suspended reads from the skipping viewer's pipe
before the server sent that image. Linux reported 65,536 queued bytes,
equal to the pipe capacity. That left at least 131,130 bytes of the
196,666-byte frame outside the pipe when the viewer sent its key.

The plugin waited for this key before submitting the next two commits.
Both other viewers had to finish both commits before the test resumed
reading. The stalled viewer then had to reconstruct the original image
against a saved copy, return credit, recover the third image directly
and display the fourth update. This checks that the original frame
survives subsequent writes to the same surface.

#table(
  columns: (1fr, auto, auto),
  align: (left, right, right),
  table.header([Stream bytes per blocked round], [Baseline], [Candidate]),
  [Viewers to server], [283], [283],
  [Server to plugin], [19], [19],
  [Plugin to server], [206,056], [206,056],
  [Server to viewers], [2,163,406], [1,002,190],
  [*Total*], [*2,369,764*], [*1,208,548*],
)

Ten runs per build gave identical reports within each build. All 30 keys
per build arrived before reads resumed. Each round excluded setup, seed
and probes. Six live or resumed updates saved 193,536 bytes each. Both
builds sent three full initial images and two recovery snapshots per
round. The larger initial write changes the workload, so the difference
from the credit-only experiment cannot isolate the cost of blocking.

Applying the candidate check to one baseline run flagged all 18 excess
full responses. Flipping the last byte of the stalled image in a test
receiver triggered a pixel mismatch on viewer 2 at commit 2. The original
credit-only reports still matched the earlier files byte for byte.

```bash
base=/tmp/n2t-baseline.cugpCM/base/pipe-server
new=/tmp/bs2-stall.5lVRDuKx/new/pipe-server
python3 -B tools/bench/fanout.py "$base" --blocked
python3 -B tools/bench/fanout.py "$new" --blocked --check-damage
```

The executable SHA-256 prefixes were `1575052b` and `a5030e6d`.
The candidate source manifest prefix was `2cb402aa`. This Linux test
requires a pipe smaller than the encoded image. The image fits below
the server's 1 MiB replay threshold. The test establishes progress
under a blocked write but leaves replay across that threshold, TCP
flow control and interactive latency unmeasured.

= Server CPU and stream bytes per raster action

A 100 Hz process counter resolves 10 ms increments. In a separate local
pipe check I sampled the sum of user and system ticks in the server's
`/proc/PID/stat` alongside the process CPU clock, after three warm-ups.
Of 100 actions per binary, 94 baseline and 99 candidate intervals had no
tick change. The process clock advanced in all 200 intervals. The tick
totals represented 60 and 10 ms, compared with 58.63 and 13.46 ms on
the process clock. This limits the usefulness of ticks for short actions
even when a longer run gives a reasonable aggregate.

The optional `pathbench.py --costs` measurement reads the Linux server
process clock after pixel verification, before submitting the ACK. The
next key follows that ACK on the same stream. A CPU interval therefore
includes processing the preceding ACK. The existing byte window counts
the current ACK of identical size. This avoids an extra synchronization
message and leaves the latency endpoint unchanged. CPU includes all server
threads and any background work during the interval. Peers and relay
run outside that process.

I used the two pipe executables identified above and alternated their
order for six comparisons. Each profile started a fresh server with three
warm-ups and 30 measured keys. Shaping used 10 ms RTT per leg and
10 Mbit/s per direction. The table gives medians of six run means in
microseconds per action, with ranges in parentheses. The last column
takes the median of paired candidate minus baseline differences.

#table(
  columns: (auto, 1fr, 1fr, auto),
  table.header([Profile], [Baseline], [Candidate], [Paired change]),
  [Local], [1044.7 (378.3–1128.4)], [172.5 (108.2–399.2)], [−751.0],
  [Shaped], [827.4 (656.9–1062.3)], [446.6 (417.3–499.1)], [−373.7],
)

All 720 measured actions matched the expected pixels. Total traffic
was 199,858 versus 6,322 bytes per action throughout. Only the server
to viewer direction changed. Reversing the binaries produced a positive
193,536-byte difference and a positive CPU difference in every reversed
pair. The wide CPU ranges argue against a fixed time threshold. These
are measurements of two fixed builds on a shared host. They cannot
attribute all CPU savings to one implementation change or estimate
TCP processing costs.

```bash
base=/tmp/n2t-baseline.cugpCM/base/pipe-server
new=/tmp/bs2-stall.5lVRDuKx/new/pipe-server
for i in 1 2 3
do
  python3 -B tools/bench/pathbench.py --pipes --baseline "$base" \
    --new "$new" --costs --check-damage
  python3 -B tools/bench/pathbench.py --pipes --baseline "$new" \
    --new "$base" --costs
done
```

The sandbox rejected the loopback bind for this TCP verification command.

```bash
python3 -B tools/bench/pathbench.py \
  --baseline /tmp/n2t-baseline.cugpCM/base/n2t-server \
  --new /tmp/n2t-baseline.cugpCM/new/n2t-server --costs --samples 3
```

#pagebreak(weak: true)

= Interrupting replay across the 1 MiB queue threshold

The smaller blocked test can finish encoding the entire frame before
the producer changes it. I increased the surface to 1024 × 768 pixels
and kept the same schedule. A single 3 MiB plugin tile became four
viewer tiles of 255, 255, 255 and 3 rows under the server's 1 MiB
payload ceiling. The first two encoded tiles together exceed the
queue threshold even after subtracting the 65,536 bytes accepted by
the stalled pipe. Consequently the server must resume encoding later.
The bottom-right patch changes both remaining tiles before reads resume.

I paired the fixed baseline (`1575052b`) with a fresh candidate
(`ee1326f6`, SHA-256 prefixes of pipe executables). Six pairs alternated
execution order. Each process seeded a surface and rotated viewer roles
across three rounds. All 36 rounds delivered the blocked viewer's key
before draining its pipe and reconstructed all eleven expected frames.

#table(
  columns: (1fr, auto, auto),
  align: (left, right, right),
  table.header([Per round], [Baseline], [Candidate]),
  [Viewers to server, bytes], [283], [283],
  [Server to plugin, bytes], [19], [19],
  [Plugin to server, bytes], [3,155,176], [3,155,176],
  [Server to viewers, bytes], [34,604,980], [15,748,360],
  [*Total bytes*], [*37,760,458*], [*18,903,838*],
  [Median server CPU, ms], [64.20], [33.19],
  [Range of run means, ms], [57.40–72.84], [29.50–36.57],
)

Traffic was constant per build. Six responses each fell from 3,145,900
to 3,130 bytes. Both recovery responses still cost 3,145,940 bytes each.
One baseline run under the candidate check flagged all 18 excess responses.
In a separate negative control I replaced the final three rows of the saved
reference with the newer image. Viewer 2 failed at commit 2 as expected.

The median paired change in mean CPU per round was −31.16 ms. I sampled
the server process clock before publishing the full image and after the
final ACK barrier. CPU includes synchronization probes, which the byte
counts exclude. These costs cover four producer commits and all viewer
work on the server. They cannot isolate input latency, the cost of
retaining pixels or the effect of TCP flow control. Host load and other
source differences can affect the CPU comparison.

```bash
base=/tmp/n2t-baseline.cugpCM/base/pipe-server
new=/tmp/bs2-replay.1c1ecoXA/current/pipe-server
python3 -B tools/bench/fanout.py "$base" --large-replay
python3 -B tools/bench/fanout.py "$new" --large-replay --check-damage
```

#pagebreak(weak: true)

= Terminal input with an outstanding frame

The v0.2 checklist calls for `make test smoke`. The terminal C suite
exercises the PTY and renderer, but its executable check runs
`n2t-term --help`. The plugin smoke suite previously omitted the
terminal. The separate desktop tests cover real key events, retained
output and GUI reconnection. None of these checks deliberately holds
the viewer's only frame credit while sending a terminal input burst.

I added a headless terminal to `tests/smoke_plugins.py`. A script
disables PTY echo, prints READY and logs each input line before reporting
its ordinal and length on screen. The viewer withholds the READY ACK
until the log matches 160 individual ASCII text messages and a newline.
Enter uses separate press and release events. The burst exceeds the
terminal's 128-message batch limit, although scheduling can split the
input into smaller batches. The independent log distinguishes delivery
to the shell from local echo.

After reading the first response the viewer detaches without acknowledging
it. A Ping and Pong separate the old attachment from the new one on the
same connection. The very first replay must contain both READY and
`1:160` on the same surface. A second command must produce `2:5` while
preserving both earlier rows. The shared editor and terminal decoder
now accumulates split draw lists until commit, honors clear commands
and starts each frame with empty cells. A synthetic 480-cell editor
frame split into two halves passed, as did clear and frame reset checks.

== Local verification and outstanding checks

The sandbox denied Unix socket operations with EPERM. The blocked
command was

```bash
python3 -B tests/smoke_plugins.py /tmp/bs2-terminal.ymW7Hrh2/build
```

For isolated verification I linked the terminal objects against a
temporary wrapper for `n2t_client_connect_uri` that supplied the SDK
with preconnected standard I/O pipes. A Python adapter used another
pipe pair for the viewer. Both connected to the benchmark server.
This exercised the terminal event loop, real PTY, existing Ghostty
build, server and Python viewer. The terminal and server executable
SHA-256 prefixes were `beb05658` and `48e94a4d` respectively.

#table(
  columns: (1fr, auto),
  table.header([Check], [Observed]),
  [Fresh terminal and server per trial], [100/100 passed],
  [First lines received exactly before ACK], [100/100],
  [Replay and subsequent shell response], [100/100],
  [Drop first text event], [Burst mismatch detected],
  [Delete first READY cell on replay], [First replay rejected],
)

The native terminal C suite also passed. The pipe adapter was local
test scaffolding. These trials exclude Unix connection setup, a new
viewer connection, window-system input, managed session leases and
display latency. The log polling interval and timeout serve only to
bound the check. They provide no latency estimate. On an unrestricted
release host, run the full plugin suite from an isolated build with
programs and docs staged, then run both desktop terminal targets.

#pagebreak(weak: true)

= Terminal output with no viewer attached

The next check in the same smoke test closes the original viewer
with the second command's response still unacknowledged. Closing a
socket alone gives no evidence that the server has processed the loss.
A new client completes its handshake and polls the session list before
attaching. Only when the original session reports one client left
does the test signal the waiting shell through a file in its temporary
directory. The remaining attachment belongs to the terminal.

The shell prints twelve numbered lines, then creates a marker. The
new viewer waits for that marker before attaching. On a 40 by 10 grid,
lines 4 through 12 must occupy the first nine rows, leaving a blank
cursor row. Sending `back` must scroll one more line and produce
`3:4` on the same surface with an increasing commit sequence. The
input log must contain all three commands exactly once and in order.
The command counter tests shell continuity even after the initial
output has scrolled off screen.

== Recovery observations

I repeated the pipe experiment using a separate transport for the
second viewer, with a new handshake after closing the first. The server
inherited all pipe descriptors at startup. The wrapped terminal and
pipe server had SHA-256 prefixes `48448245` and `cb77008c`.

#table(
  columns: (1fr, auto),
  table.header([Observation], [Trials]),
  [First frame began with `offline-4`], [98/100],
  [First frame still began with `READY`], [2/100],
  [Complete viewport recovered and next command verified], [100/100],
)

The marker orders the PTY writes before attachment. It cannot order
frame commits on a different connection. The viewer therefore grants
credit for intermediate frames until it sees the expected viewport.
Requiring the latest screen on the first frame would have rejected
two successful recoveries. The earlier same-connection test retains
its strict first-frame assertion because the viewer already observed
that commit before detaching.

Removing one character from row four of every recovered frame caused
a timeout with the damaged row in the diagnostic. Replacing `back`
with `xxxx` preserved the visible length and failed the log check.
The native terminal suite and all twelve benchmark unit tests passed.

The sandbox denied Unix socket operations with EPERM on

```bash
python3 -B tests/smoke_plugins.py /tmp/bs2-offline.o10wLeqR/build
```

This isolated build staged only the server and terminal for the smoke
test. Full release verification needs the other programs and PDFs
from `make smoke` on a host permitting sockets. Pipe trials cover
session recovery without measuring accept latency, GUI presentation
or how long a managed session survives after viewer loss.

= Checking the historical measurements against source images

Both archived P7.2 tables reproduced from their JSON files, including
latency, CPU, peak RSS and directional stream counts for all 18 cases.
The 54 runs contained 1,620 measured actions. Across both archives,
each workload had the same sequence of frame hashes in every run.
For Pathbench, recalculating the four medians, nearest-rank p95 values
and directional totals from 120 interactions also reproduced the
stored summaries. Regenerating the Pathbench seed and patches matched
all four initial SHA-256 hashes and all 120 measured frame hashes.
These checks use the original samples. P7.2 reports
nearest-rank p50, while Pathbench averages the two central observations
for even sample counts.

Agreement among viewers can hide a shared replay error. With one
warm-up action, a viewer should show actions 2 through 4 in a three-action
test. Substituting hashes for actions 1 through 3 in all six raster cases
passed the cross-mode check. Each frame differed from its predecessor,
and the first viewer supplied the reference for the others. Commit
numbers alone cannot prove which pixels arrived.

The P7.2 runner now paints the source sequence in a separate process
before starting any trial. It retains the effects of setup and warm-up
but computes FNV-1a hashes only for measured actions. All 540 historical
raster observations matched their source images. The delayed sequence
failed at the first measured action. Run the offline check with

```bash
python3 -B tools/bench/test_p72.py
python3 -B tools/bench/test_pathbench.py
```

This adds one checksum per measured action once per invocation,
outside the latency, CPU and RSS intervals. The reference bypasses
transport, server replay and viewer reconstruction. It shares the
producer's painting routine and the viewer's checksum algorithm, so
a common fixture error or a hash collision could pass. The generated report now
describes the location of the raster viewer without assuming every
server version replays a full frame.

The sandbox denied Unix socket creation on the first local terminal
trial of the live smoke run. The exact command was

```bash
TMPDIR=/tmp/bs2-audit.jAKUy7WI XDG_CACHE_HOME=/tmp/bs2-audit.jAKUy7WI/cache \
  APPIMAGE_EXTRACT_AND_RUN=1 python3 -B tools/bench/run.py \
  --actions 3 --warmup 1 --repeats 1 --output /tmp/bs2-audit.jAKUy7WI/results
```

No new live latency measurements are inferred from the archive checks.

== Checking the text behind the frame marker

The terminal marker identifies the last job row. The editor marker
identifies an edit by the first six characters. Both can advance while
other characters remain stale. The draw viewer now checks each retained
row against the fixture, including the boot log as it scrolls out of
view, the blank terminal line and the unchanged editor buffer rows.
The check runs after the latency timer stops. It adds viewer CPU work
to future draw runs. The framebuffer adapter stays on its original
timing path and the final pixels are compared across modes.

I ran the real terminal and Neovim plugins through a server with two
preconnected pipe clients. Each plugin produced an initial screen,
six warm-up screens and 30 measured screens. The 60 measured images
matched all 1,080 corresponding hashes in the two P7.2 archives.
These are repeated observations of the same sequences. The test
verifies the archived font digest before comparing pixels.

In temporary copies of the fixtures, I restarted job numbering at zero
on each Enter and kept the editor counter at zero on F5. Both markers
advanced correctly. The new check rejected each fixture on action one.

```bash
APPIMAGE_EXTRACT_AND_RUN=1 P72_TEXT=1 python3 -B tools/bench/test_p72.py
```

The character check treats empty cells as spaces and excludes the
editor command line. It cannot verify styling or glyph shape. Pixel
hashes can change with renderer and editor versions. The pipe run
exercises the draw path and supplies a reference for archived
framebuffer observations. It does not reproduce SSH, link shaping,
connection setup or historical latency.

== Verifying compression and damage together

A viewer can reconstruct the right image after receiving the same tile
twice. I duplicated each four-byte tile in a temporary server build.
The pixel, fallback and large-frame savings checks all passed. Over five
rounds each viewer received 520 bytes for the one-pixel case, up from
310. The extra 42 bytes per round comprise a 12-byte header, 26 bytes
of metadata and the pixel. The new `--check-wire` option rejected the
first affected commit at 104 bytes against an expected 62.

After both runs, the benchmark independently divides the original
rectangles into whole rows under the archived 1 MiB payload limit.
A full raster splits into 255, 255, 255 and 3 rows. The reference gives
level-1 Zstd enough space for its worst case and applies the one-eighth
saving rule to the result. The server instead caps its scratch buffer.
Checking each commit also catches byte differences that cancel in a sum.

With libzstd 1.6.0 the reference, the current server over preconnected
pipes and the archived TCP totals agreed on these server-to-viewer
application bytes over five measured rounds after warm-up.

#table(
  columns: (1fr, auto, auto, auto),
  align: (left, right, right, right),
  table.header([Update], [Raw], [Zstd negotiated], [Compressed tiles]),
  [One pixel], [310], [310], [0 of 5],
  [Noise], [327,970], [327,970], [0 of 5],
  [Striped raster], [15,729,500], [123,535], [20 of 20],
)

The commands in `tools/bench/ZSTD.md` build and run the pipe comparison.
The reference shares the fixture and codec library with the experiment.
A change in encoder version or tile policy may change counts without
breaking interoperability. The pipe run tests neither TCP setup nor the
local transport hint. These savings cover viewer egress only. The producer
still sends raw pixels.

== Input while a compressed frame is in flight

The producer sends the same raw rectangle in both trials. Triggering a
key on the first viewer tile would omit the wait for the first encoding
and move the trigger with the codec. Instead, the new `--probe-input`
mode waits until the producer relay has written through the commit.
This is a stream boundary. The server may still have queued input.
The viewer continues to decode while the plugin waits for the key.
The frame timer stops at viewer commit even if the key arrives later.

Each large update cost 3,145,786 producer bytes and two 19-byte key
messages. Adding viewer output gives 6,291,724 bytes raw and 3,170,531
with Zstd, a 49.6% reduction across both legs. These totals exclude
ACKs and synchronization. All 180 large frames across the following
trials passed the per-commit byte and pixel checks.

#table(
  columns: (1fr, auto, auto, auto, auto, auto),
  align: (left, left, right, right, right, right),
  table.header([Viewer link], [Mode], [CPU (ms)], [Key (ms)], [Frame (ms)], [Overlap]),
  [100 Mbit/s, A], [Raw], [7.80], [2.88], [267.89], [30/30],
  [100 Mbit/s, A], [Zstd], [8.13], [9.77], [18.95], [27/30],
  [Unpaced], [Raw], [5.60], [2.11], [21.73], [30/30],
  [Unpaced], [Zstd], [8.75], [7.75], [19.26], [0/30],
  [100 Mbit/s, B], [Raw], [7.85], [2.86], [268.60], [30/30],
  [100 Mbit/s, B], [Zstd], [12.13], [14.04], [30.37], [30/30],
)

Times are medians over 30 rounds per row with no added propagation
delay. CPU covers the server process from producer write until both
deliveries complete. Key time runs from viewer send to plugin receipt.
Overlap counts keys received before the relay forwarded the final
frame byte. With pacing, the median outstanding bytes at key receipt
fell from 3,145,900 to 9,260. A shorter transfer leaves less opportunity
for overlap.

Frame delivery improved with compression in both paced trials, yet
the plugin received input later. The measurements cannot attribute
that delay solely to compression. The relay and both peers share a
Python event loop, including viewer decompression, and the raw trial
always runs first. CPU and elapsed times varied between repetitions.
The commands in `tools/bench/ZSTD.md` reproduce the workload. Separating
the plugin clock from viewer decoding would help identify the cause.

== Checking latency on a constrained viewer link

The replay benchmark accepted `nan` as both RTT and bandwidth. A
three-round run passed wire and pixel checks despite the invalid
profile. The command now rejects nonfinite timing parameters.
The optional `--check-latency` also tests the effect of shaping.
For a frame or key of $B$ bytes, viewer RTT $R$ in milliseconds
and rate $C$ in decimal Mbit/s, the minimum elapsed milliseconds are
$R / 2 + (8 B) / (1000 C)$. Each timed operation traverses the shaped
viewer link once. The producer link has no added delay or rate limit.

Two three-round negative controls used a declared 100 ms RTT and
20 Mbit/s. Both passed wire checks. Disabling relay propagation
delivered the first raw one-pixel response in 8.101 ms against a
50.025 ms minimum. Disabling serialization delivered the first raw
noise response in 59.881 ms against a 76.238 ms minimum. The new
check rejected both. Processing delays can still hide partial
under-shaping.

The check also requires the compressed median to beat the raw median
for large frames. When probing input, a majority of keys must arrive
while the relay still has raw frame bytes to forward. At 20 Mbit/s
the raw frame occupies about 1.26 seconds of link time, while the
compressed frame takes about 10 ms. Requiring overlap for the latter
could penalize faster delivery. These tests assume constrained
bandwidth and tolerate individual scheduling stalls.

=== Controlling for viewer pixel work

With `--defer-decode`, the viewer drains and parses messages but
retains a frame of tiles until both commit and key receipt. It then
decompresses, applies and checks pixels before sending the ACK.
The table reports median milliseconds for large frames over pipes.
Inline frame times include pixel work. Deferred times end at commit
receipt. The first two rows use 30 rounds per mode with zero added
RTT and 100 Mbit/s. The last two use five per mode with 100 ms RTT
and 20 Mbit/s.

#table(
  columns: (1fr, auto, auto, auto, auto),
  align: (left, right, right, right, right),
  table.header([Viewer], [Raw key], [Zstd key], [Raw frame], [Zstd frame]),
  [Deferred A], [4.17], [16.81], [272.05], [35.49],
  [Deferred B], [4.15], [16.16], [272.06], [34.43],
  [Deferred, high RTT], [51.64], [51.45], [1326.09], [80.40],
  [Inline, high RTT], [51.21], [51.64], [1327.79], [97.67],
)

Every raw key in these trials arrived before the relay finished the
frame. The short-path key delay with Zstd persisted without viewer
pixel work. At high RTT both key medians were close to the 50 ms
propagation floor. The input may reach the server after encoding
has finished. These observations cannot separate server scheduling
from relay scheduling, message parsing or load. Raw ran first in
each pair. See `tools/bench/ZSTD.md` for reproduction commands.
