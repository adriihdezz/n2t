# n2t benchmarks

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

The test target checks the [archived path summaries](../../docs/paper/bench-results/), frame hashes, CPU and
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

| Workload | Main path | Baseline |
| --- | --- | --- |
| Terminal scroll | `n2t-term` with Ghostty VT. Each Enter appends four lines to an already full PTY viewport. | Render the same committed grid on the server side and send a full raw RGBA frame through n2t. |
| Neovim edit | `n2t-nvim` with real embedded Neovim and its line-grid UI. Each F5 replaces the first buffer line. | The same full RGBA path as terminal scroll. |
| Raster update | SDK producer changes one deterministic 64 × 64 patch. Unix sends that damage via a shared buffer with descriptor passing and release. WAN sends a Zstd dirty tile. | Unix sends the same damage as raw socket bytes. WAN sends the entire frame as one Zstd tile. |

The SDK viewer checks frame hashes across variants and repetitions at
640 × 432. Separate setup from measured actions. Compare stream bytes by
direction and report CPU and sampled RSS alongside latency.

## Path, fanout and replay

By default, [build-pair.sh](build-pair.sh) applies [baseline.patch](baseline.patch) in a copy of the current
directory. The patch requires the `v0.3.0-rc3` (RC1–RC3) snapshot to
reconstruct the pre-M1 baseline (the earlier private beta uses its own script
and patch). From the post-M7 tree, set `release` to the unpacked `v0.3.0-rc3`
snapshot root. Keep reports outside the checkout.

Install GNU patch, GNU ld and a C compiler with `-fdebug-prefix-map`.
Keep the source trees stable while the script checks source hashes and
builds both revisions with the candidate Makefile. Save `base.sha256`,
`new.sha256` and toolchain versions with the reports.

```sh
pair=$(bash tools/bench/build-pair.sh "${release:?Set release to the v0.3.0-rc3 snapshot root}")
build/bench/pathbench --baseline "$pair/base/n2t-server" --new "$pair/new/n2t-server" \
  --samples 30 --warmup 3 --rtt-ms 10 --mbps 10 --costs --check-damage > "$pair/path.json"
build/bench/pathbench --pipes --baseline "$pair/base/pipe-server" --new "$pair/new/pipe-server" \
  --burst --burst-echo 3 --rtt-ms 100 --mbps 2 --check-damage > "$pair/bursts.json"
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

For delayed ACKs, compare against the preceding scheduler from
[deferred-baseline.patch](deferred-baseline.patch) in a separate compatible
source copy. Run `build/bench/pathbench --baseline OLD --new NEW --costs --defer-ack`
with the two server paths. Check the [recorded results](../../docs/paper/bench-results/deferred-ack.json)
for both pixel equality and per-commit bytes. Duplicate tiles can pass a pixel check.

For a standalone TCP compression comparison, run

```sh
build/bench/zstd_replay "$pair/new/n2t-server" --rounds 5 --latency --rtt-ms 10 --mbps 100
```

The same server receives raw RGBA in both trials. Only the viewer negotiates
Zstd. Each round tests one pixel, a 128 × 128 noise patch and a full striped
frame. Increase `--timeout` on slow links.

## SDK and codec comparisons

```sh
build/bench/sdkbench "$pair/baseline-src" /tmp/sdk.json "$pair/new-src"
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

For paired grid validation, time a 120 × 40 row-major CELL_GRID_DELTA
with identical compiler flags. Alternate nine pairs on one CPU and compare
median process CPU per grid for ASCII, é and mixed text.

## DRAW prefix replay

The optional offline probe uses the existing Ghostty VT prefix and picker
core. Run from the repository root with an available CPU in place of 2.

```sh
make -j4 BUILD_DIR=build/codex-personal TEST_DIR=tests/bin-codex-personal GHOSTTY="$PWD/build/ghostty-vt" bench-prefix
taskset -c 2 build/codex-personal/bench/prefix_replay > build/codex-personal/prefix.json
```

The terminal starts at 100 × 32 with 31 colored test results. Each action
echoes one character, scrolls four lines or changes both dimensions by one
cell, reversing every eight resizes. The picker filters 240 synthetic
sessions by typing and erasing six application names. Each trace starts
with a complete initial DRAW and includes a complete DRAW per action.
Rendering and fixture generation happen before timing.

Each codec gets one warmup and 30 measured passes with rotating order.
Raw copies the payload in each direction. LZ4 uses default block compression.
Zstd uses level 1 and reused contexts. Both prefix variants start each
pass standalone, then reference the previous original and previous decoded
payload respectively. Only `prefix_ldm` enables long-distance matching.
Every decode must match the original length and bytes. Resize deliberately
tests cross-size reuse offline. With a reset on every resize, use the
standalone baseline for that trace.

JSON reports payload bytes per pass, including the first frame and excluding
framing. `min_raw_zstd_bytes` sums per-frame minima. Latencies are pooled
monotonic medians and nearest-rank p95 in microseconds, including prefix
setup. Process CPU per frame includes both directions, checks and timing.
Memory covers peak combined Zstd context bytes and the largest referenced
base per endpoint. It excludes shared working buffers, fixtures, stack and
allocator overhead. Samples include sizes in frame order, timings in pass
then frame order and process CPU per pass.

## PDF scroll replay

Build the optional probe with the PDF plugin dependencies (Poppler GLib
and Cairo). Select an available CPU in place of 2.

```sh
make -j4 BUILD_DIR=build/codex-bs2 GHOSTTY_PREFIX="$PWD/build/ghostty-vt" GHOSTTY="$PWD/build/ghostty-vt" bench-scroll
taskset -c 2 build/codex-bs2/bench/scroll_replay > build/codex-bs2/scroll.json
```

The PDF core renders `docs/paper/n2t-paper.pdf` at 1.5× into a 960 × 768
RGBA viewport. Each trace starts with a shared base, scrolls down 12 times
and back up 12 times at 16, 48, 120 or 768 pixels per step. Full and
CopyRect paths use independent LZ4 blocks or Zstd level 1 frames. The
dirty baseline compresses each emitted 64 × 64 tile separately with Zstd-1.

CopyRect checks the entire overlap against the previous original frame.
On a match the receiver moves those rows in place and decodes the exposed
strip. A mismatch or viewport jump sends a full tile. Every reconstruction
must match the renderer byte for byte. JSON reports successful copies and
modeled wire bytes per 24 updates, excluding the initial base. Count 12
header bytes and 26 metadata bytes per raster tile, plus 16 bytes per
[RFB CopyRect](https://www.rfc-editor.org/rfc/rfc6143#section-7.7.2).
Transport framing and common commit messages are excluded.

After one warmup, 30 passes rotate method order. JSON includes raw samples,
median and nearest-rank p95 wall times and mean process CPU per update in
microseconds. CPU covers both directions. Timing includes overlap checks
and framebuffer updates, excluding rendering, dirty tile extraction,
final equality checks, network and presentation.

## Terminal echo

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

Compare `decoded_sha256` and downstream bytes per key with DRAW_ZSTD off
and on. Check both shaped queues for traffic, drops and retransmissions.
Timing ends at decoded commit, before display rendering.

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

Use `baseline` for direct Xlib, `local` for SDL and a PTY, `idle` for viewer
CPU after settling and `ssh` for the bridge. Report the first key after idle
separately. Xvfb readback excludes physical display latency.
