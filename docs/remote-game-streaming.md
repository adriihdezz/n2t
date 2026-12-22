# Remote games on n2t

Research decision record · 21 December 2026 · original base `592bcc8` · stabilized baseline `7250856` · no production or protocol changes

**Measure the active writer on two machines before changing transport.** Run the game, its native bridge and the server on A with a generic viewer on B. Keep n2t in charge of the session, input and composition. Start with today's raster path at SDR 1080p60. The first candidate is low-delay video for the moving surface over the same SSH connection. Test a stalled second viewer, 720p60, 1080p120 and higher resolution separately.

## What the single-host experiments establish

The experiments used `bd12b7e`. Its production code matches `7250856`. Each probe ends at a different point in the pipeline. Their times cannot be added or used to estimate a gameplay speedup.

| Measured on one laptop | Result | What remains open |
|---|---|---|
| [Active writer and deterministic pan](remote-game-benchmark.md) | Two software-rendered pairs gave 14.0–14.4 distinct fps over Unix and 7.4–7.6 over private SSH pipes. Per-run p95 key-to-matching-pixel was 209–215 ms and 504–583 ms respectively. | Even Unix fell far short of 60 Hz. Synchronous readback before SDL presentation, shared CPU and different raster paths confound the comparison. |
| [H.264 batch checks](remote-game-codecs.md) | Both VA-API and NVENC encoded 120 synthetic frames at a target 12 Mbit/s. Both hardware decoders handled each stream. With a 200 kbit buffer, mean SSIM was 0.9482 and 0.9913 respectively by encoder. | Test RGB conversion, HUD quality, device copies and per-frame delay under game load. |
| [Byte-verified SSH replay](remote-game-transport.md) | A separate 180-frame NVENC stream used a 400 kbit buffer. With a 50 ms credit delay from receipt, two slots met the 40 ms receipt budget for 6/180 frames and four for 180/180 in each of three runs. A 250 ms reader stall reduced four slots to 133–134/180. | The fixture drains every frame at nominal 60 Hz release times. It excludes TCP, n2t snapshot skipping, decoding and display. |

