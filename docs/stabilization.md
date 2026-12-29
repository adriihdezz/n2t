# Linux recovery status, 29 December 2026

The maintainer lifted the temporary feature freeze at `46ce240`.

This status supersedes the pending work and run durations in the earlier
[recovery review](recovery-review.md), [endurance procedure](endurance.md)
and [GPU coverage report](gpu-coverage.md).
Limit each run to **30 minutes including recovery and cleanup**. Leave time
for teardown and record any interrupted run as incomplete.

## Later validation

The [roadmap](../ROADMAP.md#completed-validation) at `d64c71c` records these results.

- Managed sessions used DMA-BUF by default from the Wayland bridge to the
  local writer on Intel UHD and NVIDIA RTX 2050. After an injected release
  failure, motion continued in raster fallback. GPU delivery resumed in
  1.146 s on Intel and 1.141 s on NVIDIA.
- The full headless and native CLI suites passed on unrestricted `debian`.
- Live GTK 4 X11 tests of multi-character UTF-8 commits and AltGr symbols
  matched exactly in 48/48 comparisons across Arch and Debian. On `debian`
  under Xvfb, exhausting all 19 spare X11 keycodes logged a warning and
  dropped two characters. Spare reuse and mapped input still worked.
- Both viewers [reconnected over SSH](../ROADMAP.md#m71-physical-and-network-checks)
  from Arch to Debian on a two-host LAN. With the fix in `37453e5`, the
  writer recovered both tabs and the active selection in all three retests.

[CI passed at `46ce240`](https://github.com/hugoocoto/n2t/actions/runs/52564403606)
on Linux x86_64 and arm64, Linux software video from the source ZIP,
Termux, FreeBSD 15.1 and macOS (portable, terminal, GUI and picker tests).

## What passed on 21 December

The verified source was `bd12b7e1913d2421889bfc7d847253831e383760`.
It combines the recovery work with the desktop gestures and renderer changes
that were separate during the earlier review. The native CLI, 29 test
executables, generators and protocol integration passed. The SSH CLI passed
11/11 after the fixture fix. All 32 direct reconnects passed the
[immediate Return check](../tools/bench/smoke-refocus.sh). Four focused
ASan, LSan and UBSan tests passed. Full-suite leak coverage remains open.

The first short preflight failed. After runner fixes, the preflight passed
and a separate repeat with matching binaries and 180-second service limits
also passed. In the repeat, the terminal completed three reconnects in
15.474 seconds and the offscreen Intel workload completed two holds and
recovery in 17.152 seconds. Both checkers and the observer exit check passed.
All four services stopped cleanly. Two samples per workload cannot establish
long-term memory or descriptor stability.

## Earlier workloads and cancellation

- **Completed workloads, failed verification.** On `169ffcb`, the
  [baseline](endurance.md#baseline-results) completed 1,000 reconnects and 96 Intel
  rounds. Strict focus checks failed, terminal cleanup failed and observer
  errors remained unresolved. The [instrumentation fixes](endurance.md#instrumentation-and-leak-checks)
  cannot fill those gaps retrospectively.
- **Cancelled.** The eight-hour attempt on `bd12b7e` started at 21:43 CET
  and was stopped at 21:47 CET. The terminal retained exit status 130.
  Cleanup was confirmed. The short repeat above was a separate run.

The private evidence archive `n2t-stable.w6VP9x` retains `verified-sha`,
`integrate.plan`, `endurance.plan`, `shortonly.plan` and the repeat logs in
`bs4-scratch/preflight-1797886124`.

## Earlier offscreen integration

The [earlier integration](recovery-review.md#final-integration) passed
offscreen Intel and NVIDIA image repair and managed recovery checks.
The short Intel repeat on the verified source does not extend those results
to NVIDIA.

## Remaining open limitations

- Long-term memory and file descriptor stability remain unverified. The
  later checks do not resolve the failed endurance checks on `169ffcb`.
- Hardware gaps include physical scanout, physical GPU reset or device loss,
  AMD and older drivers, VRAM exhaustion, suspend with the discrete GPU
  unavailable and sustained hybrid use.
- A stalled producer can still delay a joining viewer indefinitely.
- Full-suite LSan coverage remains open. [Leak checks](endurance.md#instrumentation-and-leak-checks)
  covered only `test_server_pressure`, `test_gui`, `test_term` and `test_wl`.
