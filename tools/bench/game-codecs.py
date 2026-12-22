"""Offscreen 1080p60 H.264 smoke test. See docs/remote-game-streaming.md#historical-h264-batch-tests."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import time

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("encoder", choices=("vaapi", "nvenc"))
parser.add_argument("decoder", choices=("vaapi", "cuda"))
parser.add_argument("--render", default="/dev/dri/renderD128")
parser.add_argument("--vbv", choices=("200k", "400k"), default="200k")
args = parser.parse_args()
source = ["-chroma_sample_location", "left", "-f", "lavfi", "-i", "testsrc2=size=1920x1080:rate=60:duration=2"]
if args.encoder == "vaapi":
    device = ["-vaapi_device", args.render]
    encode = "-vf format=nv12,hwupload -c:v h264_vaapi -rc_mode CBR -async_depth 1"
else:
    device = []
    encode = ("-vf format=nv12 -c:v h264_nvenc -gpu 0 -preset p4 -tune ull "
              "-rc cbr -rc-lookahead 0 -zerolatency 1 -delay 0")


def ffmpeg(*options):
    start = time.monotonic()
    progress = subprocess.check_output([
        "ffmpeg", "-nostdin", "-v", "warning", "-xerror", "-cpucount", "2",
        "-progress", "pipe:1", "-threads", "2", *options
    ], cwd=tmp, text=True, timeout=30)
    elapsed = time.monotonic() - start
    if int(progress.rsplit("frame=", 1)[1].splitlines()[0]) != 120:
        raise ValueError("expected 120 output frames")
    return round(elapsed, 4)


with tempfile.TemporaryDirectory() as tmp:
    stream = Path(tmp) / "probe.h264"
    stats = Path(tmp) / "ssim"
    enc = ffmpeg(*device, *source, *encode.split(), "-profile:v", "high",
                 "-g", "60", "-bf", "0", "-b:v", "12M", "-maxrate", "12M",
                 "-bufsize", args.vbv, "-f", "h264", stream)
    frames = json.loads(subprocess.check_output([
        "ffprobe", "-v", "error", "-threads", "2", "-show_entries",
        "frame=pict_type,pkt_size,key_frame,width,height", "-of", "json", stream
    ], timeout=30))["frames"]
    if len(frames) != 120 or any(f["pict_type"] not in ("I", "P") or
                                 (f["width"], f["height"]) != (1920, 1080) for f in frames):
        raise ValueError("expected 120 full-size I/P pictures")
    decode = ["-hwaccel", args.decoder, "-hwaccel_output_format", args.decoder,
              "-hwaccel_device", args.render if args.decoder == "vaapi" else "0",
              "-i", stream]
    dec = ffmpeg(*decode, "-vf", "hwdownload,format=nv12", "-f", "null", "-")
    ffmpeg(*decode, *source, "-filter_complex",
           "[0:v]hwdownload,format=nv12,format=yuv420p,settb=1/60,setpts=N[v];"
           "[v][1:v]ssim=stats_file=ssim:shortest=1", "-f", "null", "-")
    scores = [float(line.split("All:")[1].split()[0]) for line in stats.read_text().splitlines()]
    if len(scores) != 120 or not all(0.9 <= score <= 1 for score in scores):
        raise ValueError("missing or badly mismatched decoded frames")
    print(json.dumps(dict(encoder=args.encoder, decoder=args.decoder, vbv=args.vbv,
                          encode_s=enc,
                          decode_download_s=dec, bytes=stream.stat().st_size,
                          key_indices=[i for i, f in enumerate(frames) if f["key_frame"]],
                          frame_bytes=[int(f["pkt_size"]) for f in frames], ssim=scores)))
