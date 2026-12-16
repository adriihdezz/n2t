# Two-hop C server benchmark

Follow the [baseline build and run instructions](baseline.md) from the source
root. They reconstruct the baseline from the included patch and build both
servers under `/tmp`. To reuse existing builds, pass their absolute paths to
`build/bench/pathbench` with `--baseline` and `--new`. The runner exits with status 2
and a diagnostic if the environment denies loopback TCP. This benchmark runs
independently of P7.2.

## Method

- A real C server and two headless native peers run on one host. The viewer and plugin each connect through a dedicated plaintext TCP proxy to the server's TCP listener. Both profiles use these proxies. Local uses unpaced forwarding. Shaped uses 5 ms propagation delay each way and 10 Mbit/s serialization in each direction on each leg by default. Each direction has its own queue and clock. The shaper operates on stream bytes, so it leaves TCP handshakes, congestion, loss, jitter and packet overhead outside the emulation.
- Each binary/profile starts a fresh server. After negotiation, the plugin seeds one 256 × 192 RGBA8 surface. Each viewer key press triggers one deterministic 32 × 24 raw patch at (91, 63), then a commit. The viewer applies every delivered tile to retained pixels, checks the commit sequence and compares the entire raster byte for byte with the expected frame. It sends a one-credit ACK before the next input. Three warm-up frames precede the 30 recorded interactions by default. Every measured frame gets a SHA-256 hash, and the runner requires the hash sequences to match across binaries and profiles.
- Timing starts before the viewer encodes/sends input and ends when the viewer decodes the matching commit after applying all its tiles. The end timestamp precedes verification, hashing and ACK. The JSON reports individual samples, median and nearest-rank p95. This measures a headless client response on a shared host without a monitor or compositor. A single UTF-8 text input after the raster workload is echoed through a committed draw text run, checked and hashed as a draw command. Its single observation is reported separately.
- Each proxy counts bytes forwarded to its destination TCP stream, including n2t message headers. The four counters are viewer→server, server→viewer, plugin→server and server→plugin. Each interaction's deltas include the viewer ACK. Whole-case totals include handshake, setup, warm-up, raster and text. Counts exclude IP/TCP headers, ACK packets and retransmissions.
- Each peer records the client-to-proxy TCP connect time, the time from connect to confirmed n2t readiness, and their sum. Confirmation includes HELLO/CAPABILITIES and a PING/PONG barrier. Proxy-to-server TCP setup can contribute to the second interval, and neither TCP handshake is subjected to stream delay. These are one observation per role for each fresh server/profile.

The one-event-at-a-time workload follows slow-motion benchmarking's approach of waiting for a complete display update before starting the next event. The wide-area study motivates controlling bandwidth and latency independently. [Yang, Nieh and Novik, USENIX ATC 2001](https://static.usenix.org/events/usenix01/full_papers/yang/yang_html/index.html), [Lai and Nieh, ACM TOCS 2006](https://www.cs.columbia.edu/~nieh/pubs/tocs2003_i2thin.pdf).

For a source-level sanity check, a single full-size viewer raster tile plus its commit occupies 196,666 stream bytes. A single patch tile plus commit occupies 3,130 bytes. These figures assume one tile message per response and are predictions to compare against the measured counters.

## Server CPU and traffic per raster action

On Linux, add `--costs` to a TCP or pipe comparison. Each measured raster
row gains `server_cpu_ns`. The top-level `mean_raster_action_costs` gives
arithmetic means by profile for each binary and signed `new_minus_baseline`
differences. Positive values indicate more CPU (microseconds) or traffic
(bytes). `stream_bytes` sums all four directions. The individual directions
show which leg changed. Setup, warm-up, text and optional bursts are excluded.

The Linux process CPU clock covers all server threads, excluding peers and
the relay. Reads occur after checking pixels and before sending each ACK.
CPU includes the preceding ACK, while bytes include the current equal-sized
ACK. Both count one ACK per action. Background work can cross boundaries.
Repeat comparisons in both build orders and inspect the range of run means
before interpreting small differences. CPU estimates carry no pass threshold.

## Delayed acknowledgement comparison

Use `--defer-ack --costs` on Linux. The viewer holds the preceding ACK until the producer receives a pong ordered after the next commit. Each measured row includes that ACK and both barrier messages. The last ACK precedes the text check. The timer includes the barrier. This mode excludes bursts and the immediate-delivery byte checks. With `--costs`, `server_peak_rss_kib` records the Linux server process VmHWM after the text barrier, including setup and warm-up.

