# Reproducible source capture

## Clean Linux installations

Run `tests/test_m7_3_install.sh` from the full tree with the [desktop dependencies](guide.md#quick-start), a built `build/ghostty-vt`, the pinned Ghostty checkout, Info-ZIP, binutils, Python 3.10+, Xvfb, ImageMagick 7 and Typst. The test creates a private `$HOME/.n2t-m73-pkg`, refuses an existing directory and removes its fixture on exit. Both builds use a fresh extraction of the source ZIP. The paper and draft compile from the full tree.

- **Headless** — Build `make core`. Copy `n2t`, `n2t-server`, `n2t-bridge` and `n2t_config.lua` together. The test denies graphics package queries, checks all three executables with `ldd` and starts, queries and stops the relocated service.
- **Desktop** — Build `make programs`. Copy the same files, the sibling `n2t-*` executables, staged `plugins/` pairs and `ghostty-vt/lib/libghostty-vt.so*` with their relative links intact. After moving, both terminal paths resolve the bundled library via `$ORIGIN`. For a private prefix set `N2T_PLUGIN_PATH="$prefix/plugins"` before starting the manager. This replaces the standard search directory. The system install uses `/usr/lib/n2t/plugins`.
- **User extensions** — Install the executables from `examples/external-{app,picker,viewer}` under `$HOME/.local/share/n2t/plugins`. The test removes the PDF and web programs and manifest pairs, checks missing-app errors and repeats the [external demonstrations](../tests/test_m6_2_external.sh) using the installed programs. The test host links the extracted server objects to supply authorized channels for preview and layout.

On the Linux verification host, all 14 standard entries were selected, including web and PDF. After their removal, no remaining executable linked CEF or Poppler. All eight external checks passed, including three user plugin selections, remapped help, live preview, tab switching and reconnection in both viewers.

PDF requires Poppler GLib and Cairo to build with `programs`. Web builds only when CEF is detected and needs [separate runtime assets](../plugins/web/README.md). Neither source archive is a self-contained binary release. Preserve `LICENSE`, the [vendored notices](../thirdparty/README.md), `thirdparty/fstr.LICENSE`, the utf8proc license and the Ghostty license when distributing the corresponding components. Review additional runtime dependencies separately.

The 17 December 2026 working tree selects migration reports, baseline and M7 JSON (including repeat samples), public headers, schema, bindings, protocol tests, RFC sources and license, plugin manifests and external examples for both archives. The full snapshot adds the roadmap, paper, PDFs and pinned Ghostty source.

**Before `make dist`**, run `make docs`, verify the PDFs in `build/docs/`, then copy `n2t-paper.pdf` to `docs/paper/` and `n2t-protocol.pdf` to `docs/rfc/`. Alternatively, compile directly into those directories with `typst compile --root .` and verify both files there. `tools/dist.sh` reads only those copies.

## Planned release

The unreleased working tree targets **v0.3.0**. The frozen beta and earlier releases are separate.

### v0.3.0-rc3 snapshot

Two captures on 16 December 2026 produced identical files in `build/dist/v0.3.0-rc3/`. RC3 predates the 17 December fixes and [M7.1 post-review retest](migration/m7-validation.md#post-review-retest-2026-12-17). These hashes apply only to RC3.

| File | SHA-256 |
| --- | --- |
| `n2t-snapshot.tar.gz` | `11df599c5ff84687bfc67c06cbc9c2f6314756373be78dfbb692de716e833114` |
| `n2t-source.zip` | `9f347b358793cd6d2f9173eb6cc29e0b9e55853544d7f5db38cd2e7b9a0d235b` |

A fresh RC3 snapshot extraction passed `make test smoke test-gen smoke-cli` using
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

Each run replaces `n2t-source.zip` in `BUILD_DIR` (default `build`). Check the listing under `n2t-source/` for sources, tests, build files, protocol bindings, vendored headers and notices, license and contributor docs. Exclude local state, Git history, binaries, the paper, PDFs, local reports and the Ghostty checkout. Keep the exact ZIP and digest together for [patch review and pinned Ghostty setup](../COLLABORATORS.md).

## Release recovery and cleanup

On 16 December 2026, `build/dist` was missing after earlier successful checksum checks. The recorded sizes were 41,212,220 bytes for v0.1.0 and 41,461,862 bytes for v0.2.0. Size alone cannot authenticate a backup. Compare any recovered v0.2.0 archive with the [recorded SHA-256](../ROADMAP.md#v02-release-checklist). For v0.1.0 obtain the original checksum from a trusted independent backup. No digest for that version was recovered here.

The old `make clean` removed the entire default build and test directories even with private overrides. What removed the archives remains unknown. The revised target lists generated outputs under `BUILD_DIR` and `TEST_DIR`, leaving `build/dist` and unrelated top-level files in place. Generated subdirectories such as `obj` are still removed recursively. Keep release backups outside the build tree. `make test-clean` substitutes `echo` for removal and checks the paths.

## Full snapshots

`make dist` writes `n2t-snapshot.tar.gz` and `n2t-snapshot.tar.gz.sha256` under `DIST_DIR` (default `build/dist`). The archive extracts into `n2t-snapshot/`. The packager refuses to replace either file. Today's native CLI and picker differ from the frozen Python and Tk sources. Never publish a snapshot as a recovered release.

Freeze edits and review `git status --short -uall` and `git ls-files -oi --exclude-standard --directory`. Review the working files selected by `inputs` in `tools/dist.sh`, including untracked matches. Update that list for new directories or file types. Keep generated protocol bindings, vendored notices, Go module files and the tracked documentation PDFs.

If Git tracks `.gitmodules` and the Ghostty gitlink, run `git submodule update --init thirdparty/ghostty`. Otherwise use the [pinned standalone checkout](../COLLABORATORS.md#build-and-test). The packager requires a clean checkout at the pinned revision and includes `.gitmodules` from the working tree.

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
