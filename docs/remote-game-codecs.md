# H.264 feasibility for a remote n2t writer

21 December 2026 · baseline `bd12b7e` · offscreen Linux research only

**Try NVENC with a one-frame buffer and VA-API decode first on this pair of GPUs.** It kept the synthetic stream close to 25 kB per frame and scored well against the source. Keep Intel encoding in the comparison, especially when the producer already runs on Intel. The cost of moving pixels to another GPU could reverse the choice. Neither path has passed a remote gameplay test.

## What worked here

FFmpeg n9.1 on one hybrid laptop. The Intel PCI device at 00:02.0 was reported as Alder Lake-P GT1 by lspci and ADL GT2 by Mesa. On its renderD128 node, Intel iHD 26.3.5 advertised H.264 High, Main and Constrained Baseline with VLD, EncSlice and EncSliceLP. The other GPU was a GeForce RTX 2050, driver 620.85.02, CUDA device 0. Check the actual render node on each host. The [Intel driver notes](https://github.com/intel/media-driver#known-issues-and-limitations) describe extra firmware requirements for low-power rate control. We left low-power mode off.

Each trial below is a fresh encode of 120 synthetic frames followed by a separate hardware decode to CPU NV12. Both same-device and cross-vendor streams worked. Only compressed bytes crossed between the stages. FFprobe separately decoded the elementary stream to check dimensions and picture types. All pictures were 1920 × 1080 I or P, with key flags at indices 0 and 60. The hardware decoder had to supply VA-API or CUDA surfaces to [FFmpeg hwdownload](https://ffmpeg.org/ffmpeg-filters.html#hwdownload). A further hardware decode compared all 120 downloaded images with the original by frame index using [SSIM](https://ffmpeg.org/ffmpeg-filters.html#ssim).

| Encoder | Decoder | Encode wall s | Decode + download wall s | Stream bytes | Mean / worst SSIM All |
|---|---|---:|---:|---:|---:|
| VA-API | VA-API | 1.154 / 1.254 | 0.625 / 0.925 | 3,000,256 | .9482 / .9371 |
| VA-API | NVDEC via CUDA | 1.136 / 1.356 | 0.781 / 1.023 | 3,000,256 | .9482 / .9371 |
| NVENC | VA-API | 1.208 / 1.668 | 0.679 / 0.813 | 3,000,005 | .9913 / .9843 |
| NVENC | NVDEC via CUDA | 1.189 / 1.437 | 0.933 / 1.089 | 3,000,005 | .9913 / .9843 |

Times show first / repeat unpaced runs on a shared host. Sizes and scores repeated exactly. Each process finished within the two seconds of source time. Wall times include process and device startup, file I/O and drain. Encode also includes test pattern generation, NV12 packing and upload. Probe and quality passes are excluded. This checks batch throughput only. It cannot resolve submission delay, internal lookahead, concurrent performance or p99 latency. The source starts in 4:2:0, bypassing RGB conversion and much of the risk to colored text. The 0.90 per-frame check in the script catches gross mismatches on this pattern. It is no acceptance threshold for games.

### Buffer sensitivity

Requested High profile, IP only, GOP 60, 12 Mbit/s CBR. At 60 Hz one average frame is 200,000 bits. [NVIDIA's low-latency guidance](https://docs.nvidia.com/video-technologies/video-codec-sdk/13.1/nvenc-video-encoder-api-prog-guide/index.html#recommended-nvenc-settings-for-various-use-cases) motivates testing this VBV size. NVENC used P4, ultra-low-latency tuning, zero lookahead and output delay settings. VA-API used [async depth](https://ffmpeg.org/ffmpeg-codecs.html#VAAPI-encoders) one. These controls do not establish equal internal buffering.

| Encoder | Requested VBV bits | p95 / max picture bytes | Mean / worst SSIM All | Ideal max serialization at 20 Mbit/s |
|---|---:|---:|---:|---:|
| VA-API | 200,000 | 25,000 / 25,256 | .9482 / .9371 | 10.10 ms |
| VA-API | 400,000 | 25,000 / 45,642 | .9725 / .9656 | 18.26 ms |
| NVENC | 200,000 | 25,000 / 25,005 | .9913 / .9843 | 10.00 ms |
| NVENC | 400,000 | 25,976 / 34,264 | .9955 / .9925 | 13.71 ms |

VA-API decode throughout this sweep. Each maximum was the first picture. Serialization is an estimate from bytes divided by 2,500 bytes/ms, before SSH overhead and queuing. The larger Intel buffer improved similarity but the largest picture alone exceeded 16.67 ms on that model link. A VBV setting does not cap packet bytes. Test scene cuts and forced refresh separately.

### Copy control

I reran the [existing transfer probe](../tools/bench/README.md#gpu-transfer-experiment) on the same laptop. Both renderers passed the corner and slot checks. Mesa logged failed screen probes for the NVIDIA PCI ID before completing on Intel. After eight warmups the probe retained 64 samples per path in ABBA order. All percentiles here use nearest rank.

| Renderer | CPU readback + upload p50 / p95 ms | GPU copy + reused import p50 / p95 ms |
|---|---:|---:|
| Mesa Intel ADL GT2 | 11.797 / 16.435 | 2.922 / 3.347 |
| RTX 2050 | 4.833 / 8.571 | 0.372 / 0.507 |

These intervals include the ready message and offscreen SDL draw through GPU completion. They exclude the release, game rendering and scanout. The test reuses an imported image with rebinding. The [live local path](research.md#live-gpu-delivery) imports afresh. Neither measures DMA-BUF to encoder interop. Do not add these times to the codec table.

## Reproduce

Use a private working directory and a shared lock on a hybrid host. From the repository root, set `D` to the private coordination directory. The [probe](../tools/bench/game-codecs.py) needs Python 3, ffmpeg and ffprobe with the selected backends. Each FFmpeg process has a 30 s timeout. JSON includes frame sizes, key indices, SSIM samples and monotonic wall durations. A device or validation failure exits nonzero.

```sh
set -eu
work=$(mktemp -d "$D/codecs.XXXXXXXX")
export HOME="$work" XDG_RUNTIME_DIR="$work" XDG_CACHE_HOME="$work" TMPDIR="$work"
unset DISPLAY WAYLAND_DISPLAY DBUS_SESSION_BUS_ADDRESS
ls -l /dev/dri/by-path
vainfo --display drm --device /dev/dri/renderD128
nvidia-smi --query-gpu=name,driver_version --format=csv
for enc in vaapi nvenc; do
    for dec in vaapi cuda; do
        flock "$D/gpu.lock" timeout 100 python3 tools/bench/game-codecs.py "$enc" "$dec" \
            > "$work/$enc-$dec.json"
    done
    flock "$D/gpu.lock" timeout 100 python3 tools/bench/game-codecs.py "$enc" vaapi \
        --vbv 400k > "$work/$enc-400.json"
done
make -j2 BUILD_DIR="$work/build" bench-gpu
for vendor in 50_mesa 10_nvidia; do
    EGL_PLATFORM=surfaceless SDL_VIDEODRIVER=offscreen \
    __EGL_VENDOR_LIBRARY_FILENAMES="/usr/share/glvnd/egl_vendor.d/$vendor.json" \
        flock "$D/gpu.lock" timeout 45 "$work/build/bench/gpu" > "$work/$vendor.json"
done
```

For transport replay I also generated a separate three-second Annex B stream. Its nominal schedule is frame index × 1/60 s. Sizes are measured, timestamps are synthetic. Run in the same shell.

```sh
cd "$work"
flock "$D/gpu.lock" timeout 30 ffmpeg -nostdin -v warning -xerror -cpucount 2 \
    -threads 2 -chroma_sample_location left -f lavfi -i testsrc2=size=1920x1080:rate=60:duration=3 \
    -vf format=nv12 -c:v h264_nvenc -gpu 0 -preset p4 -tune ull -rc cbr -rc-lookahead 0 \
    -zerolatency 1 -delay 0 -profile:v high -g 60 -bf 0 -b:v 12M -maxrate 12M \
    -bufsize 400k -f h264 frames180.h264
ffprobe -v error -show_entries packet=size -of csv=p=0 frames180.h264
```

## Smallest next experiment

Follow the [remote streaming design](remote-game-streaming.md) and the [roadmap](../ROADMAP.md#next-graphics-experiments-in-priority-order). First record a two-host active writer trace with the same deterministic pan and input marker for each arm. The [server](../server/n2t_server.c) currently sends remote replay tiles with optional Zstd in `send_replay_tile`. Keep that control and its credit settings. Log time waiting for credit separately. Two outstanding frames with a 50 ms credit cycle can sustain at most 40 fps regardless of codec.

1. In a research build, negotiate one opaque, fully authorized moving rectangle on the existing SSH connection. Feed a bounded worker from the complete committed raster. Keep the server headless and codec-optional. Send one length-bounded access unit with surface, geometry generation and sequence per admitted picture. Start with SPS/PPS and IDR. Decode to a texture in the ordinary viewer. Keep input, chrome, cursor and commands on existing paths. Use explicit SDR BT.709 matrix, transfer and primaries with limited-range NV12, validating RGB conversion and reconstruction on color patches and fine HUD text.
2. Keep at most one replaceable waiting source. Finish started messages and preserve reference chains. On decoder failure or resize discard stale generations and require a fresh authorized base. On revoke stop display immediately. Restore complete lossless pixels on pause, missing capability or failure before any lossless delta. Check reconnect while paused and a stuck spectator with independent credit.
3. Only if staging dominates, compare a same-device branch at the [Wayland bridge](../plugins/wl/wl_dmabuf.c) before `glReadPixels`. Copy only authorized pixels to a dedicated slot, convert on GPU and release after the last encoder read. Verify modifier, stride, orientation, synchronization and slot generation. Keep descriptors local and retain raster fallback. One full RGBA pass at this rate is 498 MB/s of payload, NV12 about 187 MB/s. Actual memory traffic and hidden copies need measurement.

**Proposed gates before promotion.** Reject any private pixel, stale generation, lost input, broken fallback or writer blocked by a spectator. Require correct marker IDs and readable HUD edges at the agreed quality. For settled 60 Hz motion on clean LAN target at least 57 distinct frames/s within one refresh of their scheduled playout, no growing backlog and no worse p95 or p99 matched input response than tiles. Fix playout offset before trials and count freezes and late frames. Repeat at 40 ms RTT and 20 Mbit/s, accounting for all wire bytes. Require a reproducible gain in on-time cadence or matched latency at comparable quality. Keep tiles when uncertain.

Use [30 alternating pairs](research.md#research-proposals-for-n2t-after-m7) per finalist and profile, resampling by run. Trace source commit, conversion, upload, submission to packet, credit, receive, decode to ready texture and presentation separately. Use the viewer clock for input to matched response, then verify optically. This host-only probe measured none of those end-to-end outcomes, simultaneous game load, power or the Debian endpoint.
