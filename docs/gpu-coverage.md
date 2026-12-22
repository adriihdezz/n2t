# Hybrid GPU coverage, 21 December 2026

For current priorities and run limits, follow the [stabilization checklist](stabilization.md).

On this laptop both matching device pairs activated GPU delivery. Both
cross-device pairs rejected GPU frames and stayed responsive over raster.
All four pairs also worked with forced raster. These short offscreen checks
leave the [physical checks](#remaining-physical-checks) open.

## Test host

Arch Linux x86-64, kernel 7.3.7-arch1-1, SDL 3.4.22, surfaceless EGL and
offscreen GLES at 1920 × 1080. The bridge and viewer each selected a GLVND
vendor via `__EGL_VENDOR_LIBRARY_FILENAMES` under `/usr/share/glvnd/egl_vendor.d/`.
Open descriptors in both processes confirmed the render nodes in every run.

| Device | PCI address | Render node | Driver | EGL file |
| --- | --- | --- | --- | --- |
| Intel Alder Lake-P GT1 UHD | 00:02.0 | renderD128 | Mesa 26.3.1-3 | 50_mesa.json |
| NVIDIA GA107M GeForce RTX 2050 | 01:00.0 | renderD129 | NVIDIA 620.85.02, open kernel module | 10_nvidia.json |

## Three rounds of standalone sessions

| Wayland bridge → viewer | GPU requested (`N2T_GPU_LINK=1`) | Forced raster (`N2T_GPU_LINK=0`) |
| --- | --- | --- |
| Intel → Intel | 3/3 active | 3/3 passed |
| NVIDIA → Intel | 3/3 fell back, 9 rejections | 3/3 passed |
| NVIDIA → NVIDIA | 3/3 active | 3/3 passed |
| Intel → NVIDIA | 3/3 fell back, 9 rejections | 3/3 passed |

A private variant of [smoke-hybrid.sh](../tools/bench/smoke-hybrid.sh)
used the [marker probe](../tools/bench/native/gpu-marker.c) at revision
`77b21e4`. Each round ran the rows in order, GPU first and then raster,
with a fresh server, Unix socket, profile, bridge, marker and viewer per
session. Each session held the shared GPU lock and had an 18-second timeout.
To repeat the check, select the two vendors independently, omit the
`fail-import` trigger and send one F4 via the probe's `toggle` file after
each rejection, or three sequential F4s once frames start on the other paths.

All 24 sessions kept the marker PID alive. For each of 72 responses the
viewer reported at least three changing frames with the expected upper
marker red channel (255, 0, 255 in sequence). The probe samples two pixels
before presentation. Bridge capture counters stayed flat during GPU
responses and advanced by at least three per raster response. Forced
raster logged no GPU transfer or activation. The cross-device rejections
were genuine, with no injected failures. Each session ended after the
third response, before any longer retry interval was tested.

## Related checks

Earlier [managed launches](../tools/bench/smoke-gpu-default.sh) passed
with default delivery, forced raster and the SDL software renderer on
each vendor and on Intel with NVIDIA devices hidden. With both GPUs
hidden, default and forced raster produced changing frames. Hiding nodes
before launch covers missing access only.

The [fault smoke test](../tools/bench/smoke-gpu.sh) passed again on each
vendor with six GPU activations per run. It checked the paused join,
failed read, allocation and import failures, failed and lost releases,
raster input and recovery. The simulated context loss leaves the real
driver context usable for readback.
See the [recovery audit](recovery-audit.md) for the earlier sleep cycle.

## Remaining physical checks

Record GPU models, kernel, driver versions, render nodes and display
routing for each run. Repeat each workload with forced raster and verify
changing pixels, input and absence of GPU transfers.

- **AMD.** Run managed launch and fault recovery on an AMD GPU with
  Mesa. On a hybrid host test both cross-device directions. Record
  activation or rejection and verify raster progress after rejection.
- **Older drivers.** Repeat on older deployed Mesa and NVIDIA versions
  using the same hardware where possible. Record EGL and DMA-BUF support,
  check fallback when import is unavailable and compare the last complete
  image through expose, partial repair and retry.
- **Suspend without the discrete GPU.** On a dedicated laptop with the
  discrete GPU physically unavailable, confirm integrated rendering,
  record session and application IDs and leave unsaved input visible.
  Check the kernel sleep counters, first displayed frame, subsequent
  motion, input and preserved state after resume.
- **Sustained hybrid use.** Run at least eight active hours with a
  persistent integrated viewer, alternating integrated and discrete apps.
  Include idle periods, spectator stalls and reconnects. Track frame gaps,
  input, spectator catch-up, RSS, GPU memory, open descriptors, power draw
  and return to idle after each discrete app exits.

Physical scanout, live device removal, a real context reset and VRAM
exhaustion remain unverified.
