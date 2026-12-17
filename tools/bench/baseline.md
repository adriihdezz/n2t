# Rebuild the benchmark baseline

[baseline.patch](baseline.patch) reconstructs the saved server and C SDK
sources used for the performance comparisons. Run from the candidate root
with Bash, GNU coreutils, GNU Make, GNU patch, a C compiler supporting
`-fdebug-prefix-map`, GNU ld, pkg-config, Lua, LZ4, Zstd and libsodium
development files, and the native benchmark build (`make benchmarks`). The default path benchmark needs loopback TCP.
For preconnected pipes on Linux, follow [PATHBENCH.md](PATHBENCH.md)
after building the pair. The SDK benchmark needs Unix socket pairs.

By default, `build-pair.sh` uses the current directory as patch input.
Reconstructing the pre-M1 baseline requires the `v0.3.0-rc3` (RC1–RC3)
snapshot. The patch does not apply to the post-M7 tree. From the candidate
root, set `release` to the unpacked `v0.3.0-rc3` snapshot root and keep both
trees stable. For the earlier private beta ZIP, use its own script and patch.

```bash
set -e
bench=$(bash tools/bench/build-pair.sh "${release:?Set release to the v0.3.0-rc3 snapshot root}")
src=$bench/baseline-src

# Both SDK binaries use the same source snapshots as the servers.
build/bench/sdkbench "$src" "$bench/sdk.json" "$bench/new-src"
build/bench/pathbench \
  --baseline "$bench/base/n2t-server" --new "$bench/new/n2t-server" \
  --samples 30 --warmup 3 --rtt-ms 10 --mbps 10 > "$bench/path.json"
printf '%s\n' "$bench/path.json" "$bench/sdk.json"
```

[build-pair.sh](build-pair.sh) prints its temporary directory on success.
It checks the reconstructed file names and SHA-256 digests before compiling.
A patch can apply cleanly while leaving unrelated changes in the baseline.
Keep `base.sha256` and `new.sha256` with the results. They cover the copied
C sources and headers. Both builds use a copy of the candidate Makefile.
Compiler, dependencies, Makefile, benchmark drivers and environment remain
separate inputs. The builds also produce `libn2t.a` and
`pipe-server`. The latter uses a shared copy of the benchmark entry point
and Make fragment in the temporary directory.

The script maps each source root to `.` in debug information. Earlier
server hashes include machine-specific paths. To check repeatability
with the same inputs and toolchain, run this after the first build.

```bash
again=$(bash tools/bench/build-pair.sh "${release:?Set release to the v0.3.0-rc3 snapshot root}")
for role in base new; do
  cmp "$bench/$role.sha256" "$again/$role.sha256"
  cmp "$bench/$role/n2t-server" "$again/$role/n2t-server"
  cmp "$bench/$role/pipe-server" "$again/$role/pipe-server"
done
```

See [PATHBENCH.md](PATHBENCH.md) for the path workload and output fields.

## Regenerate after source changes

From the final release source root, set `original` to an absolute path to the
preserved original baseline source tree. Generate the patch from release to
baseline using GNU diff:

```bash
set -e
original=/path/to/original/baseline
test -f "$original/server/main.c"
test -f "$original/libn2t/n2t_client.c"
sources() (
  cd "$1" || exit
  shopt -s nullglob
  printf '%s\n' server/*.[ch] libn2t/*.[ch] protocol/*.[ch] thirdparty/{conf,flag}.h
)
patch_tmp=$(mktemp /tmp/n2t-baseline-patch.XXXXXX)
(
  while IFS= read -r file; do
    from=$file to=$original/$file left=a/$file right=b/$file
    if [[ ! -f $from ]]; then from=/dev/null left=/dev/null; fi
    if [[ ! -f $to ]]; then to=/dev/null right=/dev/null; fi
    diff -u --label "$left" --label "$right" "$from" "$to" ||
      [[ $? == 1 ]] || exit 1
  done < <({ sources .; sources "$original"; } | LC_ALL=C sort -u)
) > "$patch_tmp"
cp "$patch_tmp" tools/bench/baseline.patch
```

Rebuild in a fresh temporary tree with the commands above. With `src` set to
that tree, verify the full file list and contents against the original:

```bash
diff -u <(sources "$original") <(sources "$src")
while IFS= read -r file; do
  cmp "$original/$file" "$src/$file"
done < <(sources "$original")
```

## Check SDK input while output is queued

The default SDK comparison caps writes at 1,024 bytes to reproduce the
archived workload. For a separate regression check with uncapped writes,
use the same source roots and a different report path.

```bash
build/bench/sdkbench --check-input "$src" "$bench/input.json" "$bench/new-src"
```

Omit the last argument to test the current working tree as the candidate.
Each attempt starts with a ready 19-byte key and 65,535 text bytes queued.
The timer covers one SDK step through frame retrieval. Four cases leave
output undrained. They use a Unix stream socket pair, two pipes, two
pipes with the output prefilled to capacity, and the same full pipe with
one-byte reads. The split cases force partial reads without pacing input.

In the fifth case, `split_drain_pipe64`, the harness drains the prefill
once just before the second one-byte read if a write has already blocked.
This keeps input continuously readable. The timed interval includes the
drain syscall. `reads_at_first_write` counts input read attempts by the
first successful write, or zero if none succeeded.

The report counts write attempts and accepted bytes before the first
`readv` separately from totals through delivery. A blocked write counts
as an attempt. `input_failures` counts retained attempts that violate any
check, including delivery failures. An older reference can fail these
checks by design. Exit status 1 after reporting indicates a candidate
failure in either run.

- Read before writing, deliver the correct key and leave output pending.
- Make write progress on empty streams. On an undrained full pipe, attempt output
  and observe only `EAGAIN`.
- With split reads, avoid retrying a blocked write on every read.
- In the drain case, block on output after the first fragment and resume
  writing before reading the final fragment.

These checks target the current SDK scheduling policy. They set no
wall-clock performance threshold. The harness requires Linux pipe size
queries and GNU linker wrapping of the stdio transport's vector I/O.
