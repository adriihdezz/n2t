# P7.2 end-to-end benchmark

See [the native benchmark guide](native/README.md) for all drivers, archive checks and bridge tests.

The P7.2 text peers use raw draw lists. For the separate remote terminal
experiment in the [paper](../../docs/paper/n2t-paper.pdf), the viewer
offered `DRAW_LIST | ZSTD | DRAW_ZSTD` over TCP. Include `REMOTE_REPLAY`
through a Unix bridge. Omit only `DRAW_ZSTD` for a raw control. Count
bytes before SDK expansion, including the four-byte prefix, frame header
and commit. Compare decoded commands and sequences across both settings.
The [server regression](../../tests/test_server.c) checks the 4 KiB
boundary, slow spectators, snapshots, splitting and raw fallback.

Run from the repository root on Linux with GNU Make, C and C++17 compilers,
pkg-config, JsonCpp, libcrypto, zlib, Lua, libsodium, LZ4, Zstd, SDL3 and SDL3_ttf development packages,
Neovim, Typst and a monospace font. Fontconfig locates the default font.
Supply `--font` to choose a specific font file. The terminal build needs the
vendored Ghostty VT library and headers already built or installed. The runner
builds `n2t-term` in a temporary directory. Set `ghostty` to the absolute
prefix so the build and runtime loader use the same library. If using a
Neovim AppImage on a machine without FUSE, use an
extracted executable with `--nvim`, or set `APPIMAGE_EXTRACT_AND_RUN=1`.

```sh
make benchmarks
ghostty="$PWD/build/ghostty-vt"
export LD_LIBRARY_PATH="$ghostty/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
build/bench/run --ghostty-prefix "$ghostty"
```

This writes `p7.2-benchmark.typ`, its compiled PDF and the raw JSON to
a fresh `/tmp/n2t-bench-results-*` directory after every case succeeds. Use
`--output` to choose another directory. Build products, fixtures,
sockets and process logs live in an isolated temporary directory. The run
connects only to a private Unix socket and loopback TCP. It needs permission to
bind those sockets and to allocate and pass a Linux shared-memory file
descriptor. It needs neither root nor traffic-control setup.

This shorter run writes results outside the checkout.

```sh
build/bench/run --ghostty-prefix "$ghostty" --actions 3 --warmup 1 --repeats 1 --output /tmp/n2t-bench-smoke
```

## Cases

| Workload | Main path | Baseline |
| --- | --- | --- |
| Terminal scroll | `n2t-term` with Ghostty VT. Each Enter appends four lines to an already full PTY viewport. | Render the same committed grid on the server side and send a full raw RGBA frame through n2t. |
| Neovim edit | `n2t-nvim` with real embedded Neovim and its line-grid UI. Each F5 replaces the first buffer line. | The same full RGBA path as terminal scroll. |
| Raster update | SDK producer changes one deterministic 64 × 64 patch. Unix sends that damage via a shared buffer with descriptor passing and release. WAN sends a Zstd dirty tile. | Unix sends the same damage as raw socket bytes. WAN sends the entire frame as one Zstd tile. |

All cases use the real `n2t-server`, an SDK viewer and a 640 × 432
viewport. For text, the framebuffer adapter uses an extra local viewer
and producer session to consume the same plugin output and forward input
to the plugin. Both paths use the project's SDL software renderer with
the same retained cell state and font. The runner compares a hash of each
measured RGBA frame across variants and repetitions. A mismatched frame,
a missing frame, or an unexpected frame sequence fails the run.
After timing each draw frame, the viewer checks the retained characters
against the expected terminal viewport or editor buffer, including setup
and warm-up. It treats absent and empty cells as spaces and excludes the
editor command line. The framebuffer path remains a pixel comparison.

For raster, the runner first paints the entire sequence offline with the
producer fixture, including initialization and warm-up. It checks every
measured viewer hash against the corresponding source image. This catches
stale or damaged frames even when all transports agree. The reference
process exits before trials begin and shares the producer's paint logic.

Run `make test-bench-native` from the repository root to build
in a temporary directory, verify both archived P7.2 tables and frame hashes,
and test a one-action replay delay. This uses the default Ghostty build and
the benchmark build dependencies. It needs no listening network socket or SSH
setup.

