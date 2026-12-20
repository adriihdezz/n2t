# Contributing to n2t by email

Hugo maintains n2t locally; GitHub is a public mirror and contributor pull requests are closed automatically. Release Please opens the version PRs. Send patches by email / mailing list (`git format-patch` / `git send-email`). This workflow leaves the [GPLv3 license](LICENSE) unchanged.

## Designing a change

Read the [product vision](docs/product.md) before adding a feature that crosses process boundaries. In the full tree, identify the relevant [roadmap item](ROADMAP.md). Record what runs on the destination host, what input and drawing cross the connection, and what happens to other viewers sharing the app.

For new integration points, demonstrate how a separately distributed component could use the interface. Include a local example, an SSH example and a failure case. Keep existing clients usable during migration and label proposed protocol changes separately from implemented messages. Update the affected `docs/guide.md`, `ROADMAP.md`, `docs/paper/n2t-paper.typ` and `docs/rfc/n2t-protocol.typ` alongside behavior or wire changes.

## Clone and build

Clone the public repository with submodules (in a path without spaces) and install the [build prerequisites](docs/guide.md#quick-start):

```sh
git clone --recursive https://github.com/hugoocoto/n2t
cd n2t
make -j4 programs
make -j4 test
```

If you start from `n2t-source.zip` (which omits Ghostty, the roadmap, paper and PDFs), extract it and fetch `libghostty-vt` into `thirdparty/ghostty`:

```sh
unzip n2t-source.zip && cd n2t-source
git init -q thirdparty/ghostty
git -C thirdparty/ghostty fetch --depth 1 https://github.com/ghostty-org/ghostty.git ebb232093749521599599e4f9455b6cad84d7ac8
git -C thirdparty/ghostty checkout -q FETCH_HEAD
make -j4 programs
make -j4 test
```

Run the baseline tests, add a focused regression test and rerun the suites after your change. Use native C or C++ for the core, first-party plugins and benchmarks. Examples in `examples/` and optional sidecars in `contrib/` may use any language.

Linux CI builds the core, runs the headless tests and checks the executable ZIP. macOS CI builds the core and runs the portable tests. The Termux job compiles the headless apps and portable tests in an x86_64 container without running them. Run `make test` locally for desktop coverage and `make smoke-picker smoke-ssh-cli` for local and SSH folder launches.

See [Packaging](docs/guide.md#packaging) for release archive contents and manifest requirements. Use the full Git tree for `make docs`, `make smoke`, `make test-bench-native`, the archived codec comparison and `make dist`.

For performance-sensitive work, run `make -j4 benchmarks` and compare the affected native workload on both versions with identical hardware, build flags and inputs. Report the command, environment, sample count and before/after numbers with units, such as median latency and peak memory. Investigate noise and fix regressions before submission.

## Send a patch

Use [Conventional Commits](https://www.conventionalcommits.org/) for every commit, for example `fix(term): restore the cursor after reconnect`. CI checks all commits in each push and pull request with commitlint’s conventional preset, including merge commits.

Stage only intended files by name. Never force-add build outputs, local settings or reports. Review `git diff --cached` and commit each logical change separately on a linear branch off `main`. `git format-patch` skips merge commits and their conflict resolutions. Export only from a clean working tree:

```sh
changes=$(git status --porcelain) && test -z "$changes" &&
    git diff --stat origin/main..HEAD &&
    git diff --check origin/main..HEAD &&
    git format-patch --stdout origin/main..HEAD > ../n2t.patch
```

Review the patch for private data. Attach `n2t.patch` unchanged to an email to <hugo.coto@outlook.com> with a short `[PATCH] subject`. Include the base commit, problem, approach, test commands and results, any skipped checks and performance evidence. Reply in the same thread with a complete replacement series for revisions.

## Review and apply locally

The maintainer reviews the attachment before applying it with `git am`, checks `git diff --check`, and runs `make -j4 test` alongside any affected regression tests and benchmarks before merging.
