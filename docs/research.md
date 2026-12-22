# Research proposals for n2t after M7

For a game and server on one machine with the player on another, see [Remote game streaming over SSH](remote-game-streaming.md). It compares surface encoding, transport, frame credit and physical response measurements.

**For local games and video**, start with the [input latency findings](#input-latency-findings-and-next-experiment). For remote startup, trace the delayed picker. In the [post-review retest](product.md#responsiveness-and-failures), delayed SSH took **794.58 ms** to reach selection in Running and **1,704.73 ms** to show the first Overview preview. Both improved on [initial M7](https://github.com/hugoocoto/n2t/blob/main/docs/paper/n2t-paper.typ), but each retest measured only one launch. Trace each step and repeat the comparison.

The numbered sections collect [ROADMAP](https://github.com/hugoocoto/n2t/blob/main/ROADMAP.md) checks. Start with 1 and use its results to decide 2. Run 3 and 4 independently on replayable workloads. Require 5 before extending desktop authority, and 6 before exposing local clipboard data. Keep 7 offline.

**Comparison protocol.** Reproduce the M7 measurements with the [benchmark drivers](../tools/bench/README.md) first, then alternate baseline and prototype on the same host for 30 paired launches per profile. Publish raw samples, median, p95 and failures. Separate fresh SSH from a warm control connection. Keep Unix and unshaped pipe SSH as controls. Report bytes in each direction per action and CPU per viewer. Confirm promising results on a real WAN and physical display. Xvfb readback, decoded commit and physical presentation are different endpoints.

## Input latency findings and next experiment

The [paper](https://github.com/hugoocoto/n2t/blob/main/docs/paper/n2t-paper.pdf) and [raw timings](https://github.com/hugoocoto/n2t/blob/main/docs/paper/bench-results/visible-fills.json) cover two rounds of key-to-pixel trials. Skipping standard blending for opaque SDL software fills improved median and p95 in every pair. The viewer keeps the original path on other renderers. A separate 10 ms socket-wait window regressed p95 in half the pairs. Keep the existing scheduler.

[NVIDIA GeForce NOW](https://investor.nvidia.com/news/press-release-details/2025/NVIDIA-Blackwell-Architecture-Comes-to-GeForce-NOW/default.aspx) reports network latency and click-to-pixel separately. [LoopTailor](https://www.usenix.org/conference/nsdi25/presentation/li-yang) traced multiple synchronization waits in Android cloud gaming. Apply that distinction here. Ping measures server RTT, [Input](guide.md) estimates event to next SDL presentation, and [visible](../tools/bench/README.md#terminal-key-to-visible-pixel) verifies the expected pixel. An unrelated redraw can satisfy Input.

**Local motion.** The [paired trials](https://github.com/hugoocoto/n2t/blob/main/docs/paper/bench-results/browser-motion.json) exposed redundant clearing and blending in the Wayland bridge. A title bar outside the damage can be ignored. An overlapping child still requires composition. With the new copy path and pacing, 1080p median key-to-marker fell from 136 to 123 ms in Balatro and 175 to 121 ms in Helium. Earlier frame callbacks slowed Balatro. Keep callback timing unchanged. The separate [CEF results](https://github.com/hugoocoto/n2t/blob/main/docs/paper/bench-results/web-pacing.json) show smoother frame delivery at a small CPU cost.

- [ ] Repeat the [local playback test](../tools/bench/README.md#local-browser-animation-and-video) on a hardware-rendered viewer. Compare the same codec, viewport and frame rate on YouTube, recording dropped frames and buffer health. Separate page updates from decoding stalls. Profile readback, shared memory copies and presentation before changing buffer ownership. Preserve the software path and full resolution by default.
- [ ] Repeat with isolated single-character insertion and deletion on populated terminals, with overlay off, over Unix, local SSH and delayed SSH. Check glyphs and cursor position, then compare p95 and CPU on software and accelerated renderers separately.
- [ ] Correlate event, commit and presentation with an opaque trial ID. Follow up with [USB input and optical feedback](https://justus.berlin/wp-content/uploads/2015/05/qomex2015_latency_measurement_release.pdf) on physical displays at multiple refresh rates. Keep the portable SDL estimate when compositor feedback or sensors are unavailable.

## Local games and mixed viewers

**One session, several viewers.** One running app has one authoritative canvas. Its active writer normally controls size. A second GUI can [attach read-only](guide.md) and scale the result independently. A remote spectator does not need a second game process. Today [the server](../server/n2t_server.c) retains committed pixels, publishes immutable snapshots locally and compresses tiles for remote replay. Per-viewer credit limits backlog. Encoding on the shared server thread can still delay everyone. In [paired measurements](https://github.com/hugoocoto/n2t/blob/main/docs/paper/bench-results/mixed-viewers.json), adding a second private SDL desktop over loopback SSH raised local Helium median from 119.7 to 150.4 ms. This includes contention from the extra GUI, SSH and Xvfb.

**Kept in the server.** Reduce the replay budget from 1 MiB to 256 KiB for spectator connections negotiating both REMOTE_REPLAY and ZSTD. Local key-to-marker median fell from 160.6 to 132.1 ms and p95 from 193.5 to 151.7 ms in four new pairs. The spectator continued to receive frames. Its rate varied across studies, so do not assume faster remote playback. Two separate suspend and resume checks left local input responsive and verified that the remote counter subsequently advanced. The [adaptive frame rate study](https://www.usenix.org/conference/nsdi23/presentation/meng) suggests measuring decoder backlog alongside network pressure before adding pacing. The current policy uses neither signal.

**Rejected.** Using a private copy-on-write mapping of the sealed snapshot as GUI staging increased local median from 119.4 to 125.4 ms across four pairs. It also retained memory after release. Earlier Wayland frame callbacks and changing the transport for all surfaces have no demonstrated benefit here.

**What the papers change.** [LoopTailor](https://www.usenix.org/conference/nsdi25/presentation/li-yang) motivates tracing waits across stages. An ACK returns credit before SDL presentation. Measure the age of a matching response at the viewer as well as frame rate. [IO-Lite](https://www.usenix.org/conference/osdi-99/io-lite-unified-io-buffering-and-caching-system) motivates sharing a single immutable image. [Salsify](https://www.usenix.org/conference/nsdi18/presentation/fouladi) motivates controlling work before enqueue. Replace only complete, unstarted, independent images. A partially sent message, dependent video frame or damage delta needs ordered delivery or an explicit recovery frame.

**Transfer experiment.** At 1080p60 a single RGBA pass moves 498 MB/s of payload. A local DMA-BUF arrives in [the Wayland bridge](../plugins/wl/wl_dmabuf.c) and normally ends at synchronous readback. The [GPU experiment](../tools/bench/README.md#gpu-transfer-experiment) copies into a dedicated GPU texture and imports it in a separate viewer process via [EGL DMA-BUF modifiers](https://registry.khronos.org/EGL/extensions/EXT/EGL_EXT_image_dma_buf_import_modifiers.txt) and [SDL texture wrapping](https://wiki.libsdl.org/SDL3/SDL_CreateTextureWithProperties). A private Unix socketpair transfers one descriptor before the timing loop. GL completion and a per-frame release keep the two processes from touching the slot simultaneously. A cached binding produced stale pixels on Mesa. Rebinding after each write passed asymmetric color checks on both devices.

| Same-device transfer at 1080p | Readback and upload median / p95 | GPU copy and import reuse median / p95 |
|---|---:|---:|
| Intel ADL GT2 | 12.42 / 17.26 ms | 3.04 / 3.70 ms |
| NVIDIA RTX 2050 | 7.56 / 8.58 ms | 0.71 / 0.90 ms |

Each row compares paths on one device. The [probe](../tools/bench/native/gpu.cpp) uses synthetic frames, two trusted processes and synchronous completion. Timing ends at offscreen drawing. Do not subtract these times from Xvfb game latency.
### Live GPU delivery

Managed Linux desktops automatically try GPU delivery for the standard Wayland bridge and a compatible local writer. Set `N2T_GPU_LINK=0` to force raster. Standalone peers opt in with `N2T_GPU_LINK=1`.

The [local GPU path](guide.md#wayland-apps-and-favorites) bypasses full-frame CPU readback and replay while one trusted writer is visible. The server still handles input, leases and scene state. Each GPU frame carries a descriptor for the same dedicated slot. The GUI imports it afresh, copies the covered rectangle to its retained SDL texture and releases the slot after GPU completion. Reusing an import is a separate experiment given the earlier stale binding.

[Four paired runs](https://github.com/hugoocoto/n2t/blob/main/docs/paper/bench-results/live-gpu.json) on Intel with an offscreen GLES viewer improved median input-to-matched-pixel time in every pair. The SDL marker went from 96.9 to 41.0 ms and Helium local 1080p60 VP9 playback from 97.7 to 56.5 ms. Helium p95 input fell from 158.3 to 89.1 ms, yet its p95 gap between observed marker changes rose from 38.3 to 47.2 ms. Keep a raster override. Isolated Balatro and Helium runs confirmed delivery, including a game layer below the title bar. The GPU tests establish neither a Balatro input time nor a physical scanout time.

**Pacing follow-up.** Long video gaps coincided with color changes. Restarting a full 16 ms interval after an early input redraw can delay the next video callback. The bridge now keeps the scheduled tick if that GPU redraw finished before it. [Four more pairs](https://github.com/hugoocoto/n2t/blob/main/docs/paper/bench-results/gpu-pacing.json) with GPU delivery enabled on both sides reduced median / p95 input from 55.2 / 87.4 to 33.4 / 65.8 ms. The p95 marker gap improved from 47.1 to 42.1 ms while mean gaps stayed near 23 ms.

**Response-dependent comparison.** [Four fresh Helium pairs](https://github.com/hugoocoto/n2t/blob/main/docs/paper/bench-results/gpu-final.json) compared the combined path directly to raster. Median / p95 response dropped from 104.9 / 148.0 to 32.4 / 65.0 ms. Observed marker changes fell from 45.7 to 44.4 Hz and p95 gaps grew from 37.8 to 43.2 ms. These trials alone did not establish a smoothness benefit.

**Why change the workload?** In [the original probe](https://github.com/hugoocoto/n2t/blob/main/docs/paper/bench-results/gpu-final.json), each response started a 50 ms cooldown before the next eligible video frame. Faster rendering therefore increased input frequency. The same 64 retained keys covered 482 gaps in 10.55 s on raster and 288 gaps in 6.49 s on GPU. The two-second idle windows even favored GPU at p95 (39.1 → 34.1 ms). [Schroeder, Wierman and Harchol-Balter](https://www.usenix.org/legacy/event/nsdi06/tech/full_papers/schroeder/schroeder_html/) explain how response-driven and independent arrivals can produce different conclusions. The [revised probe](../tools/bench/README.md#local-gpu-link-and-key-response) uses absolute deadlines. A missed response fails the run so alternating colors cannot mask a lost key.

**Fixed-rate results.** [Thirty alternating pairs](https://github.com/hugoocoto/n2t/blob/main/docs/paper/bench-results/gpu-fixed.json) completed without missed responses. Each GPU launch reported one activation. On Intel with Mesa at 1080p60, median and p95 response improved in every pair. The pooled measurements cover 480 retained keys per arm. Injection lateness p95 was below 0.18 ms on both paths. We froze the single-viewer build before the spectator repair and receiver validation edits. Other development work ran on the host during part of the trial.

| Offscreen endpoint (ms) | Raster | GPU |
| --- | ---: | ---: |
| Key response median | 109.1 | 31.8 |
| Key response p95 | 159.7 | 65.8 |
| Key response p99 | 183.5 | 69.8 |
| Marker gap with input p95 | 38.0 | 34.7 |
| Idle marker gap p95 | 37.7 | 34.5 |
| Idle marker gap p99 | 71.3 | 83.8 |

The input-period p95 gap improved in 24 pairs. The earlier regression did not reproduce at four keys per second. The idle tail still warrants investigation. All 29 GPU idle gaps of at least 65 ms began within 1.0–1.75 s of the first marker. The two workloads differ in rate and duration, so the change in results cannot isolate the cause.

**Startup without input.** In [three more Intel trials](https://github.com/hugoocoto/n2t/blob/main/docs/paper/bench-results/gpu-startup.json) with [fresh Helium profiles](../tools/bench/README.md#helium-startup-without-input), the longest viewer gaps in the first four seconds began 0.92–1.26 s after the first marker. They lasted 138, 90 and 100 ms. In seconds 8–12 the maxima were 54, 35 and 48 ms. P95 stayed near 34 ms in both windows. Helium reported 12–13 dropped frames early and 5–6 later.

The two marker IDs bracketing each early maximum had video callbacks only 33, 20 and 32 ms apart respectively, with no increase in the drop counter between them. The viewer and browser use separate time origins. These counters cannot identify decoder stalls. Caches may have been warm, and console logging and readback may affect timing. The windows exclude process launch and physical scanout.

**Tracing the startup gaps.** In [three separate traced runs](https://github.com/hugoocoto/n2t/blob/main/docs/paper/bench-results/gpu-startup-trace.json), each longest gap (104, 101 and 92 ms) included one SDL presentation with the same marker value. After the bridge received the release for that frame, 74, 83 and 72 ms elapsed before the commit timestamp of the next buffer copied to the viewer. From that commit to the changed pixel took only 4.0–4.9 ms. The longest interval preceded the copy in all three cases.

A private probe matched consecutive GPU sequences and bracketed pixel timestamps on the monotonic clock. Browser callbacks could only be matched by marker ID. A repeated marker cannot establish that the video frame repeated. The trace omits commits for buffers skipped before copying. The server build differed from the first study, and tracing itself may affect timing. Record browser submissions, Wayland dispatch and every bridge commit on an aligned timeline to distinguish browser pacing from dispatch delays or buffer selection.

**Where time went.** A separate [trace on the updated build](https://github.com/hugoocoto/n2t/blob/main/docs/paper/bench-results/gpu-trace.json) matched 547 GPU frames, including 22 early redraws. The bridge retained a buffer during commit a median 13.77 ms before beginning the copy. Median / p95 blocking inside `glFinish` was 1.42 / 2.17 ms for the bridge and 1.27 / 1.95 ms for the viewer. Copy start through release receipt took 3.87 / 5.54 ms. Only the first frame exceeded 16 ms over that interval. The median from retention to SDL return was 19.25 ms including probe readback. One diagnostic run cannot show how often a slot blocks a deadline on other devices.

**Immediate copy experiment.** In [30 alternating Intel pairs](https://github.com/hugoocoto/n2t/blob/main/docs/paper/bench-results/gpu-immediate.json), we tested [copying foreground damage immediately](../tools/bench/immediate-gpu.patch) while keeping callbacks on a clock. This also changes how callbacks interact with a busy slot and early redraws. Both arms used GPU delivery. Four pilot pairs were included in the 30. The builds predate the latest NVIDIA and recovery fixes. All 60 launches activated once and returned 22 responses. Scheduled runs 3 and 29 each recorded one bridge capture at an unknown point. All other runs recorded zero.

| Offscreen measure | Scheduled | Immediate |
| --- | ---: | ---: |
| Median key response (ms) | 31.0 | 34.4 |
| p95 key response (ms) | 64.3 | 54.8 |
| p95 marker gap with input (ms) | 34.7 | 34.0 |
| p99 idle marker gap (ms) | 73.3 | 77.2 |
| Changed markers per second with input | 43.9 | 43.7 |
| Median whole-harness CPU seconds | 7.66 | 7.42 |

Immediate copy reduced per-run p95 response in 25 pairs but improved the median in only eight. Each pair has just 16 retained keys per arm, so per-run nearest-rank p95 is the maximum. The table pools 480 retained responses per arm. Excluding the pilot and both pairs with captures leaves 25 pairs. Median response still rose from 31.1 to 34.3 ms and p95 fell from 64.3 to 55.0 ms. CPU totals include startup, compilation and child processes on a shared development host. Keep scheduled delivery.

**Absolute deadlines.** In [four alternating Intel pairs](https://github.com/hugoocoto/n2t/blob/main/docs/paper/bench-results/gpu-absolute.json), the [60 Hz candidate](../tools/bench/absolute-gpu.patch) skipped missed ticks and preserved future ticks on early redraws. Both arms had tracing enabled. All eight Helium launches activated once with zero bridge captures and all 176 responses arrived. After warmup, 64 keys per arm gave a median of 32.6 ms on the current 16 ms clock and 48.4 ms on absolute deadlines. P95 rose from 68.0 to 77.7 ms. Idle p95 gaps stayed near 34 ms and input p95 gaps rose from 34.8 to 35.1 ms.

Median commit-to-copy time rose from 13.93 to 14.51 ms for normal frames and from 1.60 to 1.78 ms for early frames. For normal frames, median time from commit to SDL presentation return rose from 19.25 to 20.35 ms, including probe readback. Mean CPU time across the entire harness rose from 7.01 to 7.29 seconds per run. Keep the 16 ms clock. The 250 ms injection interval spans exactly 15 nominal 60 Hz ticks, so vary input phase before drawing conclusions about other workloads.

**Hybrid graphics.** The same offscreen Intel viewer displayed Balatro with either Mesa Intel ADL GT2 or NVIDIA RTX 2050 rendering the game. We verified the renderer at swaps 0, 20 and 60 through both launcher favorites. Separate runs with the GPU link enabled reported an active link on both routes. With bridge and viewer forced to the same vendor, both Intel and NVIDIA passed the paused spectator, failed import and missing release checks. These short runs do not establish battery use or display latency.

**Switching and fallback.** With a single Intel viewer and Mesa bridge, successive app launches used Intel, NVIDIA PRIME and Intel. During the PRIME run, one injected import failure triggered raster delivery and the GPU link reactivated after 1.11 s. Live context migration remains untested.

Forcing the bridge and app onto NVIDIA with an Intel viewer produced six real import rejections. Raster motion continued between attempts, stopped on pause and resumed afterwards. Over about 5.3 s of motion, the server, bridge and viewer together used 1.39 CPU cores at 39.9 changed markers/s versus 1.41 cores at 37.2 markers/s with GPU delivery disabled. These short samples exclude the app and cannot establish retry cost. The [hybrid smoke test](../tools/bench/smoke-hybrid.sh) injects three rejections and requires at least three new marker changes and bridge readbacks after each.

**Spectator joins.** The [server](../server/n2t_server.c) skips the 500 ms repair wait if the matching producer descriptor is still in its send queue. The producer could not have used that link. In the [pressure test](../tests/test_server_pressure.c), blocking descriptor delivery after sending the header now allows immediate replay without canceling a previous repair deadline. Once the descriptor has been sent, a stalled producer can still leave the spectator with old pixels at timeout. Test a per-link producer signal that distinguishes an unused link from a pending replacement image.

**Next experiments in order**

1. Trace frame age from video callback through Wayland scheduling and GPU release to presentation. Compare fixed cadence with refresh-aligned pacing, following [LoopTailor](https://www.usenix.org/conference/nsdi25/presentation/li-yang). The [video callback](https://developer.mozilla.org/en-US/docs/Web/API/HTMLVideoElement/requestVideoFrameCallback) tracks browser composition. For physical Wayland, record [presentation feedback](https://wayland.app/protocols/presentation-time) on the viewer surface, including discarded commits. Align the compositor clock with the trace clock before subtracting timestamps. Use a camera or sensor to verify panel timing.
2. Repeat the trace across devices. If synchronous waits dominate, test [EGL native fences](https://registry.khronos.org/EGL/extensions/ANDROID/EGL_ANDROID_native_fence_sync.txt) for producer completion and viewer release. Try a second slot only if one is frequently blocked. Present the newest ready image, bound memory and retain the synchronous fallback.
3. For simultaneous viewers, sample an independent remote image only when downstream credit permits. Compare a stalled reader and constrained SSH against shared raster fallback. [Salsify](https://www.usenix.org/conference/nsdi18/presentation/fouladi) motivates budgeting each frame against delivery time before replacing the wire transport. [Adaptive Frame Rate](https://www.usenix.org/conference/nsdi23/presentation/meng) shows how a receiver can become the bottleneck. Independently limit viewer CPU and link capacity, then compare ACK delay with local tile processing time before attributing a backlog to the network.
4. Compare H.265/HEVC with H.264 in isolated `tools/bench/game-video.c` experiments on LAN and constrained links. Match visual quality at 1080p60 using hardware encoding and decoding, direct YUV, and no B-frames or lookahead. Measure bitrate, p50/p95/p99 input-to-display latency, CPU usage, frame pacing and dropped frames. Proposed targets relative to H.264 are at least 25% lower bitrate, less than 1 ms added p95 latency and no regression in responsiveness or pacing.

**What to avoid.** The [current contract](rfc/n2t-protocol.typ) forbids forwarding producer descriptors. A DMA-BUF can remain writable and expose padding or other storage. A [fence](https://docs.kernel.org/driver-api/dma-buf.html) orders access without making the image immutable. Do not send game allocations to viewers or treat a frame ACK as GPU completion. Do not enable a shared writable pool across untrusted viewers. The local path requires explicit trust, per-viewer authorization, bounded bridge-owned storage and a release after the last GPU read. Keep these descriptors off SSH. A release must identify its generation so a late reply cannot free a reused slot.

**Fallback and recovery.** Use one local trusted viewer, a matching device and a complete opaque layer. Fall back on import failure, unsupported format, modifier or sync, overlapping layers, exhausted slots or device loss. Provide a complete image on transition, resize or reconnect, including when a remote viewer joins a static session. Preserve replay, clipping, input mapping and spectator isolation. An old peer gets sealed SHM or ordinary inline tiles. Keep native UI commands lossless. For high-motion remote output only, measure a bounded low-delay encoder against the current SSH path before committing to a codec or new transport. Use the [roadmap](https://github.com/hugoocoto/n2t/blob/main/ROADMAP.md#local-games-and-mixed-viewers) to track the experiments.

The numbered studies below preserve the original comparison plans.
Their checkboxes describe experiments, including work since implemented
such as combined startup, prefix compression and Landlock. Use the
[roadmap](https://github.com/hugoocoto/n2t/blob/main/ROADMAP.md#research-priorities) for outstanding priorities.

## 1. Locate serialized work and missed display frames

[X-Trace: A Pervasive Network Tracing Framework](https://www.usenix.org/legacy/events/nsdi07/tech/full_papers/fonseca/fonseca.pdf)

Rodrigo Fonseca, George Porter, Randy H. Katz, Scott Shenker and Ion Stoica · NSDI 2007. The proceedings PDF and [session record](https://www.usenix.org/conference/nsdi-07/presentation/x-trace-pervasive-network-tracing-framework) include Stoica, who is missing from the USENIX BibTeX export.

X-Trace propagates a task identifier across layers and reconstructs causal edges. A parent waiting for a child should not be charged again for the child's elapsed time.

- [ ] **Check** — In the benchmark, correlate each launch with SSH process starts, [manager requests](../tools/cli/native/manager.cpp), destination work, [window presentation and scoped viewer startup](../tools/cli/native/tabs.cpp), first commit and first selectable row or preview. Use local monotonic durations and request ordering across hosts. Count encrypted bytes separately from framed bytes.
- [ ] **Change** — Also trace first input after idle through [SDL dispatch, ACK and present](../gui/main.c). In the retest, 92% of the gap between the fastest and slowest after-idle groups fell between `SDL_RenderPresent` and Xvfb pixel detection, suggesting host scheduling variance. If completed frames wait in the event loop, try presenting at the next complete desktop boundary before draining another batch. Compare visible p95, idle CPU and throughput. Earlier presentation may increase redraws. Tracing itself saves no time. Compare trace-off runs and record only opaque trial IDs, timings, counts and operation names.

## 2. Shorten managed picker startup

[Network File System (NFS) Version 4 Minor Version 1 Protocol](https://www.rfc-editor.org/rfc/rfc8881.html#section-16.2)

D. Noveck (editor) and C. Lever · IETF RFC 8881, 2020.

NFS COMPOUND executes an ordered sequence in one RPC and stops on error. Earlier success can survive later failure. The useful idea for n2t is moving a known dependency to the destination without promising atomicity.

- [ ] **Check** — Count actual `_rpc` calls before `_view` for All, Running and Overview. The earlier [command dispatch](../tools/cli/native/command.cpp) started All separately. The current [window path](../tools/cli/native/tabs.cpp) requests a window and session snapshot with `start` for an empty bundled picker. Count fallback `list` and `present` requests when fields are absent. Compare with [Connect's existing SSH master](../tools/cli/native/connect.cpp).
- [ ] **Compare** — Combined startup is implemented. Run 30 paired launches per profile against the earlier separate start and presentation calls. Verify that All starts once and Running reuses the initial window. Keep the scoped viewer connection and old-peer path. Expect one fewer serialized exchange per merged pair, possibly an SSH setup too. Measure time to selection and preview separately. Test failure after creation and lost replies for orphan windows or duplicate leases. Never retry an ambiguous mutation blindly.

## 3. Diff full draw lists against an acknowledged base (prefer Zstd prefix over VCDIFF)

[Zstandard Compression (RFC 8878)](https://www.rfc-editor.org/rfc/rfc8878) · [The VCDIFF Generic Differencing and Compression Data Format (RFC 3284)](https://www.rfc-editor.org/rfc/rfc3284.html)

Yann Collet and Murray Kucherawy · IETF RFC 8878, 2021; D. Korn, J. MacDonald, J. Mogul and K. Vo · IETF RFC 3284, 2002.

The [server](../server/n2t_server.c) can compress a full draw list against the last acknowledged list for the same attachment and surface. The native GUI opts in with `N2T_ZSTD_PREFIX=1` on remote connections.

- [ ] **Check** — Replay consecutive uncompressed DRAW payloads for typing, scrolling, picker filtering and resize. Compare `ZSTD_CCtx_refPrefix` (with LDM) and VCDIFF against the smaller of raw and standalone Zstd, including CPU and retained bytes per viewer. [M7 echo](../tools/bench/README.md#terminal-echo) already fell from 11,408.5 to 1,110.77 downstream bytes/key with compression. Measure the managed picker separately.
- [x] **Implemented** — Peers negotiate `ZSTD_PREFIX`. The server sends an independent list when the base is uncertain, after resize or reconnect, or when a prefix saves no bytes. Sending changed rows alone previously lost content.
- [ ] **Verify** — Compare decoded hashes and unchanged rows after skipped commits and reattachment.

## 4. Pace replaceable previews per viewer

[Salsify: Low-Latency Network Video through Tighter Integration between a Video Codec and a Transport Protocol](https://www.usenix.org/conference/nsdi18/presentation/fouladi)

Sadjad Fouladi, John Emmons, Emre Orbay, Catherine Wu, Riad S. Wahby and Keith Winstein · NSDI 2018.

Salsify uses transport feedback to choose a frame that fits current capacity or skip it while preserving decoder state. For n2t the choice is when to enqueue a replaceable preview. TCP still controls congestion.

- [ ] **Check** — Extend [blocked fanout](../tools/bench/README.md#path-fanout-and-replay) with animated visible previews and foreground typing. Vary one viewer's rate and introduce stalls. Log queued bytes, ACK intervals, preview age and both viewers' key-to-visible p95. SDL acknowledges commits before presentation, so ACK timing alone cannot measure responsiveness.
- [ ] **Change** — Compare existing [credit and replay limits](../server/n2t_server.c) with deferring unsent previews when estimated drain time exceeds one preview interval. Keep only the newest complete state and bound deferral once credit returns. Preserve ordered control, foreground commits and partially written frames. Expect less queueing on constrained links. Reject if previews starve, catch-up bytes erase the gain, final hashes differ or the fast viewer slows.

## 5. Limit what a replacement desktop component can do

[Capsicum: Practical Capabilities for UNIX](https://www.usenix.org/conference/usenixsecurity10/capsicum-practical-capabilities-unix)

Robert N. M. Watson, Jonathan Anderson, Ben Laurie and Kris Kennaway · USENIX Security 2010.

Capsicum restricts access to global namespaces and lets a process delegate a descriptor with fewer rights. Apply this reduction of authority to the existing [session grants](rfc/n2t-protocol.typ). Protocol feature bits alone convey no authority.

- [ ] **Check** — Give an external Overview only scoped LIST, WATCH and preview VIEW. Exercise two desktops sharing one app. Revoke a visible preview while delivery is queued, replace the launch under the same name and reconnect. Assert zero subsequent private deliveries, focus changes, resizes, input, lifecycle changes or extra interactive viewers.
- [ ] **Change** — If current grants need broader access, prototype a server-owned reference bound to connection, desktop, launch and allowed operations. Derive only subsets and recheck at delivery. Compare with direct grant checks for state per preview and restart complexity. Prefer direct checks if equivalent. This limits compositor authority within the protocol. Same-user executable isolation still requires an OS boundary.

## 6. Authorize clipboard transfers at the gesture

[Design of the EROS Trusted Window System](https://www.usenix.org/conference/13th-usenix-security-symposium/design-eros-trusted-window-system)

Jonathan S. Shapiro, John Vanderburgh, Eric Northup and David Chizmadia · USENIX Security 2004.

EROS ties transfer authority to a user action the window system can observe. The [SDL viewer](../gui/main.c) has clipboard synchronization for direct sessions and routes desktop events separately. Extending automatic synchronization to every layer would blur the user's intended recipient.

- [ ] **Check** — Use distinct synthetic clipboard markers on two viewers. Test paste while opening a modal, switching focus, reconnecting and receiving a delayed reply. Require exactly one delivery to the intended writable target and zero to previews, spectators or the other desktop.
- [ ] **Change** — Prototype explicit local paste of bounded UTF-8 text with a one-use authorization tied to the current desktop focus generation and launch. Reject stale generations at the server. Keep local clipboard writes under separate local policy. Expect fewer accidental transfers and no background clipboard traffic for this path. A stale focus may require a second gesture. Compare with existing committed-text input before adding any opcode, including multiline paste and IME duplicate checks.

## 7. Estimate the safe limit of speculative echo

[Tolerating Latency in Replicated State Machines Through Client Speculation](https://www.usenix.org/conference/nsdi-09/tolerating-latency-replicated-state-machines-through-client-speculation)

Benjamin Wester, James Cowling, Edmund B. Nightingale, Peter M. Chen, Jason Flinn and Barbara Liskov · NSDI 2009.

Speculation can overlap waiting with reversible work. The paper's output-commit rule matters more here than prediction accuracy. Pixels already seen cannot be rolled back. This adds a safety criterion to the existing Mosh reference.

- [ ] **Check** — Replay synthetic delayed input offline against authoritative frames. Measure exact matches, possible milliseconds saved and wrong visible characters for plain editing, no-echo prompts, IME composition, consumed shortcuts, focus loss and concurrent writers. Median compressed delayed echo to decoded commit was 43.5 ms in initial M7 and 43.124 ms in the retest. These medians bound the typical wait that speculation could hide before commit.
- [ ] **Change** — Trial speculative glyph preparation off-screen only for explicitly eligible committed text. Reveal it only on a matching authoritative draw. Discard on mismatch, focus change or disconnect. Exclude sensitive or unknown contexts and never replay input. This can save rendering work after arrival but leaves the network wait intact. Drop it if the CPU cost exceeds the measured presentation gain. A generic viewer cannot infer safe echo from past terminal output.

## 8. Gate terminal commits on synchronized output

[Synchronized Output (DEC Private Mode 2026)](https://gist.github.com/christianparpart/d8a62cc1ab659194337d73e399004036)

Christian Parpart · Contour / Ghostty terminal specification.

TUIs such as Neovim, `htop`, `btop` and `lazygit` bracket multi-line screen redraws with `CSI ? 2026 h` / `CSI ? 2026 l`. The [terminal](../plugins/term/n2t_term.c) already defers ordinary commits during synchronized output with a 32 ms deadline.

- [ ] **Check** — Record commit counts and partial-frame captures during rapid Neovim/TUI redraws over local Unix and delayed SSH.
- [ ] **Check** — Measure the existing deadline with incomplete sequences. Compare commit count, downstream bytes and visual tearing before tuning it.

## 9. Eliminate head-of-line blocking and enable roaming with QUIC

[QUIC (RFC 9000)](https://www.rfc-editor.org/rfc/rfc9000) · [An Unreliable Datagram Extension to QUIC (RFC 9221)](https://www.rfc-editor.org/rfc/rfc9221)

Jana Iyengar and Martin Thomson · IETF RFC 9000, 2021; Tommy Pauly, Eric Kinnear and David Schinazi · IETF RFC 9221, 2022.

Over SSH/TCP, a single lost packet stalls foreground typing behind background Overview previews and raster tiles, and Wi-Fi/network handoffs tear down the connection. QUIC provides independent multiplexed streams, 0-RTT connection migration, and congestion-controlled unreliable datagrams (RFC 9221) suited to replaceable preview thumbnails.

- [ ] **Check** — Measure foreground key-to-visible p95 under 1–3% packet loss while 4+ Overview previews or a raster app (`n2t-web`/`n2t-pdf`) stream over TCP/SSH vs. an independent-stream prototype.
- [ ] **Change** — Evaluate a QUIC transport sidecar mapping control/input, foreground draw lists, and replaceable previews onto separate streams/datagrams, while keeping SSH stdio as the zero-setup fallback.

## 10. Sandbox untrusted plugins without namespaces using Landlock LSM

[Landlock: Unprivileged Access Control](https://www.kernel.org/doc/html/latest/userspace-api/landlock.html)

Mickaël Salaün · Linux Kernel Documentation (Linux 5.13+, ABI v1–v4+).

Landlock is Linux's practical, unprivileged, stackable counterpart to Capsicum. Unlike `bwrap`, it requires neither root nor user namespaces (so it works inside unprivileged containers and restricted distros) and lets parser/UI plugins self-restrict filesystem and TCP access before touching untrusted input.

- [ ] **Check** — Audit filesystem and network access needed by `n2t-image`, `n2t-pdf`, `n2t-tabs`, `n2t-picker` and `n2t-commands` after opening their inherited sockets and target files.
- [ ] **Change** — Add an optional self-sandboxing helper in `libn2t` that applies a minimal Landlock ruleset (`landlock_create_ruleset` / `landlock_restrict_self`) when the kernel supports it, complementing existing `bwrap` isolation.

## 11. Visually separate host trust domains in the compositor

[Qubes OS GUI Virtualization Architecture](https://www.qubes-os.org/doc/gui/)

Joanna Rutkowska and Rafal Wojtczuk · Qubes OS Project.

Qubes prevents remote or untrusted apps from spoofing trusted local prompts by rendering window decorations and per-domain color borders exclusively in the trusted GUI domain.

- [ ] **Check** — Audit how `n2t-tabs` and `n2t-picker` visually distinguish local tabs from remote SSH tabs and read-only spectator views.
- [ ] **Change** — Add compositor-owned host/trust-domain color badges (configurable via `theme` in `cli.lua`) on the tab strip and Overview headers so users can tell local, remote and read-only surfaces apart at a glance.

## 12. Close presentation-latency blind spots and accelerate raster scrolling

[Wayland Presentation Time Protocol (`wp_presentation`)](https://wayland.app/protocols/presentation-time) · [THINC (SOSP 2005)](https://www.cs.columbia.edu/~nieh/pubs/sosp2005_thinc.pdf) · [RFB CopyRect (RFC 6143)](https://www.rfc-editor.org/rfc/rfc6143)

Wayland Project; Ricardo A. Baratto, Leonard N. Kim and Jason Nieh · SOSP 2005; Tristan Richardson and John Levine · IETF RFC 6143, 2011.

In M7 retests, 92% of the gap between fast and slow after-idle groups occurred after `SDL_RenderPresent`. Where available, `wp_presentation` reports compositor presentation timing. Record discarded frames and timestamp quality flags separately. For pixel-heavy apps (`n2t-web`, `n2t-pdf`), THINC/RFB-style `CopyRect` scroll blits avoid re-encoding unchanged pixels on scroll.

- [ ] **Check** — Capture `wp_presentation` feedback timestamps alongside X-Trace spans on physical Hyprland, and measure scroll bandwidth on `n2t-pdf` and `n2t-web` with dirty tiles alone vs. `CopyRect` + exposed edge strip.
- [ ] **Change** — Only if scroll bandwidth dominates WAN usage, add a bounded `CopyRect` blit operation to raster updates, retaining full-tile fallback on resize or uncertain base.

## Bibliography

See [docs/paper/refs.bib](https://github.com/hugoocoto/n2t/blob/main/docs/paper/refs.bib) for `xtrace`, `nfsv41`, `vcdiff`, `zstd`, `salsify`, `capsicum`, `eros-window`, `client-speculation`, `quic`, `quic-datagram`, `landlock`, `qubes-gui`, `dec-2026`, `wp-presentation`, `thinc` and `rfb`.
