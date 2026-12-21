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

## Two-machine LAN baseline

On 21 December 2026, the viewer matched **50 of 60 inputs** within the deadline across three untraced runs. Among those 50 matches, pooled response was **580.1 ms p50 and 693.9 ms p95**. The 1080p60 scene delivered 3.2–4.4 distinct fps. Every trial failed the all-inputs criterion despite normal GUI exits. The [raw results](paper/bench-results/remote-game-lan.json) include both game traces, comparison reports, loads, stderr and exit codes.

Both machines built `a617240` with the working-tree benchmark driver identified by hash in the results. Debian 13.8 hosted the game on a Ryzen 5 3600 with SDL 3.2.10 and gigabit Ethernet. The Arch Linux viewer used a Core i5-12450H, SDL 3.4.22 and Wi-Fi. Ten pings before the trials ranged from 3.1 to 57.1 ms. Each run opened a fresh SSH connection. Mesa warned about forcing software rendering. A separate viewer probe logged OpenGL ES 2 and llvmpipe on its first valid frame.

| Trial | Matched | Distinct fps | Longest hold ms | Matched response p50 / p95 ms | Down Mbit/s | Missed IDs |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| Baseline 1 | 18/20 | 4.0 | 516.1 | 601.3 / 737.1 | 224.8 | 1, 19 |
| Baseline 2 | 13/20 | 3.2 | 1416.7 | 580.1 / 644.4 | 182.3 | 14–20 |
| Baseline 3 | 19/20 | 4.4 | 310.9 | 563.0 / 649.9 | 242.6 | 14 |
| Game trace 1 | 18/20 | 4.2 | 285.8 | 460.1 / 739.7 | 238.0 | 7, 14 |
| Game trace 2 | 18/20 | 4.0 | 425.0 | 555.5 / 807.4 | 231.9 | 1, 18 |
| Renderer check | 19/20 | 4.4 | 306.5 | 514.1 / 681.0 | 247.1 | 17 |

Baseline 2 had the lowest p95 and the most misses. A 2.11 s gap crossed the end of the measurement window. Markers 14 and 15 appeared about 2.4 s after injection, beyond the one-second deadline. The probe never sampled 16–20.

In the two traced runs, the game polled all 40 keys in order and updated the surface for every marker. Within the first and last sampled ticks of each input window, the game recorded 201 and 164 successful surface updates. The viewer sampled 21 and 20 of them. Every sampled tick agreed with the game. All four missed markers had 8–17 successful updates each and zero viewer samples. The traces locate those misses after the game produced the responses. They cannot distinguish bridge, server, transport or viewer delays. Timing ends before presentation.

## H.264 over SSH prototype

On 21 December 2026, a standalone [video probe](../tools/bench/game-video.c) ran on the same wired Debian host and Wi-Fi laptop. It shares the [pan](../tools/bench/game-scene.h), input schedule and summary calculations with the raster benchmark. **59 of 60 responses matched**, with pooled p50 of **42.5 ms** and p95 of **70.5 ms** across the three VA-API trials. The [raw results](paper/bench-results/game-video-lan.json) retain the failed trials and development runs.

| Viewer | Matched | Distinct fps | Longest hold ms | Matched p50 / p95 ms | Down Mbit/s |
| --- | ---: | ---: | ---: | ---: | ---: |
| VA-API 1 | 20/20 | 58.0 | 92.0 | 43.9 / 63.8 | 10.48 |
| VA-API 2 | 19/20 | 53.8 | 365.8 | 44.3 / 130.0 | 9.97 |
| VA-API 3 | 20/20 | 59.4 | 66.8 | 33.1 / 52.2 | 10.79 |
| Software | 20/20 | 13.2 | 228.7 | 260.0 / 296.7 | 2.45 |

The host encoded with x264 on the CPU. The GTX 1660 SUPER used Nouveau and the NVENC initialization check failed to load `libcuda.so.1`. The VA-API viewer required hardware frames, downloaded NV12 and uploaded it to an SDL texture. These trials also allowed GPU rendering, so the software row changes two variables. The second trial jumped from tick 246 with input 12 to tick 267 with input 14. The host checks input order, but multiple inputs can precede one sample. The third trial logged an x264 VBV underflow. In a separate 120-frame capture, mean / worst SSIM against the regenerated YUV420P pan was 0.8372 / 0.6426. Image quality still needs evaluation with real content.

The probe sends one-byte synthetic input IDs directly to the scene over SSH and times their first matching rendered pixels before offscreen presentation. This bypasses the n2t input, Wayland, server and GUI paths and excludes physical display delay. Rates count complete compressed records including the eight-byte header before SSH encryption. Each rendered frame returns one credit after presentation. At most three can be outstanding, and the host skips overdue ticks. An earlier unbounded software trial missed every deadline. These short sequential runs cannot isolate the effect of credit.

The marker uses 16 tick bits and five input bits, with complementary rows of 16 × 16 grayscale blocks. The viewer reads the central 8 × 8 green samples per block, rejects low contrast and checks every reconstructed code against the source header. Only rendered pixels supply the measured ID. The first x264 trial with a 200 kbit VBV erased the marker. The reported x264 runs use the superfast preset, zero latency tuning, a 12 Mbit/s target and a 1.2 Mbit VBV.

### n2t-backed SSH results

The [integrated traces](paper/bench-results/game-video-n2t-ssh.json) preserve numeric viewer samples, settings and summaries from the supplied `n2t.json` and `pacing.json` captures with original file hashes. Each batch contains three five-second input windows. Quantiles pool matched responses or within-window gaps. Rates span trials and holds include window edges.

