# Which transport can deliver 60 moving frames per second?

Research on `bd12b7e`, 21 December 2026. **Measure credit and queue age on SSH first.** On a fixed 1080p60 trace, delaying credit by 50 ms made an otherwise fast private SSH pipe miss 174 of 180 receipt deadlines with two slots. Four slots restored cadence. A stopped reader still produced a quarter-second gap. These are isolated replay results. No video protocol, network benchmark or gameplay latency claim follows from them.

## What today's viewer actually traverses

* The [desktop launcher](../tools/cli/native/tabs.cpp#L1107) targets a scoped [remote window](../tools/cli/native/main.cpp#L145). The [transport](../libn2t/n2t_transport.c#L933) gives `ssh -T` pipes and can reuse a master. Remote `_view` runs the [bridge](../tools/n2t_bridge.c#L43) to a Unix socket. It polls both directions with separate 65,536-byte buffer limits. The desktop coordinator can have another bridge. Check which connection carries each event before attributing delays.
* [SSH channels](https://www.rfc-editor.org/rfc/rfc4254.html#section-5.2) have byte windows. Channels on one master still share an underlying [ordered TCP stream in each direction](https://www.rfc-editor.org/rfc/rfc9293.html#section-2.2). A lost downstream byte can delay downstream focus or pixels. An upstream key can still arrive promptly. Measure dispatch and its visible consequence separately.
* [Viewer credit](rfc/n2t-protocol.typ#L919) starts at one per attachment. A replay occupies a slot through tiles and commit. The [GUI](../gui/main.c#L623) queues a cumulative ACK granting two before presentation. Zero pauses new commits. The [server](../server/n2t_server.c#L1231) caps outstanding sequences at 64 and marks blocked views dirty for a subsequent snapshot. Its [ACK interval](../server/n2t_server.c#L1308) uses client drain state and can include multiple surfaces. Trace individual reservations through ACK receipt instead.
* The [replay loop](../server/n2t_server.c#L997) budgets raw work even when compression succeeds. The [quarter budget](../server/n2t_server.c#L726) applies to spectators with both remote replay and Zstd. The 1 MiB high-water check limits admission. At 20 Mbit/s, 1 MiB queued ahead would cost 419 ms, a full bridge buffer another 26 ms if distinct. Neither occupancy was measured. Sample oldest waiting age and bytes at producer, encoder, server outbox, bridge, SSH, socket and decoder. Separate bytes already in flight and avoid counting the same bytes twice.

## Reproduce the offline control

Use a private working directory, Python 3, FFmpeg with ffprobe, OpenSSH client, keygen and an account usable by local sshd. The [driver](../tools/bench/game-transport.py) follows the [visible benchmark](../tools/bench/native/visible.cpp#L82) with disposable keys, pinned host, forced sender, no agent, PAM, forwarding, TTY or listener. It relaxes StrictModes only inside that private inetd fixture. Each launch creates fresh pipes. Use an existing trace to skip GPU work.

```sh
bench="$PWD/tools/bench/game-transport.py"
work=$(mktemp -d)
cd "$work" || exit 1
# Optional trace generation on a reserved offscreen NVENC device
flock "${D:?set private coordination directory}/gpu.lock" timeout 60 ffmpeg -nostdin -v warning -xerror -cpucount 2 -threads 2 \
  -chroma_sample_location left -f lavfi -i testsrc2=size=1920x1080:rate=60:duration=3 \
  -vf format=nv12 -c:v h264_nvenc -gpu 0 -preset p4 -tune ull -rc cbr -rc-lookahead 0 \
  -zerolatency 1 -delay 0 -profile:v high -g 60 -bf 0 -b:v 12M -maxrate 12M \
  -bufsize 400k -f h264 frames180.h264
for i in 1 2 3; do
  timeout 50 python3 "$bench" frames180.h264 > "run-$i.jsonl" || exit 1
done
```

Set `D` to the private coordination directory for the lock. A CPU-only alternative replaces everything from `-vf` onward with `-c:v libx264 -threads 2 -preset veryfast -tune zerolatency -g 60 -sc_threshold 0 -b:v 12M -maxrate 12M -bufsize 400k -f h264 frames180.h264`. Compare identical bytes within a trial. The codec worker supplied the NVENC trace used here. All 180 sizes matched its independent CSV. FFmpeg n9.1, OpenSSH 10.6p2, 4,506,727 encoded bytes, SHA-256 `48acd87251835b2703d2c2a403a22e875336af6ff9977873932ad20470e628ee`. Regeneration can vary.

### Measured on private pipes

The sender schedules frame i at i/60 seconds after startup, sends a 16-byte timestamp prefix and the exact access unit, then reuses that slot only after receiving its 8-byte receipt timestamp and reaching that timestamp plus the specified delay. Both processes use the same monotonic clock. The delay emulates a credit constraint alone. The fixed window applies from frame zero. No n2t framing, coalescing, decode, TCP, bandwidth shaping or playout. Byte mismatch fails the run. OpenSSH can log a proxy child hangup on teardown even after successful transfer and zero client exit.

JSONL begins with the hash and sizes. Each case records start time and pairs of send start and complete receipt in ms from that origin. Age includes waiting since nominal release. Round age to the nearest nanosecond for the inclusive deadline check. The **40 ms receipt target** is a proposed diagnostic budget, allowing roughly 10 ms beyond an average 25 kB frame on the modeled link below. Keep late frames in the denominator. The benchmark drains all frames to expose debt. A live n2t dirty snapshot can skip intermediate states.

Ranges across three fixed-order runs, nearest-rank p95 per run. Some runs overlapped a CPU-trace replay. Treat differences below a few ms cautiously.

| SSH pipe case | Within 40 ms / 180 | p95 age, ms | Longest receipt gap, ms |
|---|---:|---:|---:|
| Two slots, no added delay | 180 | 1.66–2.03 | 17.30–17.74 |
| Two slots, 50 ms | 6 | 1532.95–1542.12 | 34.99–38.32 |
| Four slots, 50 ms | 180 | 1.87–1.99 | 17.61–17.95 |
| Four slots, 50 ms, reader sleeps 250 ms before frame 60 | 133–134 | 184.33–185.51 | 250.29–250.71 |
| Concurrent independent SSH timestamp records, four slots, 50 ms | 180 | 0.94–1.06 | 17.08–18.39 |

The two concurrent senders started within 0.21 ms. Each media prefix doubles as an in-band timing marker, read with the frame. The independent stream carries just the prefixes and has a dedicated reader. This demonstrates isolation from a stopped application reader. It cannot separate the effects of scheduling, smaller records and distinct connections. Test a separate reader on the same connection before adding a second network path.

### Calculated link sensitivity on the same sizes

For each frame start serialization at the latest of nominal release, link free and slot free. Add bytes / 2500 ms at 20 Mbit/s, then 20 ms propagation. Ordered release waits for every earlier arrival. Credit returns 20 ms later. This ideal payload-only model omits overhead, competing flows, congestion response, processing and ACK serialization. With mean credit cycle C seconds, W slots sustain at most W/C fps. A 50 ms cycle needs three slots at 60 fps with no slack.

| Slots | Within 40 ms / 180 | p95 age, ms | Max gap, ms |
|---:|---:|---:|---:|
| 1 | 1 | 5699.35 | 52.26 |
| 2 | 2 | 1447.35 | 41.72 |
| 3 | 180 | 37.85 | 24.28 |
| 4 or 6 | 180 | 30.32 | 18.86 |
| 6, one ordered hold | 178 | 30.39 | 56.10 |

Delay completion of zero-based frame 75 by exactly 40 ms as a sensitivity test. Both reliable media options release frames 75–77 together at 1319.95 ms. A downstream control record immediately after 75 on that stream also waits. On an independent connection its ordering constraint disappears, though bottleneck contention remains.

With unordered delivery and identical repair time, 76 and 77 could instead complete at 1296.52 and 1313.32 ms. Only 75 misses receipt, so 179/180 arrive on time. **Decode dependencies can erase the gain.** With no repair and a strict chain through frame 119, losing 75 makes 45 pictures unusable until the next independent refresh at 120, leaving 135/180. These are counterfactuals using clean arrival times. Neither is measured WebRTC or QUIC behavior. Verify reference maps, decoder output and recovery. A flat p95 can hide the entire stall.

## Comparison to run on authorized test hosts

Keep SSH for session, focus, lease, reliable ordered input transitions and fallback. Bind any optional path to the authenticated viewer, permitted pixels, geometry, generation and expiry. Reject stale traffic, stop presenting revoked content immediately and never assume direct access around a jump host. Preserve a complete authorized lossless base even on pause.

| Path for identical encoded units | Control to include | Failure to distinguish |
|---|---|---|
| One SSH connection | Interleave small downstream markers at message boundaries. Compare another channel on the same master. | A channel window or blocked reader versus TCP recovery affecting all channels. Finish partial writes or reset. |
| Separate reliable media | Second SSH transport with multiplexing disabled, verify two underlying connections. Keep aggregate capacity fixed. | Does control recover while ordered video still freezes? Two competing congestion controllers can take excess share. |
| WebRTC media | Feed the same H.264 units to [RTP fragmentation](https://www.rfc-editor.org/rfc/rfc6184.html#section-5.8) and verify reconstructed NAL content. Log pacing, jitter buffer, [negotiated NACK and retransmission](https://www.rfc-editor.org/rfc/rfc8834.html#section-6.1), refresh requests and actual congestion feedback. | Separate direct ICE, [TURN and TCP relay](https://www.rfc-editor.org/rfc/rfc8835.html#section-3.4) cases. A relay or playout delay can dominate. Exclude forced re-encoding from fixed-trace comparisons. |
| QUIC DATAGRAM | Negotiate [RFC 9221](https://www.rfc-editor.org/rfc/rfc9221.html#section-5), fragment within path limits in the application, cap reassembly bytes and expiry per viewer, report missing fragments and decoder capacity. | No automatic repair or explicit datagram flow control. Streams and datagrams share connection congestion control. A transport ACK cannot grant decoder credit. |

1. Replay the exact hash at nominal release times. Equalize total directional wire budgets including headers, encryption, control, repair and redundancy. Record packet counts and competing flow goodput. Run clean LAN and 40 ms / 20 Mbit/s first, then vary RTT 5–80 ms, capacity 10–100 Mbit/s, jitter, reverse load, isolated 1% and 3% loss, seeded bursts, UDP blockage and relay. Replay the same time-based impairment schedule, since packet boundaries differ. Repeat with live adaptation separately.
2. Record credit waits, per-stage queue age, first and last packet, complete receipt, usable decode, display and matched input on the viewer clock. Track loss and transit trends using [arrival feedback](https://www.rfc-editor.org/rfc/rfc8888.html#section-2) where available. Pace under the transport congestion controller. During live adaptation, if the oldest admitted frame waits to be sent for more than one refresh for three consecutive frames, cut offered rate and keep one replaceable pre-encode source. Never discard arbitrary references. Repair if detection, round trip and decode fit, or if restoring a reference saves subsequent pictures. Otherwise request an independent refresh. Charge all repair to the budget.
3. Run the full fixed-trace sweep at windows 1, 2, 3, 4 and 6. Choose the smallest window with at least 99% on-time receipts and p95 queueing after admission of at most one refresh, if any. Report pre-admission credit wait separately. A long wait at one slot can fall sharply at three. Test stalled reads, withheld ACKs and slow decode separately for 250 ms and 2 s on writer and spectator. Keep the input schedule running. Count late, missing, duplicate and corrupt frames separately. Include freezes through trial end in time-weighted age, record last good to first fresh frame and flag unrecovered runs as censored failures. Check paused reconnect, resize, revocation and UDP-to-SSH fallback. Never replay old input.
4. Follow the [paired comparison protocol](research.md#research-proposals-for-n2t-after-m7) with 30 alternating pairs per finalist and profile. Compare with the active-player marker benchmark and validate optical response separately. Separate cold and warm SSH. Report p50/p95/p99, worst gap, missed actions, distinct on-time fps, quality, bytes and CPU per viewer. Bootstrap paired differences by run.

**Proposed promotion thresholds.** Reject incorrect pixels, lost authorized input, stale generations, broken fallback or a spectator blocking the writer. Require matched quality, no more than 1 percentage point loss in on-time displayed frames and no more than 5 ms regression in p95 matched response for player and terminal controls. Require at least one refresh (16.7 ms) lower p95 matched response or 5 percentage points more on-time displayed frames on a target profile, with the paired 95% interval clearing the gain threshold. Prefer SSH when inconclusive. Try separate reliable delivery first for control stalls, WebRTC for loss-driven media stalls and native QUIC when explicit expiry or recovery scheduling still matters.
