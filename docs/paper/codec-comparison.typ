== Payload experiment

Damage selection eliminates pixels before the encoder spends CPU on them.
A join still needs a full image, and a scroll can change most of a surface.
How much work is worth spending on the remaining bytes?

The historical Python comparison used an
earlier revision of this paper's source and PDF, its first page rendered
as 792 × 1024 RGBA8, and a ten-byte greeting. The
#link("https://github.com/hugoocoto/n2t/blob/main/docs/paper/bench-results/codec-comparison.json")[archive] identifies the inputs
by SHA-256. Running the #link("https://github.com/hugoocoto/n2t/blob/main/tools/bench/native/codec.cpp")[native replacement] (`build/bench/codec_compare`) reads the current
source and PDF, so revisions change the workload. It requires
zlib, libzstd, liblz4, pdftoppm and ImageMagick. Text and PDF test bulk
redundancy. The PDF plugin opens documents on the producer and sends
rendered pixels. n2t has no general file transfer opcode.

#let samples = json("bench-results/codec-comparison.json")
#let fmt(x, digits) = {
  let k = calc.pow(10, digits)
  let n = calc.round(x * k)
  str(calc.quo(n, k)) + "." + str(k + calc.rem(n, k)).slice(1)
}
#let rows = samples.pairs().map(((name, sample)) => {
  sample.rows.enumerate().map(((i, r)) => {
    (if i == 0 { name } else { [] }, r.codec, str(r.bytes),
      fmt(r.encode_us, 1), fmt(r.decode_us, 1),
      fmt(r.ms_10, if name == "Tiny" { 4 } else { 2 }),
      fmt(r.ms_100, if name == "Tiny" { 4 } else { 2 }))
  }).flatten()
}).flatten()
#figure(
  table(
    columns: (auto, auto, 1fr, auto, auto, auto, auto),
    align: (left, left, right, right, right, right, right),
    stroke: none, inset: (x: 3pt, y: 2.5pt),
    fill: (_, y) => if y == 0 { luma(222) } else if calc.odd(calc.floor((y - 1) / 4)) { luma(245) },
    table.header([Input], [Codec], [Bytes], [Enc.], [Dec.], [10], [100]), ..rows,
  ),
  caption: [Archived payload bytes and median encode and decode CPU (µs).
    Final columns model one serial hop (ms) at 10 and 100 Mbit/s.],
) <codec-costs>

Each row in @codec-costs uses a single member, frame or block for compressed
data. All twelve compressed samples decoded byte for byte. Timings are
median process CPU per call across nine warmed batches, including Python
bindings, allocations and copies. Raw incurs zero codec work. For a payload
of $B$ bytes at $R$ decimal Mbit/s, the model adds $8 B / R$ microseconds
of serialization to the two CPU times. It excludes framing, propagation,
queueing, overlap and rendering.

== Codec choice and input latency

Zstd level 1 produced fewer bytes and used less CPU in both directions
than gzip level 1 on each large input. For the page, Zstd saved 79,950
bytes over gzip and reduced encode CPU from 24.62 to 9.10 ms. Adding gzip
would require another negotiated encoding and decoder for no observed
advantage on those samples. All three codecs expanded the greeting.

LZ4 encoded and decoded the page fastest among the codecs. Zstd spent
3.79 ms more combined CPU to save 135,270 bytes. At 100 Mbit/s those
bytes cost 10.82 ms on the wire, leaving a modeled 7.03 ms advantage for
Zstd. At 1 Gbit/s they cost only 1.08 ms, favoring LZ4 under the same
assumptions. The page exceeds a replay tile. Independent tiles lose
cross-tile matches, photos may barely shrink, and binding overhead can
dominate small inputs. These estimates cannot set a universal cutoff.

== Adaptive replay in the server

For both snapshots and damage the server first splits regions to fit
raw, then packs each tile. Adaptive replay requires negotiated `ZSTD`.
On direct TCP, even on loopback, that suffices. On a Unix socket the
server also requires the viewer to negotiate `REMOTE_REPLAY` (`0x0200`).
This hint lets a viewer signal a remote path through an SSH bridge.
Without the hint, Unix replay stays raw.

For at least 4,096 packed pixel bytes the
server tries level 1 with scratch space capped at seven eighths of that
size. Savings below 12.5%, scratch allocation failure or codec failure
leave the tile raw. Smaller or ineligible tiles skip the attempt.
These are policy choices. The server observes tile size and compressibility
without estimating bandwidth or measuring spare CPU.

For interactive use, a smaller queue can shorten the wait behind a replay,
but synchronous encoding also delays the server's next input dispatch.
That cost repeats across viewers. The server leaves input, control and draw
messages outside the codec and adds no batching delay. Between tiles it
counts bytes saved in this replay call toward the 1 MiB queue threshold.
Highly compressible images therefore cannot keep the same call encoding
indefinitely. This check limits work per call without guaranteeing a
dispatch deadline.
A raw fallback limits expansion but cannot recover CPU already spent.
To evaluate the policy, compare raw and negotiated replay on the same
damage traces, including bursts during joins and slow viewers. Record
bytes, server CPU, viewer decode time and input-to-commit p50 and p95
alongside pixel equality. The payload experiment measures no session
latency.

In an #link("https://github.com/hugoocoto/n2t/blob/main/docs/paper/bench-results/zstd-replay.json")[archived loopback TCP test], we
counted server-to-viewer application bytes including framing over five
rounds per viewer after warm-up. For the 1024 × 768 striped raster, Zstd
compressed all 20 tiles, reducing the raw total from 15,729,500 to 123,535
bytes. Single-pixel updates skipped compression and 128 × 128 noise patches
fell back to raw, matching the raw totals of 310 and 327,970 bytes,
respectively. Both viewers reproduced every RGBA frame exactly. These
savings depend on the input. The test measured neither latency nor
the effect of the hint over a relay.