To reproduce the [recorded comparison](../../docs/paper/bench-results/deferred-ack.json), run from the project root. The patch restores the preceding scheduling policy in a temporary copy. The older full-replay baseline in `baseline.md` serves a different experiment.

```sh
set -e
make -j4 build/n2t-server build/bench/pathbench
old=$(mktemp -d)
cp -r server libn2t protocol Makefile "$old/"
mkdir "$old/thirdparty"
cp thirdparty/{conf,flag}.h "$old/thirdparty/"
patch -d "$old" -p1 < tools/bench/deferred-baseline.patch
make -C "$old" -j4 N2T_SERVER_ONLY=1 build/n2t-server
build/bench/pathbench --baseline "$old/build/n2t-server" --new build/n2t-server --costs --defer-ack
```

Repeat four times in alternating order. In the JSON, `order` is the argument slot and `server` identifies the implementation. Compare pooled p50 and nearest-rank p95, mean per-action CPU, maximum peak RSS and median readiness. Each run checks every pixel before accepting the frame hashes.

## Preconnected streams and burst input

When TCP listeners are unavailable, use the two `pipe-server` binaries
from [build-pair.sh](build-pair.sh) with the native benchmark build (`make benchmarks`) on Linux.

```bash
build/bench/pathbench --pipes \
  --baseline "$bench/base/pipe-server" --new "$bench/new/pipe-server" \
  > "$bench/pipes.json"
build/bench/pathbench --pipes --burst \
  --baseline "$bench/base/pipe-server" --new "$bench/new/pipe-server" \
  > "$bench/burst.json"
```

The benchmark entry point links the same server objects except for
`main.o`. It injects two raw clients using the SDK stdio transport.
Each peer and server endpoint uses separate read and write pipes with
the same stream shapers in between. The JSON labels this transport
`stdio_pipes` and omits TCP connect times. Readiness starts immediately
before HELLO for each role. Pipe buffers and scheduling affect latency.
Compare timings within a transport. TCP remains the default.

Add `--burst` to either transport to send eight distinct keys without
waiting between them, once per binary and profile. The trigger is the
first observed forward progress on the initial full raster. The viewer
continues reading while the plugin checks key order and contents.
`burst.plugin_arrival_ms` measures each decoded arrival from the start
of the burst. The plugin issues no frame for these keys. The two
`seed_bytes_remaining_*` fields count seed bytes still to be forwarded
by the viewer-bound shaper at burst submission and last key receipt.
Zero means the shaper had already forwarded the whole seed at that
point. This can happen on a fast local path. Compare the whole-run
counters against the ordinary run. The eight keys add 152 bytes in
each input direction and leave measured raster deltas unchanged.

## Latency regression check

Use the full-frame baseline and damage replay candidate built above.
Run this from the repository root. Omit `--pipes` and use the two
`n2t-server` binaries for TCP.

```bash
make test-bench-native
build/bench/pathbench --pipes --check-damage \
  --baseline "$bench/base/pipe-server" --new "$bench/new/pipe-server" \
  --rtt-ms 100 --mbps 2 > "$bench/latency.json"
```

With `--check-damage`, a completed comparison writes the report and exits
1 if `damage_check.failures` is nonempty. The default comparison remains
descriptive. By default the checks apply to measured raster rows only.

- On both profiles, require the encoded key and ACK upstream, one forwarded
  key, and one raw patch plus commit from the plugin. Verify full replay
  from the baseline and at most one patch's worth of viewer bytes from the
  candidate. This catches even an isolated full resend hidden by a median.
- Each shaped row records `plugin_arrival_ms` from input submission to
  plugin decode. Both input and response must take at least one per-leg
  RTT each, plus serialization of the forwarded key for input and the
  larger of the two return streams for response. The two serializations
  can overlap. The ACK follows the timing endpoint. These are lower bounds.
  Host delays can hide incomplete shaping.
- Require a lower shaped median input-to-commit time than full replay.
  At 2 Mbit/s the viewer serialization difference alone is about 774 ms.
  This makes the comparison useful even on noisy hosts. Use a constrained
  profile with a substantial expected separation. Small samples, a busy
  host or nearly unpaced links can make median ordering unreliable.
  Inspect p95 and raw observations separately for tail changes.

