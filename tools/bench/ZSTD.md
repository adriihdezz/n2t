# TCP raster replay

From the repository root, use the native benchmark build (`make benchmarks`) and the server build dependencies
(including shared libzstd). This keeps build output under `/tmp/n2t-zrun`.

```sh
make -s -j4 BUILD_DIR=/tmp/n2t-zrun /tmp/n2t-zrun/n2t-server &&
build/bench/zstd_replay /tmp/n2t-zrun/n2t-server --rounds 5 --latency --rtt-ms 10 --mbps 100
```

The script starts the same server binary twice on ephemeral loopback TCP
ports. Only the viewer's ZSTD capability changes. The plugin sends raw RGBA8
over direct TCP. Pathbench's proxy shapes only the viewer connection.
Omit both shaping options for unrestricted loopback. Increase `--timeout`
(default 120 seconds for both runs) on slow links.

After an uncounted full frame, each round sends a one-pixel patch, a
128×128 patch of deterministic SHAKE-256 noise and a 1024×768 striped
raster. The viewer decodes flagged pixel fields using libzstd, applies
every tile and compares the entire surface with the source after each
commit. An ACK followed by a ping barrier restores credit before the next
update.

Byte columns sum actual server-to-viewer TCP payload bytes across rounds,
including n2t headers, tile metadata and commits. They exclude setup,
warmup, ACKs, probes and lower-layer overhead. `zstd/tiles` counts compressed
tiles over all tiles in the negotiated run. The script fails if either
small or random patches use compression, or if any measured large frame
lacks ZSTD or fails to shrink.

`--latency` adds median milliseconds from the plugin write through viewer
decode, tile application and commit receipt. This excludes the pixel check,
ACK barrier and display rendering. Treat timings as observations subject to
host load. The repeated scanlines favor compression, so the savings apply
only to this workload.

## Checking the recorded byte counts

Add `--check-wire` to validate bytes, tile count and compressed tile count
on **each measured commit**. The reference regenerates the source rectangles
after both timed runs. It packs whole rows into 1 MiB payloads, allows 26
bytes for tile metadata and adds framing. For blocks of at least 4096 bytes
it tries level 1 with a full compression buffer and counts the compressed
form only when it saves at least one eighth. Use the same libzstd build as
the server. A different encoder, tile budget or replay policy can legitimately
change these counts. The ordinary pixel and fallback checks remain available
without this option.

For a socket-free run from the repository root, use the benchmark entry
point with the current server sources. Only the viewer streams are shaped
if shaping options are supplied. The plugin pipes are unpaced.

```sh
d=$(mktemp -d /tmp/n2t-zstd.XXXXXXXX)
TMPDIR="$d" make -s -j4 -f Makefile -f tools/bench/pipe-server.mk \
  BUILD_DIR="$d" "$d/pipe-server" &&
build/bench/zstd_replay "$d/pipe-server" --pipes --check-wire
make test-bench-native
```

The tests compare the reference with the archived five-round TCP totals
when the local libzstd version matches the archive. They also exercise
duplicate traffic and errors that cancel across rounds. Pipes bypass TCP
setup and buffering, so compare application bytes across transports and
keep timing results separate.

## Input during replay

With the pipe build above on Linux, run an unpaced trial and a trial at
100 Mbit/s per viewer direction.

```sh
for rate in 0 100; do
  build/bench/zstd_replay "$d/pipe-server" --pipes --check-wire \
    --probe-input --latency --rounds 30 --mbps "$rate"
done
```

For each measured large frame, the viewer sends one key once the producer
relay has written through the commit to its server-facing stream. This keeps
the trigger independent of the viewer's tile sizes. The server may still
have unread bytes. The plugin checks the target and key while the viewer
drains the raster. A subsequent plugin ping checks for extra input.

- `cpu_p50_ms` measures server process CPU from the producer write until
  both the frame and the key have arrived. It excludes both ping barriers,
  the frame ACK and the final pixel comparison.
- `key_p50_ms` measures wall time from key send to plugin receipt.
  The native relay runs a thread per direction. Decode work
  and scheduling can affect this measurement.
- `key_before_end` counts keys received while the relay still had frame
  bytes to forward. `pending_p50_bytes` includes zero for a completed
  transfer. Bytes already forwarded can still be buffered.
- `path_bytes_mean` averages the sum of producer request, viewer response
  and both copies of the key across large frames, excluding ACKs and pings.
  The benchmark checks each input direction and the raw producer byte count.
  Use `--check-wire` for the independent viewer response check.

The instrumented run changes the workload. Keep its latency samples
separate from the original replay series.

## Latency regression check

Use a constrained viewer link where the large raw frame takes substantially
longer to serialize than the codec takes to run. For example, with the Linux
pipe build above, run both the ordinary probe and a control that isolates
the key timer from viewer pixel work.

```sh
for control in '' --defer-decode; do
  build/bench/zstd_replay "$d/pipe-server" --pipes --check-wire \
    --check-latency --probe-input --latency --rounds 5 --rtt-ms 100 --mbps 20 $control || exit 1
done
```

`--check-latency` requires positive bandwidth and at least three rounds.
It checks each measured frame and each optional key against half the viewer
RTT plus serialization of its application bytes. Each crosses the shaped
link once. It also requires a lower median large-frame time with Zstd.
With input probing, a majority of keys must reach the plugin before the
relay finishes forwarding the large raw response. Compressed responses can
finish too quickly to require overlap. Omit `--probe-input` and
`--defer-decode` to check frame latency alone, including over TCP.
Use `--latency` to print frame medians. These relative checks assume
a bandwidth bottleneck and can fail on very fast links or overloaded hosts.

`--defer-decode` requires `--probe-input`. It drains and parses tiles as
usual but buffers one frame of tiles for decompression and application
after commit and any key receipt. Frame timings then end at commit receipt
for every update. The complete pixel check still precedes the ACK. The
relay and protocol parsing still share the plugin event loop. For a
shorter input path, repeat with `--rounds 30 --rtt-ms 0 --mbps 100`.
