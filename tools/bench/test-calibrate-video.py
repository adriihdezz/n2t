from contextlib import redirect_stdout, redirect_stderr
from io import StringIO
from pathlib import Path
from subprocess import CompletedProcess
from unittest.mock import patch
import runpy

driver = runpy.run_path(str(Path(__file__).with_name("calibrate-video.py")))
choose, sample = driver["choose"], driver["sample"]
runs = {"NVIDIA": [(11, 6)] * 3, "VAAPI": [(10, 5)] * 3,
        "software": [(10, 4), (90, 80), (9, 3)]}
assert choose(runs, "NVIDIA") == ("NVIDIA", (11, 6))
assert choose(runs, None) == ("VAAPI", (10, 5))
runs["NVIDIA"] = [(11.001, 1)] * 3
runs["VAAPI"].pop()
assert choose(runs, "VAAPI") == ("software", (10, 4))
assert choose(runs, "NVIDIA") == ("software", (10, 4))

log = """renderer=opengl formats=3 output=IYUV
frame=0 decoder=software previous=auto
pan pixels=ok sampled RGB PSNR 17.95 dB
decode YUV packing ms p50 0.500 p95 0.600
decode ms p50 2.500 p95 3.000 jobs NVIDIA 0 VAAPI 0 software 120
upload ms p50 1.000 p95 1.500 jobs NVIDIA 0 VAAPI 0 software 120
present ms p50 1.000 p95 1.500 jobs NVIDIA 0 VAAPI 0 software 120
pipeline ms p50 4.500 p95 6.000 jobs NVIDIA 0 VAAPI 0 software 120
"""
assert sample(log, "auto") == ("software", ("opengl", "3"), "IYUV", (6, 4.5))
assert sample(log.replace("IYUV", "NV12"), "software")[2] == "NV12"
rgba = log.replace("IYUV", "RGBA").replace("YUV packing", "RGBA conversion")
assert sample(rgba.replace("0.500 p95 0.600", "2.500 p95 3.000"), "auto")[2] == "RGBA"
for name, data in [("software", log.replace("0.600", "3.001")),
                   ("software", rgba.replace("0.600", "3.001")),
                   ("software", log.replace("0.500 p95 0.600", "2.501 p95 2.900")),
                   ("VAAPI", log), ("software", log + "frame=1 decoder=VAAPI previous=software"),
                   ("software", log.replace("120", "119")), ("software", log.replace("6.000", "0.000")),
                   ("software", log.replace("formats=3", "formats=1")), ("software", log.replace("IYUV", "RGBA")),
                   ("software", log.replace("pan pixels=ok", "")), ("software", log.replace("upload ms", "")),
                   ("software", log.replace("3.000", "7.000")), ("software", log.replace("1.500", "nan")),
                   ("software", log.replace("0.600", "0.001")), ("software", log + log.splitlines()[-1])]:
    try:
        sample(data, name)
    except ValueError:
        continue
    raise AssertionError(data)

# Only software can pass these strict runs. One changed path must suppress the export.
for change in (("opengl", "other"), ("IYUV", "NV12")):
    def replay(args, **kwargs):
        assert args[1:] == ["render", "pan"]
        assert "N2T_VIDEO_DECODER" not in kwargs["env"]
        return CompletedProcess(args, 0, log.replace(*change) if run.call_count == 4 else log)

    output = StringIO()
    with patch("subprocess.run", side_effect=replay) as run, redirect_stdout(output), redirect_stderr(StringIO()):
        try:
            driver["calibrate"](Path("."), "pan")
        except SystemExit as error:
            assert "No decoder" in str(error)
        else:
            raise AssertionError("unstable path accepted")
    assert run.call_count == 10 and "export " not in output.getvalue()