## Repeated burst input through a committed echo

```bash
build/bench/pathbench --pipes --check-damage \
  --baseline "$bench/base/pipe-server" --new "$bench/new/pipe-server" \
  --samples 3 --warmup 1 --rtt-ms 100 --mbps 2 --burst-echo 30 \
  > "$bench/echo.json"
```

`--burst-echo N` runs N trials after the sequential raster workload and
before text. It works independently of the single initial `--burst`.
Each trial starts a fresh full raster on the same connection. On first
forward progress the viewer sends eight keys. The plugin checks their
order and immediately commits one patch encoding the final key. The
viewer checks and acknowledges the seed independently, then checks the
entire echoed frame. A delayed ACK can cause a full snapshot including
geometry and title to be sent when credit returns.

In `burst_echo.per_interaction`, all times start at burst submission.
`ms` ends at the viewer's echo commit, `seed_commit_ms` at the seed commit,
and `plugin_arrival_ms` lists the eight key arrivals. The summary uses
echo commit times. `bytes` includes the seed, keys, echo and both ACKs.
`echo_bytes` counts only viewer-bound bytes after the seed through the
echo, including any snapshot metadata. The test measures one combined
response per burst without display scanout or terminal rendering.

With both `--check-damage` and `--burst-echo`, the echo must fit within
one full snapshot on both profiles. On the shaped path each build must
deliver all eight keys before the viewer-bound shaper finishes the seed
in a majority of trials. This ordering check tolerates occasional host
stalls. Use a link where seed serialization comfortably exceeds the
input trip. A failed overlap check can also mean the profile is too
fast to exercise queued input. Omit `--check-damage` for exploratory runs.

## Three viewers with independent frame credit

Rebuild both pipe servers with the current benchmark entry point, then run

```bash
build/bench/fanout "$bench/base/pipe-server" > "$bench/base-fanout.json"
build/bench/fanout "$bench/new/pipe-server" --check-damage > "$bench/new-fanout.json"
```

Each of three rounds rotates which viewer acknowledges immediately, waits
for one further commit, or waits for two and skips one. The last viewer
also sends a key while out of credit. Each round reports all four stream
directions, aggregating the three viewer connections. Counts exclude setup,
the initial image and synchronization pings and pongs. These unpaced runs
test credit handling and traffic volume. They do not measure latency.

Every run checks input delivery, commit order and complete retained pixels.
A ping before restoring credit detects premature output. `--check-damage`
requires one patch per live response, including the first update after
recovery. Deferred and skipped responses may cost up to one snapshot each,
so an implementation that safely reduces recovery traffic can pass.

### Block one viewer's output pipe on Linux

```bash
build/bench/fanout "$bench/base/pipe-server" --blocked
build/bench/fanout "$bench/new/pipe-server" --blocked --check-damage
```

This variant replaces the first patch of each round with a full image.
It suspends reads directly from the server's output pipe for the viewer
that will skip a commit. Before that viewer types, the test verifies that
queued bytes equal the kernel pipe capacity (`full_pipe_bytes`). The pipe
must hold less than one encoded image (196,666 bytes). A larger pipe fails
the precondition. The test leaves pipe sizes unchanged.

The plugin must receive the key and the other viewers must finish the
next two commits before reads resume. The stalled viewer must then deliver
the original image intact, recover the latest image after an ACK, and
apply the next patch. Compare byte totals only within the same mode.

### Interrupt a multi-tile replay on Linux

```bash
build/bench/fanout "$bench/base/pipe-server" --large-replay
build/bench/fanout "$bench/new/pipe-server" --large-replay --check-damage
```

This includes the blocked schedule and requires a pipe smaller than 1 MiB.
A 1024 × 768 RGBA image arrives from the plugin in one message. The current
server splits it into four tiles. While the pipe is full, a patch changes
pixels in the last two tiles. The stalled viewer must receive the original
pixels before recovery. Each frame reports its tile count. The damage check
budgets four tile headers per full replay and one per plugin image.

Each round reports Linux process CPU in `server_cpu_ns` from before the full
update through the last ACK barrier. This includes synchronization work.
Stream counts exclude the probes. Compare whole rounds with the same
schedule, since one round contains a key, four commits and eleven viewer
frames. The result cannot isolate the cost of processing a key alone.
