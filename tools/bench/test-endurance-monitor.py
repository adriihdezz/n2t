"""Run with python3 tools/bench/test-endurance-monitor.py."""
import errno
import runpy
import tempfile
from pathlib import Path
from unittest.mock import Mock

monitor = runpy.run_path(str(Path(__file__).with_name("endurance-monitor.py")))
sample = monitor["sample"]
with tempfile.TemporaryDirectory() as tmp:
    group = Path(tmp)
    events = group / "cgroup.events"
    procs = group / "cgroup.procs"
    events.write_text("populated 1\nfrozen 0\n")
    procs.write_text("")
    assert "error" in sample(group, group, "terminal")  # missing work file
    (group / "app.log").write_text("0\n1\n")
    assert sample(group, group, "terminal")["edit"] == "1"
    events.write_text("")
    assert "error" in sample(group, group, "terminal")
    events.write_text("populated 1\nfrozen 1\n")
    assert sample(group, group, "terminal")["frozen"]
    procs.unlink()
    assert sample(group, group, "terminal")["cgroup_errno"] == errno.ENOENT
    events.unlink()
    assert sample(group, group, "gpu")["cgroup_errno"] == errno.ENOENT

for operation in ("seek", "read"):
    fd = Mock()
    getattr(fd, operation).side_effect = OSError(errno.ENODEV, "removed")
    assert monitor["read_events"](fd) == {"cgroup_errno": errno.ENODEV}
fd = Mock()
fd.seek.side_effect = PermissionError(errno.EACCES, "denied")
assert "error" in monitor["read_events"](fd)

with tempfile.TemporaryDirectory() as tmp:
    group = Path(tmp)
    (group / "cgroup.events").write_text("populated 1\nfrozen 0\n")
    (group / "cgroup.procs").write_text("")
    (group / "viewer").write_text("frame 1 4 0\n")
    (group / "captured").touch()
    (group / "hold").touch()
    row = sample(group, group, "gpu")
    assert row["hold"] and row["frames"] == 1 and row["captures"] == 0
