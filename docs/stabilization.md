# Linux recovery status, 21 December 2026

This status supersedes the pending work and run durations in the earlier
[recovery review](recovery-review.md), [endurance procedure](endurance.md)
and [GPU coverage report](gpu-coverage.md). Keep the feature freeze.
Limit each run to **30 minutes including recovery and cleanup**. Leave time
for teardown and record any interrupted run as incomplete.

## What passed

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

## Hardware limits

The [earlier integration](recovery-review.md#final-integration) passed
offscreen Intel and NVIDIA image repair and managed recovery checks.
The short Intel repeat on the verified source does not extend those results
to NVIDIA. Physical scanout, AMD and older drivers, real device loss or
reset, VRAM exhaustion, discrete GPU unavailability during suspend and
sustained hybrid use remain open. A stalled producer can still delay a
joining viewer indefinitely.

## Before lifting the freeze

- [ ] Repeat bounded workloads. Check strict focus, memory, descriptors,
  spectator catch-up, observer errors and clean exits. Report the duration
  covered and keep long-term stability open.
- [ ] Repeat integrated faults on NVIDIA and verify forced raster on each
  setup. Record gaps against the [hardware limits](#hardware-limits).
- [ ] Review remaining risks and leak coverage before a release candidate.
