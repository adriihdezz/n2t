== Local setup and input handling in the C SDK

#let sdk = json("bench-results/sdkbench.json")
#let cases = (("upgrade", "Upgrade"), ("key0", "Key, idle"), ("key64", "Queued, socket"), ("pipe64", "Queued, pipes"))
#let times(row) = {
  let us(x) = {
    let n = calc.round(x * 100)
    str(calc.quo(n, 100)) + "." + str(100 + calc.rem(n, 100)).slice(1)
  }
  us(row.median_us) + " / " + us(row.p95_us)
}
#let rows = (sdk, sdk.repeat).enumerate().map(((i, run)) => {
  cases.map(((key, label)) => {
    for build in ("before", "after") {
      let row = run.at(build).at(key)
      assert(row.ok == sdk.attempts_per_case)
      for field in ("input_bytes", "poll", "readv", "writev", "recv", "peek", "peek_bytes", "write_eagain", "written_bytes", "pending") {
        assert(row.at(field) == sdk.at(build).at(key).at(field))
      }
    }
    (str(i + 1), label, times(run.before.at(key)), times(run.after.at(key)))
  }).flatten()
}).flatten()

The archived Linux experiment used SDK stdio over a fresh Unix stream socket pair, or two one-way pipes in the last case. Input was ready before timing. Monotonic times include linker wrappers counting `poll`, `recv`, `readv` and `writev` attempts, including failures. Each write was capped at #sdk.write_cap_bytes bytes. Each run alternated build order across ten blocks of five warm-ups and 50 recorded trials per case and build. All #sdk.attempts_per_case recorded trials per cell succeeded. The current #link("https://github.com/hugoocoto/n2t/blob/main/tools/bench/native/sdkbench.cpp")[C++ runner] builds the C harnesses. The archived #link("https://github.com/hugoocoto/n2t/blob/main/docs/paper/bench-results/sdkbench.json")[report] identifies both binaries and each run’s samples by SHA-256.

#figure(
  table(
    columns: (auto, auto, 1fr, 1fr), align: (left, left, right, right),
    stroke: none, inset: (x: 2.5pt, y: 3pt),
    fill: (_, y) => if y == 0 { luma(222) } else if calc.odd(y) { luma(245) },
    table.header([*Run*], [*Case*], [*Baseline*], [*Revised*]), ..rows,
  ),
  caption: [Local SDK elapsed time in µs, median / nearest-rank p95. Run 2 repeats the same experiment.],
) <sdk-times>

*WebSocket setup.* Timing covered sending a prebuilt request and verifying a preloaded #sdk.before.upgrade.input_bytes;-byte HTTP 101 response. Both builds wrote once. The baseline averaged #sdk.before.upgrade.poll polls and #sdk.before.upgrade.readv one-byte reads. The revision made one `recv(MSG_PEEK)` and one consuming `readv`, with no poll. Peeking copies the header twice but lets the client consume exactly through the terminator, keeping subsequent frames readable to external pollers. In a separate check with a two-byte frame appended, the revision peeked 131 bytes and a zero-timeout poll still signaled input. The frame was read back intact. Fragmented replies can require more calls.

*Key delivery.* Timing ran from `step` (#sdk.step_timeout_ms ms timeout) through retrieval of a #sdk.before.key0.input_bytes;-byte frame. Both builds averaged one read and no peek or poll. With #sdk.queued_text_bytes text bytes queued, the baseline flushed before checking input. On sockets it wrote all #sdk.before.key64.written_bytes framed bytes in #sdk.before.key64.writev calls. On pipes it wrote #sdk.before.pipe64.written_bytes bytes in #sdk.before.pipe64.writev attempts including #sdk.before.pipe64.write_eagain returns of `EAGAIN`, leaving output pending. These means held in both runs.

The revision attempted one write per loop, including the iteration that recognized the buffered key. On both backings it averaged two writes (#sdk.after.key64.written_bytes bytes) and always left output pending. The peer never drained output and the harness discarded the remainder. Earlier delivery defers work. Pipe capacity and socket buffering affect how much the baseline can flush.

*Scope.* Peeking requires a socket and applies to the WebSocket upgrade only. Fixed-size crypto setup reads directly. Native Unix transport uses `sendmsg` and limits reads at frame boundaries for descriptor passing. Neither that path nor SSH was timed. The results in @sdk-times exclude DNS, connection establishment, HTTP generation, protocol negotiation, network and server delay. They do not measure throughput or end-to-end latency.
