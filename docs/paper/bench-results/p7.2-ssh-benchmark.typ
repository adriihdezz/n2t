#set page(paper: "a4", flipped: true, margin: 15mm)
#set text(size: 9pt)
= n2t P7.2 SSH benchmark
3 runs per case with 30 measured actions and 6 warm-up actions per run. Viewport 640 × 432. Emulated RTT 40 ms and rate 20 Mbit/s per direction.

Latency spans SDK input submission to a complete headless RGBA frame. CPU and sampled RSS cover workload processes and both SSH endpoints. WAN bytes count the encrypted OpenSSH stream in both directions between workload boundaries. SSH control traffic can cross a measurement boundary.

#table(columns: 9, align: (left, left, left, right, right, right, right, right, right),
  table.header([Workload], [Link], [Mode], [p50 ms], [p95 ms], [CPU ms/action], [Peak RSS MiB], [To server B/action], [From server B/action]),
  [terminal], [ssh-wan], [draw], [71.075], [91.526], [22.00], [54.90], [128], [28664],
  [terminal], [ssh-wan], [framebuffer], [529.076], [541.570], [124.00], [69.68], [430], [1107264],
  [nvim], [ssh-wan], [draw], [77.227], [87.139], [31.33], [53.96], [130], [29328],
  [nvim], [ssh-wan], [framebuffer], [516.200], [528.489], [110.00], [68.00], [430], [1107271],
  [raster], [ssh-wan], [dirty-zstd], [48.918], [58.218], [11.00], [48.20], [1041], [61],
  [raster], [ssh-wan], [full-zstd], [90.629], [106.016], [32.33], [48.91], [67581], [84],
)

Latency percentiles pool action samples across runs. CPU is the median run value. RSS is the largest sampled process-tree sum. Stream bytes are the mean per action.

Text cases place the viewer across the link. Raster cases place the producer across the link because the server sends full raw raster replays to viewers. Per-action samples, run totals, per-role CPU and RSS, and environment metadata are recorded in the accompanying JSON.
