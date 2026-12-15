# Reproducible source capture

## Private beta ZIP

Stop edits and generators before capture. Review the shared `inputs` list in `tools/dist.sh` against the working tree. Its globs include untracked and ignored matches, so check for private files and add any missing source paths. Use a trusted local tree and build directory.

With Info-ZIP installed, run from the project root.

```sh
make package &&
  unzip -tq build/n2t-source.zip &&
  unzip -Z1 build/n2t-source.zip &&
  sha256sum build/n2t-source.zip
```

Each run replaces `n2t-source.zip` in `BUILD_DIR` (default `build`). Check the listing under `n2t-source/` for sources, tests, build files, protocol bindings, vendored headers and notices, license and contributor docs. Exclude local state, Git history, binaries, papers, PDFs, reports and the Ghostty checkout. Keep the exact ZIP and digest together for [patch review and pinned Ghostty setup](../COLLABORATORS.md).

## Release recovery and cleanup

On 16 December 2026, `build/dist` was missing after earlier successful checksum checks. The recorded sizes were 41,212,220 bytes for v0.1.0 and 41,461,862 bytes for v0.2.0. Size alone cannot authenticate a backup. Compare any recovered v0.2.0 archive with the [recorded SHA-256](../ROADMAP.md#v02-release-checklist). For v0.1.0 obtain the original checksum from a trusted independent backup. No digest for that version was recovered here.

The old `make clean` removed the entire default build and test directories even with private overrides. What removed the archives remains unknown. The revised target lists generated outputs under `BUILD_DIR` and `TEST_DIR`, leaving `build/dist` and unrelated top-level files in place. Generated subdirectories such as `obj` are still removed recursively. Keep release backups outside the build tree. `make test-clean` substitutes `echo` for removal and checks the paths.

## Full snapshots

`make dist` writes `n2t-snapshot.tar.gz` and `n2t-snapshot.tar.gz.sha256` under `DIST_DIR` (default `build/dist`). The archive extracts into `n2t-snapshot/`. The packager refuses to replace either file. Today's native CLI and picker differ from the frozen Python and Tk sources. Never publish a snapshot as a recovered release.

Freeze edits and review `git status --short -uall` and `git ls-files -oi --exclude-standard --directory`. Git currently omits most sources. Review the working files selected by `inputs` in `tools/dist.sh`, including untracked matches. Update that list for new directories or file types. Keep generated protocol bindings, vendored notices, Go module files and the tracked documentation PDFs. Use a clean checkout of Ghostty at the script's exact revision in `thirdparty/ghostty`. Only its Git archive is included.

From the project root, use Bash, GNU Make, Git, GNU tar, coreutils and gzip. Compare two captures in fresh directories.

```bash
export LC_ALL=C
out=$(mktemp -d)
make dist DIST_DIR="$out/a" && make dist DIST_DIR="$out/b" &&
  (cd "$out/a" && sha256sum -c *.sha256) &&
  cmp "$out"/{a,b}/n2t-snapshot.tar.gz
git ls-files -co --exclude-standard | grep -vE '(/\.gitkeep|ghostty/)$' | sort -u > "$out/expected"
tar -tzf "$out/a/n2t-snapshot.tar.gz" | grep -v '/$' | cut -d/ -f2- |
  grep -v '^thirdparty/ghostty/' | sort | diff -u "$out/expected" -
```

Resolve any project file differences before retaining the archive and checksum together. Record tool versions and preserve executable bits. This checks source archive bytes only. Building still needs the [development dependencies](guide.md#quick-start) and may fetch Zig or optional Go dependencies.
