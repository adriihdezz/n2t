# Linux endurance results, 21 December 2026

Both workloads met the eight-hour target on `169ffcb` using the
[isolated endurance procedure](endurance.md). All application checks passed.
The terminal service failed during cleanup after its PASS. No additional rounds
or reconnects were run. The feature freeze remains in place.

| Workload | CET start to pre-recovery stamp | Active seconds | Completed |
| --- | --- | ---: | ---: |
| Xvfb direct terminal | 11:16:39–19:19:19 | 28,960.148 | 1,000/1,000 reconnects |
| Intel i915 offscreen, 1920 × 1080 | 11:16:24–19:17:19 | 28,854.951 | 96/96 rounds |

Times are differences between harness monotonic stamps, including setup,
scheduled dwells and loop overhead. Each workload alone scheduled 28,800 seconds
of dwell (1,000 × 28.8 s or 96 × 300 s). The final spectator and fault checks,
cleanup, earlier abandoned runs and failed Neovim launch are excluded.
No external pause was recorded. The boot-minus-monotonic change was below
1 ms in both sample streams. No cgroup was sampled frozen. The only stopped
process sampled during endurance was the intentionally stopped terminal reader.

## Terminal

Every reconnect delivered one immediate Return press and release. The application
log contained exactly 0 through 1,000 in order. Neovim checked its PID, modified
flag and unsaved line on each update. All 1,000 writer pixels matched. Six steps
had two X11 focus-out/in pairs, each still producing one edit. The longest
interval between sampled edit changes was 30.09 s.

The same read-only viewer was stopped in all 2,885 samples. After the last
writer exited, the original spectator window showed the final expected pixel
(`#58ff00`) within the 90 ms between harness stamps. This checks one pixel.
Its color repeats every 256 edits, so it cannot uniquely identify the spectator's
buffer revision.

**Cleanup failure.** The harness printed PASS, then its exit trap tried to remove
the read-only Neovim AppImage mount under the private temporary directory.
The FUSE endpoint disconnected and the service exited with status 1. After
confirming the test processes were gone, the disconnected mount was unmounted
and the remaining test files removed. The application log and service output
were preserved privately. A clean terminal service exit remains unverified.

## Intel frame progression and recovery

The viewer recorded 14 initial changing markers, then 96 gaps of 300.090–300.732 s
matching the scheduled holds. Each resume delivered 16–26 changes before the
next pause, reaching 2,066 changes at the final paused image. The largest other
gap was 29.75 ms. The GPU link stayed at one activation and all endurance samples
showed zero bridge captures.

The round log reached 2,062 changes at the last completion check. Each round
added 13–22 by that check, above the required 12. Rendering continued until
the hold took effect. In 47 rounds the separate last-line read was one entry
ahead of the line count. The preserved viewer stream confirmed every pair and
the four final changes before the paused image.

The joining spectator received no frame during the one-second bridge stop.
After an injected read failure its first marker matched the paused viewer
(blue 20, red 0). It recorded 14 changes including that first image. Injected
texture allocation, import and release failures each produced raster motion
and GPU reactivation. The pending callback fired exactly once after resume.
Including these checks, the harness logged four activations and 119 bridge
capture calls. No unexpected playback or reconnect regression was observed.

## Resources and coverage

The [sampler](../tools/bench/endurance-monitor.py) recorded 2,885 terminal and
2,873 GPU observations before the recovery checks. Sampling began 90 and 105 s
after launch respectively and ended within 8 s of each pre-recovery stamp.
The largest sample gap was 10.042 s. There were no in-run sampling errors.
Each service produced one missing-cgroup record after exit. The table excludes
teardown and the separate GPU fault phase. Each row follows one persistent PID.

| Process | RSS first → last (KiB) | RSS range (KiB) | Change (KiB) | Open descriptors |
| --- | ---: | ---: | ---: | ---: |
| Terminal server | 3,548 → 3,396 | 3,272–3,560 | −152 | 13–14 |
| Terminal plugin | 5,788 → 4,440 | 4,100–5,792 | −1,348 | 10 |
| Stopped reader | 20,668 → 11,956 | 11,956–20,684 | −8,712 | 14 |
| Neovim UI | 9,600 → 4,512 | 4,512–9,648 | −5,088 | 22 |
| Neovim editor | 12,028 → 8,924 | 6,496–13,716 | −3,104 | 16 |
| Neovim AppImage helper | 15,636 → 10,264 | 9,780–15,672 | −5,372 | 6 |
| Xvfb | 37,052 → 30,432 | 29,272–37,392 | −6,620 | 9–12 |
| GPU server | 11,484 → 3,124 | 3,124–11,484 | −8,360 | 14 |
| Wayland bridge | 52,164 → 41,572 | 41,572–55,984 | −10,592 | 39 → 36 |
| GPU viewer | 71,344 → 51,444 | 51,444–73,284 | −19,900 | 17 |
| Marker app | 71,624 → 56,372 | 56,372–71,652 | −15,252 | 14 |

No sustained descriptor growth appeared. The bridge settled at 36 after the
first hold. Across 997 sampled replacement writer PIDs, median RSS was 19,144
and 19,176 KiB in the first and last 300 observations respectively. Writers
had 9–14 descriptors, usually 14.

Bridge and viewer RSS rose by 3,820 and 1,940 KiB early, plateaued for hours
and later fell. The editor grew to 13,716 KiB and rose again from 6,496 to
8,924 KiB as edits accumulated. At 19:12 the bridge and viewer reported
14,264 and 21,728 KiB in swap. Falling RSS cannot establish leak freedom.
The single recovery-phase sample caught the GPU server at 19,448 KiB and the
bridge at 63,100 KiB. The run ended before any subsequent trend could be measured.

Sampling can miss brief stops and peaks. These tests cover direct Xvfb viewers
and repeated Intel idle/resume with two marker pixels. Continuous rendering,
full-image integrity, managed switching, physical presentation, other GPUs
and GPU memory use remain outside this run.
