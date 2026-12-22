"""Run every explicit H.264 route and keep the driver's output per pair."""
import argparse
from itertools import product
import json
from pathlib import Path
import subprocess
import sys
import tempfile

parser = argparse.ArgumentParser(description=__doc__, allow_abbrev=False)
parser.add_argument("--source", choices=("synthetic", "n2t"), default="synthetic")
parser.add_argument("--build", default="build")
parser.add_argument("--host")
parser.add_argument("--config")
parser.add_argument("--remote")
parser.add_argument("--stability-check", action="store_true")
args = parser.parse_args()
driver = Path(__file__).with_name("remote-game.py")
command = [sys.executable, driver, "video", "--source", args.source, "--build", args.build]
ssh = (args.host, args.config, args.remote)
if any(value is not None for value in ssh):
    if not all(ssh):
        parser.error("SSH requires --host, --config and --remote")
    command.extend(["--host", args.host, "--config", args.config, "--remote", args.remote])
if args.stability_check:
    command.extend(["--repeat", "10", "--stability-check"])

out = Path(tempfile.mkdtemp(prefix="video-pairs-"))
print(out, flush=True)
failed = False
for encoder, decoder in product(("h264_nvenc", "h264_vaapi", "libx264"), ("cuda", "vaapi", "software")):
    pair = out / f"{encoder}-{decoder}"
    log = pair.with_suffix(".log")
    with log.open("wb") as errors:
        run = subprocess.run([*command, "--encoder", encoder, "--decoder", decoder],
                             stdout=subprocess.PIPE, stderr=errors)
    pair.with_suffix(".json").write_bytes(run.stdout)
    try:
        result = json.loads(run.stdout)
        complete = result["complete"]
        stable = result["stability"]["passed"] if args.stability_check else "untested"
        trials = result.get("trials", [result])
        if not isinstance(trials, list) or len(trials) != (10 if args.stability_check else 1):
            raise ValueError("unexpected trial count")
        for trial in trials:
            effective = trial["encoder"], trial["decoder"]
            if effective != (encoder, decoder) or "fallback" in trial:
                raise ValueError(f"expected {pair.name}, got {effective} or fallback")
        ok = complete is True and (not args.stability_check or stable is True)
    except (ValueError, KeyError, TypeError) as error:
        complete, stable, ok = False, "unknown", False
        with log.open("a") as errors:
            print(f"Invalid driver output: {error}", file=errors)
    if run.returncode or not ok:
        failed = True
    print(f"{pair.name} complete={complete} stable={stable} exit={run.returncode} log={log}", flush=True)
sys.exit(int(failed))