| SSH source | Matched | Distinct fps | Response p50 / p95 ms | Gap p95 ms | Max hold ms | Down Mbit/s |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Standalone bounded1–3 | 59/60 | 53.8–59.4 | 42.5 / 70.5 | 23.2 | 365.8 | 9.97–10.79 |
| n2t | 60/60 | 44.8–49.2 | 112.5 / 141.8 | 30.8 | 228.5 | 8.52–9.44 |
| pacing | 60/60 | 45.8–49.2 | 111.0 / 136.6 | 31.2 | 46.8 | 8.93–9.37 |

All three rows use CPU libx264 and hardware VA-API decode. With `--source n2t`, the [adapter](../tools/bench/game-source.c) injects ordinary n2t keys and reads local SHM replay from the server serving the Wayland SDL game. The probe owns the SSH media records and credits outside the n2t protocol. It still bypasses the production GUI. The standalone archive hashes cover its bounded and software builds only. Of the three standalone source hashes, only `game-scene.h` matches this checkout. Both `game-video.c` and `remote-game.py` have changed. Earlier development runs differed in buffering and marker conversion. The integrated files lack build IDs and a documented intervention. Neither the latency difference nor the shorter worst hold isolates a stage or proves a pacing improvement.

### Run the video probe

Build on both hosts with SDL3 and FFmpeg development packages. Start with a local pipe check. The video mode accepts `--build` for the local binary directory.

```sh
make -j2 build/game-video build/n2t build/n2t-server build/n2t-wl
python3 tools/bench/remote-game.py video
```

### Integrated 1080p60 local control

The command above defaults to a synthetic source. For ten fresh runs through the SDL game, Wayland bridge, n2t server and video adapter, use the Make target above to link the adapter. If a standalone binary already exists, force a rebuild with `make -W tools/bench/game-video.c build/game-video`.

```sh
out=$(mktemp -d /tmp/game-video-local.XXXXXX) || exit 1
echo "$out"
python3 tools/bench/remote-game.py video --source n2t --decoder software --repeat 10 \
  >"$out/trials.json" 2>"$out/trials.log"
```

Use `--decoder vaapi` when a working render device is available. The JSON retains individual traces and pooled results. The local pipe avoids SSH, but the server still needs permission to bind a private Unix socket. On 21 December 2026 the sandbox exposed no `/dev/dri` and denied that bind with `EPERM`. Software decoding could not get past server startup. No inputs or frames were measured. A working local run shares host and viewer resources and excludes Wi-Fi and physical display latency.

### SSH video probe

For SSH, pass the host's absolute **build directory** and the dedicated SSH configuration described above. The driver starts the host automatically. The default combination is `--encoder libx264 --decoder software`. Use `--decoder vaapi` with an accessible render device. The optional `--encoder h264_nvenc` requires a working NVIDIA driver and remains unverified on this pair.

```sh
python3 tools/bench/remote-game.py video --decoder vaapi --host game-a \
  --config /private/bench/ssh.conf --remote /absolute/path/to/build
```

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

## Trace a missing marker

In three fresh same-machine split runs with a private pipe sshd and a traced copy of the scene, the viewer matched 20/20, 20/20 and 19/20 at 7.0, 10.2 and 6.8 distinct fps. In the third run the game polled key 6 at tick 197. `SDL_UpdateWindowSurface` succeeded for marker 6 at ticks 197 and 205 before the game polled key 7 at tick 207. The viewer jumped from tick 192 (5) to 207 (7). **The game received the key and updated the surface, but the viewer never sampled that response.** The trace cannot identify which downstream stage skipped it.

A separate 100 ms stress run matched 12/20 at 6.5 fps. Across all four runs the game polled all 20 keys in order, updated the surface for every marker and agreed with every sampled viewer tick. Both incomplete trials failed despite normal GUI exits. The original Split 1 had no game trace, so the cause of its missing marker 5 remains unknown.

For a one-host control, use fresh files in a private directory. For separate processes, add `--game-trace /private/bench/game.log` to **host** and keep the usual viewer command. Pair files from the same trial after stopping the host. Tracing is optional because line-buffered writes can change timing. The game records event, scheduled tick, marker and game SDL nanoseconds. Join by tick only. The SDL clocks have separate origins.

```sh
python3 tools/bench/remote-game.py loopback --game-trace game.log >viewer.json
```

Run the offline comparison even if the viewer exits 1. It requires viewer JSON with a summary.

```sh
python3 tools/bench/remote-game.py compare --game-trace game.log --viewer-json viewer.json
```

The JSON lists each missed marker’s game poll tick, successful surface ticks and sampled viewer ticks. Empty viewer ticks mean the probe never sampled the marker. A sampled miss arrived after the viewer deadline. The comparison checks both key sequences against 1–20, surface coverage for every marker and every viewer tick against the game surface at that tick. It exits 1 for a failed viewer trial or failed checks, and 2 for unreadable or malformed inputs. A consistent trace cannot turn a failed trial into a pass.

To repeat the stress variant, copy `remote-game.py`, `remote-game.c` and `game-scene.h` into a private directory. In the copy of `inject`, change `due += 250000000` to `due += 100000000` and `i <= 24` to `i <= 30` to retain one second of drain. Run the copied driver with the same build. The input window becomes two seconds. Check injection lag separately against 100 ms because the driver still uses 250 ms.
