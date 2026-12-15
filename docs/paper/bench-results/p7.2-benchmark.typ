#set page(paper: "a4", flipped: true, margin: 15mm)
#set text(size: 9pt)
= n2t P7.2 benchmark
3 runs per case with 30 measured actions and 6 warm-up actions per run. Viewport 640 × 432. Emulated RTT 40 ms and rate 20 Mbit/s per direction.

Latency spans SDK input submission to a complete headless RGBA frame. CPU and sampled RSS cover server, viewer, producer and any framebuffer adapter. WAN bytes count forwarded stream payload including n2t framing, excluding TCP/IP headers.

#table(columns: 9, align: (left, left, left, right, right, right, right, right, right),
  table.header([Workload], [Link], [Mode], [p50 ms], [p95 ms], [CPU ms/action], [Peak RSS MiB], [To server B/action], [From server B/action]),
  [terminal], [local], [draw], [12.683], [30.794], [17.33], [26.94], [—], [—],
  [terminal], [local], [framebuffer], [35.298], [43.286], [32.67], [39.86], [—], [—],
  [terminal], [wan], [draw], [83.215], [87.891], [37.33], [26.95], [43], [28613],
  [terminal], [wan], [framebuffer], [503.756], [526.239], [53.00], [39.25], [43], [1106016],
  [nvim], [local], [draw], [16.493], [24.217], [21.00], [25.37], [—], [—],
  [nvim], [local], [framebuffer], [26.582], [34.366], [38.67], [38.83], [—], [—],
  [nvim], [wan], [draw], [74.806], [80.326], [29.00], [26.34], [43], [29268],
  [nvim], [wan], [framebuffer], [512.306], [520.567], [61.67], [38.72], [43], [1106016],
  [raster], [local], [dirty-raw], [4.210], [6.049], [14.00], [20.34], [—], [—],
  [raster], [local], [shm], [4.647], [6.177], [14.67], [18.51], [—], [—],
  [raster], [wan], [dirty-zstd], [48.477], [51.712], [15.00], [19.36], [1001], [19],
  [raster], [wan], [full-zstd], [97.027], [102.830], [34.67], [20.84], [67471], [19],
)

Latency percentiles pool action samples across runs. CPU is the median run value. RSS is the largest sampled process-tree sum. Stream bytes are the mean per action.

Text cases place the viewer across the link. Raster cases place the producer across the link because the server sends full raw raster replays to viewers. Per-action samples, run totals, per-role CPU and RSS, and environment metadata are recorded in the accompanying JSON.
