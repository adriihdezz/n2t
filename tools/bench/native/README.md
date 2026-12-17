# Native benchmarks and bridge smoke test

For the [desktop migration](../../../ROADMAP.md#product-migration), compare the [M0 baseline](../../../docs/migration/baseline.md) with the [M7 validation](../../../docs/migration/m7-validation.md) and [post-review retest](../../../docs/migration/m7-validation.md#post-review-retest-2026-12-17). Physical Hyprland, hardware latency, live tailnet/WAN and per-operation traffic measurements remain open. Keep the viewport, renderer, dataset and link settings fixed across runs.

Run from the repository root on Linux. For a separate build, pass
`BUILD_DIR=/tmp/my-build TEST_DIR=/tmp/my-tests` to make and substitute
those paths below. The default benchmark commands share one C++17 executable
and the generated protocol codecs in `libn2t.a`. The PTY fixture is C.

```sh
make -j4 benchmarks
make test-bench-native
make smoke-bridge
```

Install the normal n2t build dependencies, a C++17 compiler, pkg-config
and development packages for jsoncpp, OpenSSL libcrypto, liblz4, libzstd
and zlib. The P7.2 archive tests and runner also need SDL3, SDL3_ttf,
Lua, libsodium and a built Ghostty VT prefix with headers and shared
library. The test target uses the configured Ghostty build when available
and falls back to `build/ghostty-vt`. Override with
`make test-bench-native BENCH_GHOSTTY=/path/to/prefix`.

The test target checks the archived path summaries, frame hashes, CPU and
traffic calculations, burst and snapshot checks, replay timing and input
probes, per-commit sizes and both P7.2 tables. Exact archived Zstd sizes
require the recorded library version. For live text replay and corruption
checks, install Neovim and run with the archived font. Set `ghostty` to
the absolute prefix so the temporary build can load the shared library.

```sh
ghostty="$PWD/build/ghostty-vt"
export LD_LIBRARY_PATH="$ghostty/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
P72_TEXT=1 make test-bench-native BENCH_GHOSTTY="$ghostty"
```

Set `P72_FONT` if the font moved. It must match the archived SHA-256. The independent
`tests/bin/bench/smoke_bridge [BUILD_DIR]` test starts a private server and
checks default, hinted and non-Zstd bridge viewers for identical pixels,
the large replay sizes and a single raw pixel delta.

## One-key terminal echo (S1)

Build the optional SDK probe with an existing Ghostty prefix. Stage its
library under `$ORIGIN/ghostty-vt/lib` because `env -i` clears
`LD_LIBRARY_PATH`. Run the entire block in Bash
with Linux user/network namespaces and iproute2. Set `profile=shaped` for
a second run with independent 20 ms, 10 Mbit/s queues in each direction.
As in `tests/native/network_loss.sh`, only the new namespace touches
loopback. Never run the inner commands on the host.

```bash
B=$(mktemp -d)
ghostty="$PWD/build/ghostty-vt"
make -j4 BUILD_DIR="$B" TEST_DIR="$B/tests" GHOSTTY="$ghostty" bench-echo
mkdir -p "$B/ghostty-vt"
cp -a "$ghostty/lib" "$B/ghostty-vt/"
profile=plain
unshare -Urn env -i PATH=/usr/bin:/bin bash -eu -s -- "$B" "$profile" <<'NS'
ip link set lo mtu 1500 gso_max_segs 1 up
if [[ $2 == shaped ]]; then
    tc qdisc add dev lo root handle 1: prio
    tc filter add dev lo parent 1: protocol ip prio 1 u32 match ip sport 7420 0xffff flowid 1:1
    tc filter add dev lo parent 1: protocol ip prio 2 u32 match ip dport 7420 0xffff flowid 1:2
    tc qdisc add dev lo parent 1:1 handle 10: netem delay 20ms rate 10mbit
    tc qdisc add dev lo parent 1:2 handle 20: netem delay 20ms rate 10mbit
fi
"$1/bench/echo-zstd"
sleep .15
tc -s qdisc show dev lo
grep '^Tcp:' /proc/net/snmp
NS
```

The probe runs five pairs with DRAW_ZSTD off then on. Each trial uses a
fresh server, private runtime directory, Unix-connected `n2t-term` and
one plaintext TCP viewer on 127.0.0.1:7420.
The raw PTY writes 23 lines and a prompt into a 64×24 grid. After three
warmups per trial, the probe pools 30 printable keys per trial for
nearest-rank p50 and p95. Timing starts before key press, text and release
and ends at decoded commit after copying the draw and checking every cell.
ACKs (two credits), setup and display rendering are outside the measurement.

The probe checks negotiated caps, one draw per key, consecutive commits
and identical decoded draw and commit payloads including warmups. Compare
`decoded_sha256` across profiles. A linker wrapper observes actual draw
flags and sizes before SDK expansion. S1 saw 0 then 150 compressed draws
and 11,408.5 then 1,110.77 downstream bytes/key including both n2t headers
and any compression length prefix. TCP/IP and ACKs are excluded. Check both
shaped queues carried traffic, drops were zero and TCP `RetransSegs` was
zero. Latency depends on host load.

## Path, fanout and replay

By default, `build-pair.sh` applies `baseline.patch` in a copy of the current
directory. The patch requires the `v0.3.0-rc3` (RC1–RC3) snapshot to
reconstruct the pre-M1 baseline (the earlier private beta uses its own script
and patch). From the post-M7 tree, set `release` to the unpacked `v0.3.0-rc3`
snapshot root. Keep reports outside the checkout.

```sh
pair=$(bash tools/bench/build-pair.sh "${release:?Set release to the v0.3.0-rc3 snapshot root}")
build/bench/pathbench --baseline "$pair/base/n2t-server" --new "$pair/new/n2t-server" \
  --samples 30 --warmup 3 --rtt-ms 10 --mbps 10 --costs --check-damage > /tmp/path.json
build/bench/pathbench --pipes --baseline "$pair/base/pipe-server" --new "$pair/new/pipe-server" \
  --burst --burst-echo 3 --rtt-ms 100 --mbps 2 --check-damage > /tmp/bursts.json
build/bench/fanout "$pair/new/pipe-server" --blocked --check-damage
build/bench/fanout "$pair/new/pipe-server" --large-replay --check-damage
build/bench/zstd_replay "$pair/new/n2t-server" --rounds 5 --check-wire
build/bench/zstd_replay "$pair/new/pipe-server" --pipes --probe-input --defer-decode \
  --latency --check-wire --check-latency --rounds 3 --rtt-ms 40 --mbps 10 --timeout 120
```

* `pathbench` compares local and shaped paths, including readiness, input
  delivery, committed raster updates and text. It measures each direction
  separately. `--costs` adds server process CPU and signed mean deltas.
  `--burst` sends eight keys during the initial raster and `--burst-echo N`
  adds N committed responses. Damage checking expects a full-frame baseline.
* `fanout` rotates three viewer credit schedules. Omit both blocking switches
  for normal operation. Large replay implies blocking and records server CPU.
* `zstd_replay` shapes only the viewer. RTT and bandwidth default to zero
  for an unpaced link. Latency checking requires positive bandwidth and at
  least three rounds. Input probing requires pipes. Deferred decoding moves
  pixel processing past the commit and key timers. All modes verify RGBA.

## Paired cell grid validation

Build each revision's `libn2t.a` with the same compiler and flags in separate
build directories. Save this as `grid.c` outside the checkout. It times one
120×40 row-major CELL_GRID_DELTA in process CPU nanoseconds per grid.

```c
#include "n2t_draw.h"
#include <stdio.h>
#include <time.h>

int main(void)
{
    uint8_t cells[4800 * 22], wire[sizeof cells + 22];
    int used = 0;
    for (int i = 0; i < 4800; ++i) {
        n2t_cell c = {i % 120, i / 120, UINT32_MAX, 0, 0, {"A", 1}};
        int n = n2t_encode_cell(cells + used, sizeof cells - used, &c);
        if (n <= 0) return 1;
        used += n;
    }
    n2t_draw_cell_grid_delta grid = {0, 0, 8, 16, {cells, used}};
    int n = n2t_encode_draw_cell_grid_delta(wire, sizeof wire, &grid);
    if (n <= 0) return 1;
    n2t_draw_iter it;
    n2t_draw_command cmd;
    clock_t start = clock();
    for (int i = 0; i < 5000; ++i)
        if (n2t_draw_iter_init_commands(&it, (n2t_bytes){wire, n}) ||
            n2t_draw_iter_next(&it, &cmd) != 1) return 1;
    printf("%.1f\n", 1e9 * (clock() - start) / CLOCKS_PER_SEC / 5000);
}
```

From each source root, with `B` set to its build directory, run
`cc -O2 -Iprotocol -Ilibn2t /path/to/grid.c "$B/libn2t.a" -o "$B/grid"`.
Run nine pairs on one available CPU (`taskset -c 2 "$B/grid"`), alternating
which revision runs first. Compare medians. Repeat with `{"é", 2}` in UTF-8.

For a separate server comparison, build `"$B/pipe-server"` with
`make -f Makefile -f tools/bench/pipe-server.mk BUILD_DIR="$B" "$B/pipe-server"`.
Use the same driver for both servers with an unshaped `wire.hpp` Rig, one
producer and one or three viewers. Commit the ASCII grid on a 960×640 surface.
Each viewer checks sequence and command bytes, ACKs with credit 1 and waits
for PONG before the next commit. Measure server CPU with `rig.cpu.boundary()`
after 20 warmups and again after 500 more commits. Divide the returned
interval by 500 and pair runs as above.

## SDK and codec comparisons

```sh
build/bench/sdkbench "$pair/baseline-src" /tmp/sdk.json .
build/bench/sdkbench "$pair/baseline-src" /tmp/input.json --check-input
build/bench/sdkbench "$pair/baseline-src" /tmp/upgrade.json --check-upgrade
build/bench/codec_compare > /tmp/codecs.json
```

SDK comparisons compile the existing C harnesses with cc and GNU linker
wrappers. The optional third positional argument selects the candidate
source tree and defaults to this checkout. The two check modes are mutually
exclusive. Each report includes two runs of 500 retained attempts per case
and build, status counts, timings, operation counts and sample hashes.
Codec comparison needs pdftoppm and ImageMagick convert, the paper source
and its PDF. It verifies gzip, Zstd and LZ4 round trips and reports process
CPU and estimated transfer time alongside raw sizes.

## P7.2 end-to-end trials

Install Neovim, Typst and a monospace font. Fontconfig locates the default
font. The runner builds the peers, server and plugins in a private temporary
directory. It uses a Unix socket and loopback TCP for standard trials.
SSH trials use the current user, private ephemeral keys, a local OpenSSH
daemon in inetd mode, and a bridge. They need ssh, ssh-keygen and sshd.
Set `ghostty` to the absolute prefix. The temporary build needs
`LD_LIBRARY_PATH` to find the shared library at runtime.

```sh
ghostty="$PWD/build/ghostty-vt"
export LD_LIBRARY_PATH="$ghostty/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
build/bench/run --ghostty-prefix "$ghostty" --actions 3 --warmup 1 --repeats 1 --output /tmp/n2t-trials
build/bench/run --ghostty-prefix "$ghostty" --ssh --output /tmp/n2t-ssh-trials
```

Defaults are 30 actions, 6 warmups, 3 repeats, 40 ms RTT and 20 Mbit/s per
direction. Use `--rtt-ms`, `--mbps`, `--jobs`, `--nvim`, `--font`,
`--ghostty-prefix` and `--sshd` to select the profile, build parallelism
and local dependencies. The default prefix is `build/ghostty-vt`. The
default output is a fresh directory under /tmp for standard runs and
`/tmp/n2t-bench-ssh` for SSH. A successful run publishes JSON, Typst and PDF.
JSON retains per-action hashes and latency, per-role process-tree CPU and
sampled RSS, stream totals and build metadata. Native reports identify the
runner compiler in the `compiler` field. Archived reports stay unchanged.

## Terminal key to visible pixel

The optional Linux probe needs procfs, Xvfb with XTEST and the X11 and
Xtst development files used by the desktop smoke tests. SSH also needs
OpenSSH client, keygen, server and an account usable by the local fixture.

```sh
make -j4 bench-visible GHOSTTY="$PWD/build/ghostty-vt"
build/bench/visible baseline
build/bench/visible local --samples 20
build/bench/visible idle --samples 20
build/bench/visible ssh
```

Each invocation starts a cookie-protected 1024×768×24 Xvfb with TCP disabled
and verifies the X socket peer against its child PID and UID before input.
It ignores the inherited display and uses a temporary home. The supervisor
allows 50 seconds plus the idle pauses and up to three seconds for
descendant cleanup. Use TERM or INT to cancel. A forced kill of the
supervisor bypasses cleanup.

* `baseline` receives the XTEST key and paints a 4×4 rectangle directly
  through Xlib. This measures a minimal X11 path. Do not subtract it.
* `local` uses the SDL software viewer, Unix socket server, n2t-term and
  a raw PTY responder. The responder requires alternating r/g bytes and
  changes the entire terminal background to red/green with ANSI erase.
* `idle` uses one `local` viewer. After 3 s to settle, it measures 10 s
  without input or pixel polling. JSON `gui_idle` sums per-thread deltas
  from `/proc/PID/task/TID/{schedstat,status}` for the GUI alone. It gives
  elapsed seconds, CPU ms and percent of one core, and voluntary context
  switches both total and per second. Switches only approximate wakeups.
  The probe rejects changes in the thread set between snapshots.
  It then pauses 300–330 ms before each key, including warmups. The
  separate `first_key_ms` value records the first key after the long idle
  interval. This key is still excluded from the sample percentiles. Repeat
  the probe for more long-idle observations.
* `ssh` moves the viewer connection through OpenSSH and n2t-bridge. A
  pipe-connected sshd uses disposable keys and a forced bridge command.
  The terminal stays on the server side. No network delay is added.

The monotonic timer starts just before XTEST press/release and ends on the
first XGetImage read of the expected center pixel on the Xvfb root. The
previous color must match before each key. Misses sleep 100 µs between
reads. Outside `idle`, keys follow changes after deterministic 10–30 ms pauses.
JSON includes ordered milliseconds, median and nearest-rank p95/p99 and
maximum after six warmups. Use `--samples N` for 1–500 retained keys
(default 100). Repeat with reversed order to check for load effects.

This includes scheduling and readback overhead. It measures a full-screen
color change in a virtual framebuffer, excluding startup, physical keyboard,
display scanout and WAN latency. Small text edits can cost much less.
