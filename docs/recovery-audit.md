# Recovery audit

For current priorities and run limits, follow the [stabilization checklist](stabilization.md).

The [managed Linux desktop](guide.md#wayland-apps-and-favorites) now tries GPU delivery automatically for the standard Wayland bridge and a compatible local writer. Standalone peers still opt in. Raster remains available with `N2T_GPU_LINK=0`.

## Reproduce the integration checks

From the repository root on Linux with Ghostty built, SDL GLES, DMA-BUF and both EGL vendors available, set `GPU_LOCK` to the shared lock file used by all GPU jobs.

```bash
flock -x "$GPU_LOCK" make -j4 test benchmarks test-gen build/n2t-server build/n2t-gui build/n2t-wl build/probe-wl.so GHOSTTY="$PWD/build/ghostty-vt"
bash tools/bench/smoke-refocus.sh build 1000
mkdir -p build/asan
[ -e build/asan/ghostty-vt ] || ln -s ../ghostty-vt build/asan/ghostty-vt
ASAN_OPTIONS=detect_leaks=0:abort_on_error=1:verify_asan_link_order=0 \
  UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 \
  make -j3 asan CFLAGS=-g1 GHOSTTY="$PWD/build/ghostty-vt"
for vendor in 50_mesa 10_nvidia; do
    flock -x "$GPU_LOCK" env __EGL_VENDOR_LIBRARY_FILENAMES="/usr/share/glvnd/egl_vendor.d/$vendor.json" bash tools/bench/smoke-gpu-default.sh
    flock -x "$GPU_LOCK" env __EGL_VENDOR_LIBRARY_FILENAMES="/usr/share/glvnd/egl_vendor.d/$vendor.json" bash tools/bench/smoke-gpu.sh
done
flock -x "$GPU_LOCK" bash tools/bench/smoke-hybrid.sh
```

The integrated build passed all 29 test executables, native CLI and generator checks. Benchmarks were built only. Both offscreen smoke runs passed with four GPU activations each. The hybrid run showed raster motion after each of three injected NVIDIA-to-Mesa import failures.

The managed launch checks passed with the setting unset, explicitly disabled and the SDL software renderer selected on both vendors. The server waits 30 seconds after three consecutive links fail in under one second each. A link lasting at least one second resets that count. The pressure test exercises these transitions with simulated time. Neither vendor test establishes physical display behavior.

## First key on reconnect

The [Xvfb regression](../tools/bench/smoke-refocus.sh) reproduced immediate Return loss even with a running spectator. X11 and SDL delivered the key while the direct viewer had completed its handshake but had no root surface. The viewer now waits to show the local writable window until it has a target, enters discovery retry or reaches a one-second waiting-screen deadline. It never saves input for a future target.

Two runs of 1,000 reconnects passed with a stopped reader. Each Return modified the same unsaved Neovim buffer inside a terminal and changed the expected visible color. The spectator caught up on resume. This covers direct viewers, not a managed desktop switch. The terminal timeout dump showed `READY^C` in the interrupt test. The shell can defer its trap as it enters a blocking read. The fixture now runs shell builtins until interrupted and passed 100 consecutive terminal runs.

## Stabilization checks

- Three consecutive regular runs passed the native CLI, 29 test executables and generator checks. The native CLI and 29 executables also passed twice with AddressSanitizer and UndefinedBehaviorSanitizer. LeakSanitizer could not inspect the sandboxed command process through `/proc`, so leak checks were disabled. Capture tests preload their own shared library, which requires relaxing the ASan library order check. The CLI exit fixture uses `_exit` so disconnect cleanup cannot send SIGTERM during sanitizer teardown and turn a normal exit into a signal.
- On both Intel and NVIDIA, the bridge was stopped for one second while a spectator joined a paused application. No frame appeared during the stall. After a failed read and retry, the first marker matched the paused image. Injecting a zero texture name on the next export preserved raster motion and GPU recovery. This simulates allocation failure without filling system VRAM. A separate pressure test sets the process descriptor limit to zero, then restores it and retries the offer.
- Building with `HAVE_WL_DMABUF=` passed the GUI and Wayland tests. The managed default, disabled path and software renderer passed on both vendors. Three injected cross-device rejections preserved raster motion.
- One physical s2idle suspend and resume on the hybrid laptop incremented the kernel success counter once with zero failures. Hyprland and the running desktop and terminal processes survived. The Intel offscreen session resumed frame changes and completed the fault checks. Physical scanout, discrete-only suspend and power use remain unverified.

## Failure cases

- With one credit, send an empty commit, then a raster before the first ACK. The server used to queue GPU_LINK before the pixels. Simulating GUI rejection triggered a 1 s retry delay and a 500 ms spectator wait. The server now defers offers while delivery is dirty or replay is unfinished. The private rerun delivered raster first and offered on the second ACK with neither delay. [Pressure coverage](../tests/test_server_pressure.c) disconnects the spectator before the ACK that releases a queued repair. A continuously dirty writer may stay on raster. The server now waits for the matching GPU_RETIRED message. The pressure test advances five seconds and checks that a stale retirement cannot release a newer wait. A permanently stalled producer can delay the first frame indefinitely.
- A failed GPU copy could expose overwritten pixels or an old CPU image. A failed raster upload could display new drawing commands over old pixels. [Renderer tests](../tests/test_gui.c) use distinct colors and texture limits to check the last complete frame, partial repair and retry with newer updates staged. A driver partially writing a failed in-place CPU upload remains untested.
- A paused join could lose its only image on a transient DMA-BUF read error. The bridge keeps the backing and retries after 50 ms. A permanent failure can keep retrying and a blocked driver call has no deadline. The live test fails one read, compares the first spectator marker, checks raster motion after import and release faults, and checks a suspended callback on resume.
- [Software Wayland tests](../tests/test_wl.c) reproduced a stranded grandchild update after inherited synchronization ended and reversed frame requests under backpressure. Both passed after the fixes.

## Additional evidence from private probes

These temporary harnesses are outside the repository. The persistent terminal and initial GPU runs preceded integration.

- The server rerun passed 4,096 short-write and reconnect trials, 1,024 mixed descriptor queues and 10,000 partial/full raster commits with credit changes. These used simulated time and transport writes with real Unix descriptors.
- Matching Intel and NVIDIA offscreen sessions each survived six cycles of paused spectator join, disconnect, failed import and suppressed release. Each session delivered 37 F4 state changes. Full content reads checked two-band marker IDs and colors. This does not cover arbitrary damage, physical presentation or long-term GPU memory use.
- A persistent terminal under software Xvfb retained its PID, session and input log through 64 reconnects and 32 more during burst output. The original immediate Return timeouts at updates 3 and 10 motivated the regression above.