Run the following to also replay both live text fixtures against the
archived hashes and exercise incorrect job numbers and a stale counter.
Reuse the Ghostty prefix and `LD_LIBRARY_PATH` above.

```sh
APPIMAGE_EXTRACT_AND_RUN=1 P72_TEXT=1 make test-bench-native BENCH_GHOSTTY="$ghostty"
```

This requires a PTY, Neovim, GNU linker wrapping and the archived font
(set `P72_FONT` if it moved). The test verifies the font SHA-256. Changes
in the editor or rendering dependencies can also change the pixels.
Only the temporary test executables substitute preconnected pipes for
URI connections. This check measures no network performance.

## Measurement

- **Latency** starts immediately before the viewer submits the SDK input
  and ends after the matching committed frame is rendered to host memory
  or all raster tiles for that commit are copied into the viewer framebuffer.
  Actions are serialized. Initialization and warm-up are excluded.
- **WAN bytes** are counted on the shaped stream in both directions
  between commit/ACK boundaries. The full-duplex relay schedules byte
  serialization and propagation separately in each direction. The default
  profile is 40 ms RTT and 20 Mbit/s per direction. Text places the viewer
  across the link. Raster places the producer across the link to measure
  upload traffic. The local raster viewer receives raw RGBA tiles, with a
  full snapshot on attach or resync and damage tiles when it has acknowledged
  the preceding raster base commit.
  The counters include n2t headers and exclude TCP/IP headers and local
  Unix and shared-memory traffic.
- **CPU and RSS** come from Linux `/proc` for the server, viewer, producer
  and any framebuffer adapter, including their children. CPU is user plus
  system time with kernel tick granularity. RSS is sampled every 20 ms
  and at measurement boundaries. Summing RSS can count shared pages more
  than once. CPU includes the viewer’s full-frame checksum and draw grid
  validation, which run after the latency timer stops. The orchestrator
  and relay are excluded.
- The Typst table pools latency samples across runs and reports nearest-rank
  p50/p95, median run CPU per action, largest sampled RSS sum, and mean WAN
  bytes per action. JSON retains each sample and per-role run totals, plus
  the environment and dependency information. Use `--repeats`, `--actions`,
  `--warmup`, `--rtt-ms` and `--mbps` to vary the run.

The default link models rate and propagation on one host using plaintext n2t.
Packet loss, congestion, and IP-level byte overhead are outside its scope. Latency
ends at a software framebuffer. The text baseline uses raw RGBA without a
desktop compression codec. The benchmark covers one viewer and one action
at a time.

## Optional OpenSSH WAN cases

Run this smoke test outside the network sandbox so the benchmark can bind
its private Unix sockets. It also works with a Neovim AppImage on a host
without FUSE.

```sh
APPIMAGE_EXTRACT_AND_RUN=1 build/bench/run --ghostty-prefix "$ghostty" --ssh \
  --actions 3 --warmup 1 --repeats 1 --output "$(mktemp -d /tmp/n2t-ssh-smoke.XXXXXX)"
```

`--ssh` runs the six WAN cases with the same workloads, baselines, frame hash
checks and WAN settings. It writes `p7.2-ssh-benchmark.typ`, PDF and JSON to
`/tmp/n2t-bench-ssh` by default. It requires OpenSSH `ssh`, `ssh-keygen` and
`sshd` (`--sshd` can select an executable), and a local account that the
installed OpenSSH server can authenticate by key with PAM disabled. On
distributions with a privilege separation directory requirement, the directory
must already exist.

Each invocation generates disposable Ed25519 host and user keys inside its
private temporary directory. Each trial starts a fresh `sshd -i` on pipes
and uses the SDK's SSH stdio transport. The client pins the generated host
key, and the server accepts the generated user key and forces the repository's
`n2t-bridge` command. ProxyCommand connects only to a private Unix socket. The
run opens no TCP listeners and needs no SSH system configuration changes.

The existing WAN shaper schedules and counts encrypted bytes in both
directions with SSH compression disabled. A plaintext tap after decryption
supplies the warm-up and final commit/ACK boundaries. The byte interval
excludes connection setup and teardown. SSH channel control bytes scheduled
near either boundary may fall into the adjacent interval. CPU and RSS include
the SSH and bridge processes. The JSON reports directional totals under
`ssh_stream_bytes`, and the Typst table reports mean bytes per action.
