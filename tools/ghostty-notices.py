"""Print redistribution notices after tools/build-ghostty.sh, given the Zig distribution."""
import hashlib
import io
import json
from pathlib import Path
import subprocess
import sys
import tarfile

ghostty = Path("thirdparty/ghostty")
zig = Path(sys.argv[1])
manifest = json.loads((ghostty / "deps/libghostty-vt-third-party.json").read_text())
licenses = {
    "highway": "LICENSE-BSD3",
    "simdutf": "LICENSE-MIT",
    "translate_c": "LICENSE",
    "uucode": "LICENSE.md",
    "wuffs": "LICENSE-MIT",
}

print("libghostty-vt", (ghostty / "LICENSE").read_text(), sep="\n\n")
for dep in manifest["third_party"]:
    if dep["use"] == "build":
        continue
    name = dep["name"]
    source = ghostty / dep["path"] if "path" in dep else ghostty / "zig-pkg" / dep["hash"]
    print(name, dep["version"], dep["url"])
    print((source / licenses.pop(name)).read_text())
    if name == "uucode":
        # Zig omits licenses/ from its cache. Verify the full archive before reading it.
        packages = json.loads((ghostty / "flatpak/zig-packages.json").read_text())
        sha = next(p["sha256"] for p in packages if p["url"] == dep["url"])
        data = subprocess.check_output(["curl", "-fsSL", "--retry", "3", dep["url"]])
        if hashlib.sha256(data).hexdigest() != sha:
            sys.exit("uucode archive checksum mismatch")
        with tarfile.open(fileobj=io.BytesIO(data), mode="r:gz") as archive:
            for file in ("LICENSE_Bjoern_Hoehrmann", "LICENSE_unicode"):
                print(archive.extractfile(f'uucode-{dep["commit"]}/licenses/{file}').read().decode())
if licenses:
    sys.exit(f"Missing linked packages: {sorted(licenses)}")

for file in ("LICENSE", "lib/libcxx/LICENSE.TXT", "lib/libcxxabi/LICENSE.TXT",
             "lib/libunwind/LICENSE.TXT", "lib/libc/musl/COPYRIGHT"):
    print("Zig", file)
    print((zig / file).read_text())
