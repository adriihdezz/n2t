# Reproducible source capture

## Source archives and the planned runtime

This page documents source distribution. The [product vision](product.md#what-gets-distributed) describes a future headless core, separately selectable viewer and standard and user plugins. The [migration plan](../ROADMAP.md#product-migration) tracks their delivery. Neither archive below is a standalone binary release.

For new captures, check that both formats include `docs/product.md` and `docs/guide.md`. The full snapshot also carries the roadmap, architecture paper and wire draft. Historical hashes below belong to their original inputs. Do not overwrite those artifacts to update the documentation.

Before offering a runtime bundle, test it outside the build tree. Verify server startup with no graphics libraries, discovery from both plugin locations, remote use without a local copy of the app and continued operation when optional plugins are omitted. Inspect library search paths, optional runtime assets and redistribution notices for each shipped component.

## Planned release

**v0.3.0** is the planned version for the unreleased working tree. The frozen
private beta and the historical v0.1.0 and v0.2.0 archives are separate.
The local candidate in `build/dist/v0.3.0-rc3/` was captured on 16 December
2026. Two independent captures produced identical bytes for both files.

| File | SHA-256 |
| --- | --- |
| `n2t-snapshot.tar.gz` | `11df599c5ff84687bfc67c06cbc9c2f6314756373be78dfbb692de716e833114` |
| `n2t-source.zip` | `9f347b358793cd6d2f9173eb6cc29e0b9e55853544d7f5db38cd2e7b9a0d235b` |

A fresh snapshot extraction passed `make test smoke test-gen smoke-cli` using
the existing pinned Ghostty VT library. Two isolated tsnet runs verified
compressed and raw replay against the extracted server. This verification
record was added after capture so it does not change the archived bytes.

## Private beta ZIP

Keep the verified `build/n2t-source.zip` frozen. Its SHA-256 is
`0e4923ddc2095db441eee8d81eacc1110dddd316308c064dab8ff992624f6d2d`.
That beta predates `DRAW_ZSTD`. The current candidate adds negotiated draw
compression, shared encoding during broadcast and a native echo benchmark.
Use each extraction's own baseline patch. Plain `make package` would replace
the beta.

Stop edits and generators before capture. Review the shared `inputs` list in `tools/dist.sh` against the working tree. Its globs include untracked and ignored matches, so check for private files and add any missing source paths. Use a trusted local tree and build directory.

With Info-ZIP installed, run from the project root.

```sh
make package BUILD_DIR=build/candidate &&
  cd build/candidate &&
  unzip -tq n2t-source.zip &&
  unzip -Z1 n2t-source.zip &&
  sha256sum n2t-source.zip > n2t-source.zip.sha256 &&
  sha256sum -c n2t-source.zip.sha256
```

Each run replaces `n2t-source.zip` in `BUILD_DIR` (default `build`). Check the listing under `n2t-source/` for sources, tests, build files, protocol bindings, vendored headers and notices, license and contributor docs. Exclude local state, Git history, binaries, papers, PDFs, reports and the Ghostty checkout. Keep the exact ZIP and digest together for [patch review and pinned Ghostty setup](../COLLABORATORS.md).

## Release recovery and cleanup

On 16 December 2026, `build/dist` was missing after earlier successful checksum checks. The recorded sizes were 41,212,220 bytes for v0.1.0 and 41,461,862 bytes for v0.2.0. Size alone cannot authenticate a backup. Compare any recovered v0.2.0 archive with the [recorded SHA-256](../ROADMAP.md#v02-release-checklist). For v0.1.0 obtain the original checksum from a trusted independent backup. No digest for that version was recovered here.

The old `make clean` removed the entire default build and test directories even with private overrides. What removed the archives remains unknown. The revised target lists generated outputs under `BUILD_DIR` and `TEST_DIR`, leaving `build/dist` and unrelated top-level files in place. Generated subdirectories such as `obj` are still removed recursively. Keep release backups outside the build tree. `make test-clean` substitutes `echo` for removal and checks the paths.

## Full snapshots

`make dist` writes `n2t-snapshot.tar.gz` and `n2t-snapshot.tar.gz.sha256` under `DIST_DIR` (default `build/dist`). The archive extracts into `n2t-snapshot/`. The packager refuses to replace either file. Today's native CLI and picker differ from the frozen Python and Tk sources. Never publish a snapshot as a recovered release.

Freeze edits and review `git status --short -uall` and `git ls-files -oi --exclude-standard --directory`. Review the working files selected by `inputs` in `tools/dist.sh`, including untracked matches. Update that list for new directories or file types. Keep generated protocol bindings, vendored notices, Go module files and the tracked documentation PDFs. Run `git submodule update --init thirdparty/ghostty` in a fresh checkout. The full snapshot includes the clean submodule's Git archive at the pinned revision.

From the project root, use Bash, GNU Make, Git, GNU tar, coreutils and gzip. Compare two captures in fresh directories.

```bash
export LC_ALL=C
out=$(mktemp -d)
make dist DIST_DIR="$out/a" && make dist DIST_DIR="$out/b" &&
  (cd "$out/a" && sha256sum -c *.sha256) &&
  cmp "$out"/{a,b}/n2t-snapshot.tar.gz
git ls-files -co --exclude-standard | grep -vE '(/\.gitkeep|^thirdparty/ghostty/?)$' | sort -u > "$out/expected"
tar -tzf "$out/a/n2t-snapshot.tar.gz" | grep -v '/$' | cut -d/ -f2- |
  grep -v '^thirdparty/ghostty/' | sort | diff -u "$out/expected" -
```

Resolve any project file differences before retaining the archive and checksum together. Record tool versions and preserve executable bits. This checks source archive bytes only. Building still needs the [development dependencies](guide.md#quick-start) and may fetch Zig or optional Go dependencies.
