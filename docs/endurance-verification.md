# Endurance instrumentation and focused leak checks

The [baseline results](endurance-results.md) and [strict review](recovery-review.md)
stand. The two undated observer failures cannot be reclassified retrospectively.
No new eight-hour result is claimed. Keep the freeze.

## Cgroup evidence

The old event watch failed twice with ENODEV on seek. Separately, the periodic
sampler reported two missing cgroup paths after exit. An empty event file was
also interpreted as unfrozen. The [sampler](../tools/bench/endurance-monitor.py)
now validates both event fields and shares its seek and read logic with the
private event watch. ENODEV and ENOENT on cgroup files produce a timestamped
`cgroup_errno` record. Keep the record. Require the same invocation's successful
systemd exit and compare the record's monotonic clock to
`ExecMainExitTimestampMonotonic / 1000000`. Removal before exit or without
exit evidence remains unexplained. A missing application file, malformed event
or permission failure remains an error. Brief pauses between observations can
still escape detection.

Run `python3 tools/bench/test-endurance-monitor.py` from the repository root.
The fixtures include failed seek and read, missing files, frozen and empty
events, denied access, edits and GPU frames. The private strict checker also
rejected early observer and sampler loss, duplicate focus transitions, missing
trace evidence, failed cleanup and insufficient active time. Its short and
full synthetic successes do not count as workload runs.

## LeakSanitizer

Using Linux Bubblewrap with private PID, network, home, runtime and temporary
directories, a private procfs, no GPU devices or desktop sockets, dummy SDL
and software rendering, the first Wayland test failed its child-exit assertion.
LeakSanitizer reported 768 bytes in eight allocations from the small test
client. It left proxies alive on disconnect. The fixture now destroys its
long-lived client proxies locally, including after expected protocol errors.

On the 4552119 source with that fixture fix, all four tests below exited
zero with no sanitizer reports. They also passed on a private copy of the
combined source tree `5b2af6b141050ad6ad994f5d2cbfdf2b63363c66` with the
same cleanup including the gesture proxy. The commands below assume the
isolated environment above, Ghostty mounted at /vt and a fresh build directory.

```bash
set -eu
mkdir -p build/asan
ln -s /vt build/asan/ghostty-vt
make -j2 BUILD_DIR=build/asan TEST_DIR=build/asan GHOSTTY=/vt \
  CFLAGS="-g1 -O1 -fsanitize=address,undefined -fno-omit-frame-pointer" \
  build/asan/test_{server_pressure,gui,term,wl}
export ASAN_OPTIONS=detect_leaks=1:halt_on_error=1:verify_asan_link_order=0
export LSAN_OPTIONS=exitcode=23:log_threads=1
export UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1
build/asan/test_server_pressure
build/asan/test_gui
build/asan/test_term build/asan/n2t-term
build/asan/test_wl
```

The capture probe uses LD_PRELOAD, so ASan link order verification was disabled.
No leak suppressions were used. The runs used per-test log paths to retain
child diagnostics. They cover normal sanitizer exits in these tests only.
Signal termination and immediate exits may skip leak checks. DMA-BUF suspension
was skipped under SHM. These checks exclude the full CLI suite, physical GPU
memory and long-term growth.