One of two additional same-machine host/viewer runs missed marker 5. It remains an unattributed failure because the game had no trace. In a [separate traced run](remote-game-benchmark.md#trace-a-missing-marker), the game polled key 6 and successfully updated its surface at ticks 197 and 205. The viewer jumped from tick 192 (5) to 207 (7). A missing viewer marker alone cannot establish input loss or identify the stage that skipped the response. A later unpaired SSH integration check matched 20/20 at 10.8 fps and 349 ms p95. This variation makes paired repeats essential.

**Model only.** At 40 ms RTT and 20 Mbit/s, the same encoded sizes yielded 2/180 on-time receipts with two slots and 180/180 with three. With six slots a single simulated 40 ms hold raised the maximum gap from 18.86 to 56.10 ms while p95 age moved only from 30.32 to 30.39 ms. Neither the model nor the pipe test establishes a live credit setting.

## Two-machine raster baseline

With a wired Debian host and a Wi-Fi viewer, the [1080p60 SSH baseline](remote-game-benchmark.md#two-machine-lan-baseline) delivered 3.2–4.4 distinct fps. Across three runs, 50 of 60 inputs matched within one second. Matched responses took 580 ms p50 and 694 ms p95. In two additional traced runs, the game received all 40 inputs and updated every marker, yet four markers never appeared at the viewer probe. The next measurement needs to follow each tick from the game surface through the bridge, server and viewer.

The [standalone H.264 prototype](remote-game-benchmark.md#h264-over-ssh-prototype) delivered 53.8–59.4 distinct fps at about 10 Mbit/s over SSH with CPU encoding and VA-API decode. It matched 59/60 synthetic inputs at 42.5 ms p50 and 70.5 ms p95. A 366 ms hold and visible-marker skip remain. The probe bypasses the application and compositor path through n2t. It establishes feasibility for the media loop alone.

With the [n2t-backed SSH source](remote-game-benchmark.md#n2t-backed-ssh-results), both three-run batches matched 60/60 at 112.5/141.8 and 111.0/136.6 ms p50/p95. The adapter adds n2t input, game, Wayland and SHM replay while retaining the private video viewer. These historical batches cannot isolate integration cost or establish production performance.

The [matched local GUI trials](remote-game-benchmark.md#production-gui-at-the-remote-game-input-cadence) measured software video against lossless replay. The [production selector](guide.md#optional-linux-h264-replay) requires three broad changes less than 350 ms apart and blocked exact replay on the last two. The [local NVIDIA comparison](remote-game-benchmark.md#automatic-nvidia-selection-on-the-laptop) showed 10.1–10.3 fps. The [production LAN run](remote-game-benchmark.md#debian-nvidia-lan-run-live-rk7tqyt9) and [short SSH trials](#what-the-current-h264-experiments-test) confirmed two-host playback. Sustained 60 distinct presentations per second and paired comparisons against lossless replay remain open.

**Follow the [remote video priorities](../ROADMAP.md#remote-video-priorities).** Establish source cadence and presentation timing first. Repeat on wired LAN and at 40 ms RTT and 20 Mbit/s. Retain failures and trace skipped source ticks, time awaiting credit, queue age after admission and presentation separately. Sweep all five windows on fixed replay before choosing the smallest that meets the [receipt and queue targets](remote-game-transport.md#comparison-to-run-on-authorized-test-hosts). Optical response remains unmeasured.

### What the current H.264 experiments test

**When to start encoding.** [Salsify](https://www.usenix.org/conference/nsdi18/presentation/fouladi) jointly chose frame size and transmission time from capacity estimates. [Goel et al. §§3–4](https://www.eecg.toronto.edu/~ashvin/publications/low-latency-tomccap08.pdf#page=4) distinguish unsent TCP bytes waiting behind the congestion window from bytes already in flight. n2t’s opt-in adaptive overlap uses a different signal. It aims to start the next prediction one warm encode time before the expected viewer ACK. The send-to-ACK interval includes receiver work and cannot reveal SSH’s TCP backlog. Later commits coalesce into the latest pending state, much like replacing only the waiting update in [Costa et al. §IV-C](https://arxiv.org/pdf/1506.08637#page=13). Work in progress continues, so a short-lived marker can still disappear.

**When to wake the viewer.** [Li et al. §§3–4](https://www.usenix.org/system/files/nsdi25-li-yang.pdf) separate decoding from subsequent waits for display synchronization. While awaiting pixels, the idle Linux viewer polls the decoder for up to 1 ms in place of a fixed sleep. Readiness can wake it early. The paper does not establish a polling interval or a display latency gain.

**Where to convert color.** [GamingAnywhere pp. 14–16](https://gaminganywhere.org/pub/2014tomccap.pdf#page=14) profiles format conversion separately from encoding. [NVIDIA’s guide](https://docs.nvidia.com/video-technologies/video-codec-sdk/13.1/nvenc-video-encoder-api-prog-guide/index.html) documents RGB input support. n2t’s optional packed input skips CPU conversion but copies 4 instead of 1.5 bytes per pixel before padding. Output remains 4:2:0. Check color fidelity and upload cost.

Follow the [three-arm benchmark](remote-game-benchmark.md#ack-timed-overlap-experiment). Verify the actual encoder input, separate fallbacks and report misses and longest holds alongside matched p95. All three arms share the viewer poll, so they cannot isolate its effect. The marker probe ends before presentation.

**Live SSH trials, 22 December 2026.** Each five-second production GUI window matched 20/20 synthetic inputs. Across each full session, NVIDIA encoded and decoded every verified video frame without fallback, with one exact repair per run. Times are in ms.

| Trial | Wait / NVENC input | Distinct fps | Down/up Mbit/s | Response p50/p95 | Longest hold | Verified | Encode p50 | Queue to ACK p50 |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| `l49vt856` | Half-ACK / `yuv420p` | 36.0 | 7.039/0.008 | 74.817/124.601 | 226.758 | 210 | 14.633 | 13.107 |
| `e5_lyp17` | Adaptive / `yuv420p` | 43.4 | 8.301/0.010 | 76.139/104.881 | 51.262 | 248 | 14.413 | 12.834 |
| `3zw1ys20` | Adaptive / `rgba` | 53.2 | 10.409/0.011 | 68.527/85.272 | 41.927 | 303 | 8.800 | 12.712 |

The half-ACK run had a 298.515 ms response outlier. With adaptive overlap, RGBA cut the observed full-session median encode time by 5.6 ms while queue-to-ACK changed by only 0.1 ms. Encoding the next frame can overlap the previous frame’s ACK wait, which includes viewer work. Downstream traffic rose. One run per arm cannot establish causality. All missed both targets of 57 distinct fps and median response below 50 ms. Response ends at matching marker pixels before presentation. Physical display latency and image quality remain unverified.

**Follow-up with NVENC RGBA.** Four more five-second SSH trials reversed the wait order in the second pair. All 80 inputs matched. Each row pools 40 responses across two runs.

| Wait | Trials in run order | Distinct fps | Response p50/p95 (ms) | Down/up Mbit/s |
|---|---|---:|---:|---:|
| Adaptive | `2_21f5h3`, `6xjofhah` | 51.4, 51.8 | 69.426/93.320 | 10.118/0.011 |
| Early | `q8cva6ka`, `68_jbj0u` | 56.0, 52.0 | 68.725/93.498 | 10.748/0.012 |

Early gained 4.6 distinct fps in the first pair and 0.2 in the second, with higher downstream traffic and no pooled p95 improvement. Full-session source rates varied from 54.2 to 57.4 surfaces/s. Only 9/80 Wayland input batches flushed before rendering. These two pairs cannot isolate either scheduling effect. No run met either target, and the marker still precedes presentation. Overlap, RGB input and stage logging remain off by default.

## What counts as a win

Maximize the number of **distinct, correctly rendered frames displayed before their deadline** at acceptable visual quality. Among configurations meeting that goal, minimize p95 and p99 physical input-to-visible-response delay. Report both axes when neither configuration dominates. A high bitrate, high decoder throughput or smooth repetition of old frames can all hide poor interaction.

Use two clocks for the player experience. Measure the age of the image currently on screen, including how long it remains there during a freeze. Separately time each input to its first **matching** visible result. A game can present a new frame long before it samples that particular input. An idle menu need not generate 60 identical frames each second.

### Three limits worth checking before choosing a transport

1. **Representation.** A 1920 × 1080 RGBA frame is 8,294,400 bytes. At 60 fps that is 3.98 Gbit/s before overhead. Even at an ideal 1 Gbit/s a full frame takes 66.4 ms to serialize. Damage tracking helps menus and small animated regions. Camera motion can change almost every pixel. Temporal compression belongs in this comparison.
2. **Credit.** The [GUI](../gui/main.c#L623) normally grants two outstanding commits per surface after the first. The [wire specification](rfc/n2t-protocol.typ#L906) returns credit before presentation. With a continuously changing surface and a fixed window W, throughput is bounded by approximately W divided by the mean time from consuming credit to its return. At 50 ms a two-slot path tops out around 40 fps. At 60 fps a 50 ms cycle needs at least three slots, with no margin. Measure actual cycles before changing anything.
3. **Queued bytes.** At 20 Mbit/s, 1 MiB actually queued takes 419 ms to drain. The [server high-water mark](../server/n2t_server.c) limits resource use. It expresses no latency target. Count user-space, pipe, socket, transport and decoder queues separately. Bytes already accepted by an ordered transport cannot be overtaken by a fresher frame travelling in that direction.

| Measured credit cycle | Two-slot ceiling | Minimum slots for 60 fps | Minimum slots for 120 fps |
|---:|---:|---:|---:|
| 10 ms | 200 fps | 1 | 2 |
| 25 ms | 80 fps | 2 | 3 |
| 40 ms | 50 fps | 3 | 5 |
| 50 ms | 40 fps | 3 | 6 |
| 80 ms | 25 fps | 5 | 10 |

These are arithmetic bounds for one commit per frame. RTT alone understates a cycle that also includes serialization and receiver work. More outstanding frames in transit may be necessary. More waiting frames at the encoder or display simply add age. Measure in-flight data separately from work waiting to start.

**Check against n2t's own evidence.** I pooled the three 30-action runs per case in the [P7.2 SSH data](paper/bench-results/p7.2-ssh-benchmark.json), using nearest-rank percentiles. On the emulated 40 ms, 20 Mbit/s path, terminal draw commands took 71.1 ms median and 91.5 ms p95, versus 529.1 and 541.6 ms for the full-frame adapter. Downstream encrypted bytes per action averaged 28,664 versus 1,107,264. This supports retaining compact representations where they work. The [benchmark design](paper/n2t-paper.typ#L242) places the **producer** across the link in the raster case. Its 64 × 64 patch timings cannot stand in for remote gameplay. Neither test timed scanout.

## Preserve the n2t model

The [product tests](product.md#how-to-review-a-proposed-feature) ask whether independently written apps and viewers can interoperate and whether a missing component leaves the rest usable. The smallest general capability is an optional representation for a changing rectangular surface. It also works for a video player, CAD viewport or browser. No game names, game-specific controls, full desktop capture or local installation of the remote game are needed.

| Responsibility | Machine A | Machine B |
|---|---|---|
| Session and control | Server owns leases, focus, authorized surfaces, layout, generations and persistence | Viewer forwards physical input and applies the authorized scene |
| Moving pixels | Bridge or optional encoder consumes the approved surface near the GPU | Generic decoder supplies a texture to the ordinary compositor |
| Text, chrome, prompts and cursor | Existing draw commands, damage and reliable control | Render locally with the existing stacking and clipping rules |
| Recovery | Maintain access to a complete current image, request a fresh base when needed | Retain only the last complete authorized image while waiting for a replacement |

**Do not stream a desktop screenshot.** That would bake in another viewer's private picker, tab layout or confirmation. Sending an entire underlying texture can also expose pixels outside the viewer's grant even if the viewer visually clips them. Only encode content authorized for that recipient. If the permission boundary cannot be represented safely, keep the existing path. Keep the existing private confirmation ACK semantics. A media receipt never authorizes a desktop action.

**Keep the server headless.** First compare encoding from the existing raster with encoding next to the producer. With compatible hardware, test GPU conversion from RGB to NV12 and hardware encoding without a full CPU readback. Measure conversion, synchronization, GPU copy, queue and memory costs. Same-device sharing can still copy. DMA-BUF descriptors stay on machine A. Remote viewers receive encoded bytes. Never require EGL or a codec to start the server.

**Decouple slow viewers.** Share an encoded output only between recipients with identical authorized pixels, format, dimensions and compatible rates. Each retains independent pacing, recovery, credit and revocation. A stalled spectator cannot own the writer's only GPU buffer, delay input or force a global bitrate reduction. Compare a lower spectator rendition with a smaller raster preview. Measure the additional encoder sessions and bandwidth before adding a second rendition.

## What the literature changes

| Evidence | Decision for n2t | Boundary of the result |
|---|---|---|
| [GamingAnywhere, MMSys 2013](https://gaminganywhere.org/pub/2013mmsys.pdf) reported 34 ms per-frame processing in an open system. | Separate capture, encoding, input and display measurements. Keep comparable TCP and UDP cases. | Historical software pipeline. Processing time excludes parts of the interaction. |
| [LoopTailor, NSDI 2025](https://www.usenix.org/conference/nsdi25/presentation/li-yang) measured 112–403 ms interactive latency even on good networks. Up to five VSync waits contributed. Coordinating them reduced latency by about 34% on the partner platform. | Trace game sampling, Wayland callbacks, encoder submission, decoder output and SDL presentation. Vary their phase relative to refresh. | Android timings cannot predict Linux behavior. Disabling every synchronization point can tear or increase queues. |
| [Salsify, NSDI 2018](https://www.usenix.org/conference/nsdi18/presentation/fouladi) jointly optimized frame size and transmission time and reduced delay against five systems. | Decide whether to admit each frame before encoding. Recompute the byte budget from recent delivery and the deadline. | Its codec could try alternative encodings from saved state. Commodity encoders may lack that facility. |
| [Pudica, NSDI 2024](https://www.usenix.org/conference/nsdi24/presentation/wang-shibo) reported a 4.9-fold improvement in tail frame delay with 12.1% higher bitrate relative to its baselines. | Pace packets and track queue growth and fairness under competing traffic. Test whether a large keyframe creates the worst delay. | Network frame delay is only one part of input-to-photon time. |
| [AFR, NSDI 2023](https://www.usenix.org/conference/nsdi23/presentation/meng) found client decoding could dominate and reported 34% fewer stuttering events on average. | Measure receiver service time, decoded backlog and visible cadence. Lower frame rate or pixel count when decoding falls behind. | Network feedback alone cannot diagnose decoder overload. |
| [Hairpin, NSDI 2024](https://www.usenix.org/conference/nsdi24/presentation/meng) reduced recovery bandwidth cost by 40% and deadline misses by 32% on average. [Tooth, NSDI 2025](https://www.usenix.org/conference/nsdi25/presentation/an) studied over 60,000 sessions and found fixed redundancy misallocated protection across frame sizes. | Compare deadline-aware retransmission, per-frame repair and their combination under an equal **total** byte budget. | Hairpin's short edge RTT permits recovery rounds that may be impossible across a WAN. |
| [LADR, NSDI 2026](https://www.usenix.org/conference/nsdi26/presentation/wang-jing) attributed 66.5% of observed losses on Tencent START jointly to congestion and network treatment of UDP. | Test UDP reachability, competing flows, loss bursts and sustained path degradation. Preserve a working SSH-only mode. | Their deployment mix is specific. A frame delivered within 100 ms is not a 100 ms physical response. |
| [Playout buffer study, QoMEX 2025](https://web.cs.wpi.edu/~claypool/papers/cushion-qomex-25/) found the preferred policy depended on jitter. [Lyu et al., IFIP Networking 2024](https://dl.ifip.org/db/conf/networking/networking2024/1570990372.pdf) observed different adaptation policies across commercial services. | Compare immediate presentation, one refresh of slack and bounded adaptive buffering at matched quality. | Trace simulations and black-box services cannot specify an optimal SDL queue. |

### Which pixels and which codec

- **Sparse or static surfaces.** Keep lossless damage and draw lists. For sustained motion compare inter-frame video against the same content over compressed tiles. Measure elapsed encoding cost and changed area across multiple frames before switching. Use separate entry and exit thresholds to avoid oscillation. Repaint a paused menu or small text losslessly once motion settles.
- **First video candidate.** Test H.264 with no frame reordering, no lookahead, a small rate-control buffer and hardware decode where available. Pacing must absorb large refresh frames. Compare intra refresh and explicit decoder refresh after loss. [NVIDIA's encoder guide](https://docs.nvidia.com/video-technologies/video-codec-sdk/13.1/nvenc-video-encoder-api-prog-guide/index.html) describes low-delay tuning and a one-frame buffer as one option. Check other vendors independently.
- **Alternatives.** Compare HEVC and AV1 at matched perceived quality and resolution on each actual encode/decode pair. Include encode and decode p99, power and copy cost. Test all-intra on fast LANs as an independent-frame control. Compare 4:2:0 and 4:4:4 on text and colored HUD edges where supported. Specify range, color matrix and transfer function. Keep transparent layers on the existing path initially.
- **Later experiments.** [DeepGame](https://www2.cs.sfu.ca/~mhefeeda/Papers/mm21_deepGame.pdf) reported up to 36% bandwidth savings from content-aware quality allocation. Measure HUD legibility and missed peripheral targets before investing in prediction. [GRACE](https://www.usenix.org/conference/nsdi24/presentation/cheng) explores graceful degradation under loss with a neural codec. Compare its deployment and compute costs against commodity decoders.
- **Different application contracts.** [Kahawai](https://www.microsoft.com/en-us/research/publication/kahawai-high-quality-mobile-gaming-using-gpu-offload/) combines rendering on client and server. [Outatime](https://www.microsoft.com/en-us/research/publication/outatime-using-speculation-to-enable-low-latency-continuous-interaction-for-cloud-gaming/) renders possible future outcomes. Both are compelling for cooperating games. Requiring local game assets, rollback or predicted game state conflicts with transparent viewing of arbitrary remote applications.

## Transport decision

| Candidate | Why test it | What could defeat it |
|---|---|---|
| Current n2t over SSH | Exact compatibility and sparse updates. Establish cost before adding features. | Large changing images, assembly and credit limits. |
| Same SSH connection, low-delay video | Works through existing SSH policy and restricted networks. Isolates representation gains. | An earlier lost downstream byte holds up newer downstream data. More channels in one [SSH tunnel](https://www.rfc-editor.org/rfc/rfc4254.html#section-5) share the transport. |
| Independent reliable connection | Controls for stream isolation without changing loss recovery. Verify it actually uses a different transport connection. | Its own media stream still stalls on loss. Both connections compete for bandwidth. |
| WebRTC media with n2t control | Established packetization, congestion feedback, [NACK and repair](https://www.rfc-editor.org/rfc/rfc8834.html#section-6.1), and [connectivity mechanisms](https://www.rfc-editor.org/rfc/rfc8835.html). Strong option for browsers and NAT. | Dependencies, relay costs, buffering defaults and control over decode/presentation. Measure direct and relayed routes separately. |
| QUIC DATAGRAM media with n2t control | Native experiments can discard expired data and schedule individual frames. [RFC 9221](https://www.rfc-editor.org/rfc/rfc9221.html#section-5) defines negotiated, congestion-controlled delivery without automatic retransmission. | Requires application packetization, deadline handling, feedback and recovery. No datagram fragmentation by QUIC. Streams and datagrams on a connection share congestion control. |

SSH runs full duplex. A downstream video backlog does not intrinsically block an upstream key in the TCP sequence space. It can delay the visible response, and shared CPU, event loops and network queues can hurt both directions. Instrument those separately. A [Unity WebTransport prototype](https://publica-rest.fraunhofer.de/server/api/core/bitstreams/e876619e-d65d-4acc-a76b-e44207eb2f54/content) demonstrates feasibility. It does not settle the n2t transport comparison.

Prefer SSH alone when the alternatives have no material advantage. If loss drives late frames, compare a mature WebRTC stack first with a native QUIC alternative where precise scheduling matters. Keep any media endpoint optional, authenticated and tied to the existing authorized viewer, session, stream generation and expiry. No implicit public listener or assumption that an SSH jump host permits a direct route. Revoke on permission loss and reject delayed packets from old generations.

## Scheduling and recovery

**Work backward from display.** Estimate remaining time to the intended refresh after reserving downstream transit, decode and presentation. At a sustainable media rate of 12 Mbit/s and 60 fps, the average budget is 25,000 bytes per frame before overhead. A 100,000-byte refresh takes 40 ms even on a 20 Mbit/s link. Pace output, reserve capacity for control, audio if present and repair, and track the age of the oldest queued frame. Do not separately add transmission time to a transit measurement that already includes it.

**Admit the freshest complete source.** Keep at most one replaceable pending input to an encoder as a starting hypothesis. Allow concurrent hardware work where measurement justifies it. Never overwrite an in-use buffer. Once a frame becomes a codec reference, skipping it can invalidate all dependants. A late reference might still need decoding without display. Drop only safe layers or restart a chain from a verified independent frame. A partially written n2t message must finish or the stream must reset.

**Repair within the deadline.** Consider a lost packet with 18 ms left before display. If decoding and presentation need 6 ms, a repair round has at most 12 ms including loss detection and scheduling. A 5 ms RTT might fit. A 40 ms RTT cannot. On the latter path, compare proactive protection of essential references with dropping a disposable frame. A late repair can still help if it restores a reference needed by many future frames. Charge all repair traffic against the same budget. Under congestion, first reduce the offered load.

**Adapt to the bottleneck.** If the sender queue grows, lower encoded bytes per second and pace bursts. If transport is healthy but decoding lags, reduce pixel rate or codec complexity. If the encoder is starved by the game, compare GPU headroom caps with a lower capture cadence. If decoded frames wait for refresh, align submission or shorten the playout queue. Avoid changing all four controls on one sample. Test slow increases and fast reductions against fixed settings.

**Protect input.** Send press, release, text and focus transitions in order under the existing authority. Coalesce only replaceable motion within the same target and input epoch. Relative motion needs accumulated deltas. Never carry input through reconnect. Keep input dispatch independent of compression and blocked media writes. If audio is added, measure audio/video skew and underruns separately and bound the extra delay imposed by synchronization.

**Recover before optimizing.** Begin from a complete authorized base. Tie each media change to geometry and generation. On resize, revoke, decoder loss or transport switch, retire old references. Stop presenting revoked content immediately. On an authorized failure, request a current independent image, switch atomically and allow lossless recovery even when the game is paused. Never use a lossy decoded image as the exact base of a lossless delta. An older viewer must still get the normal committed surface. Track delivery credit, decoder completion and actual presentation separately.

## Experiment order and decision gates

1. **Measure the existing path on two machines.** Use a deterministic moving scene with an input-triggered marker, a fast camera pan, a mostly static strategy game and a terminal control. Also compare Sunshine/Moonlight on the same hosts, output resolution, display, game cap and bitrate where configurable. Record differing capture scope and any unmatched settings. Keep the same game save or replay.
2. **Isolate credit.** On a clean wired path, sweep measured credit cycles and windows of 1, 2, 3, 4 and 6. Record outstanding data, frame age and queue time. If throughput tracks the table while queues stay short, size in-flight credit for the path. If queue age rises first, stop expanding credit.
3. **Isolate encoding and copies.** Compare tiles, independent frames and low-delay H.264 on SSH. Measure GPU capture versus CPU staging under the same game load. Compare codecs only on pairs with functioning decode. Check screenshot edges and HUD readability as well as objective quality scores.
4. **Isolate transport.** Replay identical encoded traces with the same arrival schedule, pacing and total byte ceiling across the transport candidates. Then repeat with live interactive adaptation enabled. Fixed traces establish transport cost. Live trials reveal feedback effects.
5. **Test tails and failure.** Start with wired LAN, Wi-Fi and the repository's 40 ms / 20 Mbit/s profile. Vary one factor at a time across 10–100 Mbit/s, 5–80 ms RTT, asymmetric capacity, jitter, isolated and burst loss, competing upload/download and UDP blockage. Repeat finalists across a real WAN. Add a stopped spectator, reconnect while paused, device reset, absent decoder, resize and lease revocation.
6. **Require reproducibility.** Alternate baseline and candidate order across 30 paired runs per finalist and profile, following the [project comparison protocol](research.md#research-proposals-for-n2t-after-m7). Separate cold start, settled motion, first action after idle and recovery. Schedule inputs independently of responses, following [Schroeder et al.](https://www.usenix.org/legacy/event/nsdi06/tech/full_papers/schroeder/schroeder_html/). Count timed-out inputs and failed runs. Publish raw traces, paired differences and confidence intervals resampled by run.

Trace input capture, server receipt, game response marker, buffer commit, conversion, encoder start/end, first/last transmitted and received packet, decoder start/end, presentation and optical response. Use a single viewer clock for input-to-visible intervals. Use per-host monotonic durations for stage timing and report synchronization uncertainty for one-way estimates. Validate with a physical actuator and sensor or high-speed camera. Keep software readback results separate.

**Promotion rule.** Reject a candidate that leaks private pixels, loses authorized input, shows mixed generations, breaks fallback or stalls the writer behind a spectator. Among the survivors compare p50/p95/p99 matched response, worst freeze, time-weighted image age, on-time distinct fps, delivered quality, directional wire traffic, queue depth, CPU/GPU usage and energy. Require a reproducible gain at matched quality and no material regression for ordinary n2t apps. Decide the acceptable tradeoff between cadence and latency before analyzing results. Keep the simpler route when the difference falls inside measurement uncertainty.

**Remaining attribution question.** At 1080p60, does the current remote writer spend more time waiting for credit, serializing pixels, waiting for the game, or waiting for the display? Use repeated traces with matched source pacing to isolate the limiting stage.
