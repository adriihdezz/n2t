# Contributing to n2t by email

Hugo maintains n2t locally; GitHub is a public mirror and pull requests are closed automatically. Send patches by email / mailing list (`git format-patch` / `git send-email`). This workflow leaves the [GPLv3 license](LICENSE) unchanged.

## Designing a change

Read the [product vision](docs/product.md) before adding a feature that crosses process boundaries. In the full tree, identify the relevant [roadmap item](ROADMAP.md). Record what runs on the destination host, what input and drawing cross the connection, and what happens to other viewers sharing the app.

For new integration points, demonstrate how a separately distributed component could use the interface. Include a local example, an SSH example and a failure case. Keep existing clients usable during migration and label proposed protocol changes separately from implemented messages. Update the affected `docs/guide.md`, `ROADMAP.md`, `docs/paper/n2t-paper.typ` and `docs/rfc/n2t-protocol.typ` alongside behavior or wire changes.

## Record the snapshot

The maintainer keeps the verified beta in `build/n2t-source.zip`. For current sources, `make package` creates or replaces `./n2t-source.zip`. Use `make package BUILD_DIR=build/candidate` to write `build/candidate/n2t-source.zip`. Keep the supplied ZIP with its SHA-256. Choose a fresh directory whose full path contains no spaces. Compare the following digest with the one in the email. Stop if they differ.

```sh
sha256sum n2t-source.zip
```

With your Git author name and email configured, record every file in the pristine extraction **before** fetching dependencies, editing or building. Use this isolated local repository only for this snapshot.

```sh
unzip n2t-source.zip
cd n2t-source
git init
printf '%s\n' /thirdparty/ghostty/ /build/ /tests/bin/ >> .git/info/exclude
git add -f .
git commit -m "Import n2t beta snapshot"
git tag beta-base
```

Use the ZIP digest to identify the base in email. Independent imports can have different commit IDs.

## Build and test

Install the [Linux prerequisites](docs/guide.md#quick-start). The ZIP includes the vendored C headers, utf8proc source, Unicode tables and notices. Download and extract the standalone libghostty-vt 1.1.0 release for the terminal build.

```sh
mkdir -p thirdparty/ghostty
curl -fL https://release.files.ghostty.org/libghostty-vt/1.1.0/libghostty-vt-1.1.0.tar.gz \
  | tar -xz --strip-components=1 -C thirdparty/ghostty
make -j4 programs
make -j4 test
```

Run the baseline tests, add a focused regression test and rerun the suites after your change. Use native C or C++ for the core, first-party plugins and benchmarks. Examples in `examples/` and optional sidecars in `contrib/` may use any language.

See [Packaging](docs/guide.md#packaging) for ZIP contents and manifest requirements. The ZIP omits the roadmap, paper, PDFs and Ghostty. Use the full tree for `make docs`, `make smoke`, `make test-bench-native`, the archived codec comparison and `make dist`.

For performance-sensitive work, run `make -j4 benchmarks` and compare the affected native workload on both versions with identical hardware, build flags and inputs. Report the command, environment, sample count and before/after numbers with units, such as median latency and peak memory. Investigate noise and fix regressions before submission.

## Send a patch

Stage only intended files by name. Never force-add Ghostty, build outputs, local settings or reports. Review `git diff --cached` and commit each logical change separately. Keep the series linear from `beta-base`. `git format-patch` skips merge commits and their conflict resolutions. Export only from a clean working tree.

```sh
changes=$(git status --porcelain) && test -z "$changes" &&
    git diff --stat beta-base..HEAD &&
    git diff --check beta-base..HEAD &&
    git format-patch --stdout beta-base..HEAD > ../n2t.patch
```

Review the patch for private data. Attach `n2t.patch` unchanged to an email to <hugo.coto@outlook.com> with a short `[PATCH] subject`. Include the ZIP SHA-256, problem, approach, test commands and results, any skipped checks and performance evidence. Reply in the same thread with a complete replacement series for revisions.

## Review and apply locally

The maintainer reviews the attachment before applying it. In a separate fresh directory, repeat the snapshot and build steps with the exact same ZIP. Save the attachment next to the ZIP. From `n2t-source/`, confirm that status is empty and HEAD is the tracked baseline.

```sh
changes=$(git status --porcelain) && test -z "$changes" &&
    base=$(git rev-parse beta-base) && head=$(git rev-parse HEAD) &&
    test "$head" = "$base" &&
    git am ../n2t.patch
```

If application fails, run `git am --abort` while the series is in progress and request a revised patch. After success, run `git diff --check beta-base..HEAD` and `make -j4 test`. Before integration, independently verify the regression tests and reproduce the reported measurements. Resolve any regressions and repeat the checks.
