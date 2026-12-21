#!/usr/bin/env python3
"""Sample two Linux endurance services from outside their cgroups."""
import errno
import json
from pathlib import Path
import subprocess
import sys
import time


def cgroup_error(error):
    # Only the independent service exit timestamp can confirm teardown.
    if error.errno in (errno.ENOENT, errno.ENODEV):
        return {"cgroup_errno": error.errno}
    return {"error": str(error)}


def read_events(fd):
    try:
        fd.seek(0)
        events = dict(line.split() for line in fd.read().splitlines())
    except OSError as error:
        return cgroup_error(error)
    except ValueError as error:
        return {"error": str(error)}
    if any(events.get(k) not in ("0", "1") for k in ("populated", "frozen")):
        return {"error": "incomplete cgroup.events"}
    return {"cgroup": events}


def sample(group, work, name):
    result = {"mono": time.monotonic(), "boot": time.clock_gettime(time.CLOCK_BOOTTIME),
              "job": name, "processes": {}}
    try:
        with (group / "cgroup.events").open() as fd:
            events = read_events(fd)
        if "cgroup" not in events:
            return result | events
        result["frozen"] = events["cgroup"]["frozen"] == "1"
        pids = (group / "cgroup.procs").read_text().split()
    except OSError as error:
        return result | cgroup_error(error)
    try:
        for pid in pids:
            proc = Path("/proc") / pid
            try:
                status = dict(line.split(":", 1) for line in
                              (proc / "status").read_text().splitlines())
                result["processes"][pid] = [
                    status["Name"].strip(), status["State"].split()[0],
                    int(status.get("VmRSS", "0").split()[0]), len(list((proc / "fd").iterdir()))]
            except (ProcessLookupError, FileNotFoundError):
                continue
        if name == "terminal":
            edits = (work / "app.log").read_text().splitlines()
            result.update(edit=edits[-1], entries=len(edits))
        else:
            frames = (work / "viewer").read_text().splitlines()
            result.update(frames=len(frames), last=frames[-1], hold=(work / "hold").exists(),
                          captures=(work / "captured").stat().st_size)
    except (OSError, IndexError) as error:
        result["error"] = str(error)
    return result


if __name__ == "__main__":
    directory = Path(sys.argv[2]) if len(sys.argv) > 2 else Path("build/endurance")
    jobs = {}
    for name in ("terminal", "gpu"):
        unit = sys.argv[1] + "-" + name
        group = subprocess.check_output(
            ["systemctl", "--user", "show", "-p", "ControlGroup", "--value", unit],
            text=True).strip()
        if not group.startswith("/") or group == "/":
            sys.exit(f"Missing cgroup for {unit}")
        with (directory / f"{name}.log").open() as log:
            work = Path(log.readline().strip().removeprefix("work="))
        jobs[name] = Path("/sys/fs/cgroup" + group), work

    while jobs:
        for name, (group, work) in list(jobs.items()):
            row = sample(group, work, name)
            print(json.dumps(row), flush=True)
            if "cgroup_errno" in row:
                del jobs[name]
        if jobs:
            time.sleep(10)
