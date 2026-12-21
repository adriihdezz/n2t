# Remote game raster baseline

Run the [driver](../tools/bench/remote-game.py) with the [SDL scene and probe](../tools/bench/remote-game.c) to measure an **active writer**. Machine A runs the synthetic game under n2t-wl and the server. Machine B runs n2t-gui and injects keys. The SSH arm uses the ordinary n2t SSH transport and bridge. No spectator, codec, desktop capture or production patch is involved.

## Reproduce

Use a Linux checkout at the same revision on each machine, with the normal n2t build dependencies, dynamically linked SDL3, Mesa software GLES, Python 3, pkg-config, cc and OpenSSH. Run as an ordinary user. From the repository root, with a short absolute private TMPDIR on an executable filesystem, build the binaries and run the controls. Pass a prebuilt Ghostty prefix to make if needed. The driver also accepts `--build PATH`.

```sh
make -j2 build/n2t build/n2t-server build/n2t-wl build/n2t-gui
python3 tools/bench/remote-game.py check
python3 tools/bench/remote-game.py local >local.json
python3 tools/bench/remote-game.py loopback >loopback.json
```

Local uses Unix with shared memory available. Loopback uses fresh keys and an unprivileged sshd in inetd mode via ProxyCommand, following [visible.cpp](../tools/bench/native/visible.cpp). It opens no listener and uses no TCP link. Both arms use a private runtime directory and server socket, offscreen GUI, software GLES requested with two llvmpipe threads, and GPU link disabled.

On **A**, start a fresh private game for each two-host run.

```sh
python3 tools/bench/remote-game.py host
```

Copy the printed absolute directory to B. The host waits up to 180 seconds. Stop it with Ctrl-C after the viewer finishes. Use only a trusted benchmark account and directory. On **B**, use a dedicated SSH config with alias `game-a`, HostName, User, absolute IdentityFile and UserKnownHostsFile with a previously verified host key. The wrapper disables connection sharing, forwarding and host key updates. Authentication must work in batch mode without an agent. Replace the sample path with A's output.

```sh
python3 tools/bench/remote-game.py viewer --host game-a \
  --config /private/bench/ssh.conf --remote /tmp/tmp01234567 >viewer.json
```

The viewer connects to `ssh://game-a//tmp/tmp01234567/cli bridge --socket /tmp/tmp01234567/sock`. The temporary cli symlink selects A's built n2t. B needs only the GUI build and probe dependencies. Keep stderr, exit status, JSON, revision, host specs, load, SSH configuration without secrets and path conditions per trial. Use fresh output filenames. A missing marker, a full interval of injection lag, viewer failure or timeout fails the trial. Setup failures can exit before JSON is available. The viewer watchdog is 25 seconds.

## Reading the JSON

The 1920 × 1080 scene pans 13 pixels per scheduled tick across a deterministic texture, with a 60 Hz target and skipped overdue ticks. The [GPU marker technique](../tools/bench/native/gpu-marker.c) samples two complementary RGB patches just before SDL presentation. Green and blue encode the scheduled tick. Red identifies the last key sampled by the game. Invalid complementary pixels after startup or decreasing IDs fail the probe. Two synchronous reads can stall rendering. They check only the markers.

* `raw.frame` rows contain viewer nanoseconds, distinct tick ID and input ID. Skipped IDs combine producer skips and downstream losses. Repeated presents do not count.
* `raw.key` rows contain viewer nanoseconds immediately before SDL injection, unique ID (A through T, 1–20) and scheduled nanoseconds. An independent thread starts one second after the first valid frame and injects every 250 ms, aligned to 15 nominal ticks. The fixed phase can bias latency. Repeat with other phases before drawing conclusions.
* `summary.response_ms` uses the first matching ID within one second of its scheduled key, including a drain interval. Both timestamps use the viewer SDL clock. An unrelated present cannot satisfy the key. A superseded response may never become visible even when the game received the key. Inspect `missed` alongside nearest-rank p50, p95, p99 and p100 of matches. With 20 inputs p99 is the maximum.
* `raw.bytes` gives two snapshots of viewer nanoseconds and cumulative successful readv and writev bytes around the five-second input window. SSH `down_mbps` and `up_mbps` estimate plaintext rates from **all GUI descriptors**. The SSH pipes use these calls in [n2t_transport.c](../libn2t/n2t_transport.c). Other I/O may contribute. This excludes encryption overhead and misses shared memory, so Unix rates are null.
* `distinct` and `fps` count changes in the half-open interval between snapshots. `gap_ms` uses consecutive changes inside it. `longest_hold_ms` also includes either edge of the window, counting the full window during a complete freeze. Neither measure establishes image age or on-time delivery.

## Single-machine smoke evidence

21 December 2026, bd12b7e production binaries, Core i5-12450H, SDL 3.4.22 and OpenSSH 10.6p2. Two Unix/inetd pairs and two runs of separate host and viewer commands using a private pipe sshd on the **same machine**. The latter allowed the viewer's explicit remote command instead of forcing the bridge. All six used the same scene. During development the initial framebuffer setup failed and uncleared SDL event fields caused first-key rejection on both paths. The table starts after those fixes.

| Trial | Matched | Distinct fps | Gap p95 / max ms | Matched response p50 / p95 / p99 ms | Down / up Mbit/s |
| --- | ---: | ---: | ---: | ---: | ---: |
| Unix 1 | 20/20 | 14.4 | 101.2 / 110.9 | 173.7 / 214.8 / 228.8 | — |
| SSH 1 | 20/20 | 7.4 | 172.3 / 184.7 | 389.8 / 503.5 / 507.8 | 413.24 / 0.003 |
| Unix 2 | 20/20 | 14.0 | 100.8 / 106.4 | 175.1 / 208.6 / 215.0 | — |
| SSH 2 | 20/20 | 7.6 | 173.7 / 175.6 | 362.1 / 582.8 / 595.8 | 428.48 / 0.003 |
| Split 1, failed | 19/20 | 6.8 | 178.2 / 183.9 | 393.8 / 549.8 / 549.8 | 387.51 / 0.003 |
| Split 2 | 20/20 | 7.2 | 178.0 / 182.5 | 417.5 / 535.4 / 539.4 | 405.65 / 0.003 |

Split 1 skipped marker 5. Retain the failure even though the GUI exited normally. These short software runs share CPU and memory bandwidth and differ in replay representation between Unix and SSH. They cannot isolate SSH overhead, predict LAN performance, or measure physical input, scanout or panel delay. Before ranking changes, run the [paired comparison protocol](research.md#research-proposals-for-n2t-after-m7) on two hosts and verify physical response separately.
