# Code size at 169ffcb

The freeze baseline is **43,725 handwritten production LOC** across 137 files.
For the picker comparison, start with 3,623 LOC in 12 files, including 978
lines of C in `picker_ui.inc`. Shared code such as `plugins/imgui` and
`libn2t` counts once under its own path.

| Source category | Files | LOC |
| --- | ---: | ---: |
| Production | 137 | 43,725 |
| Tests | 71 | 32,545 |
| Benchmarks | 31 | 5,732 |
| Examples | 10 | 2,113 |
| Generated | 4 | 6,723 |
| Dependencies | 7 | 20,143 |
| Support | 21 | 2,759 |
| **Total** | **281** | **113,740** |

## By component

Components follow source paths. Tests shared across components stay in
their test directory. Each selected file contributes to exactly one row.

| Category | Component | Files | LOC |
| --- | --- | ---: | ---: |
| Production | gui | 13 | 4,054 |
| Production | libn2t | 31 | 5,765 |
| Production | plugins/board | 3 | 352 |
| Production | plugins/commands | 1 | 660 |
| Production | plugins/connect | 1 | 401 |
| Production | plugins/files | 3 | 908 |
| Production | plugins/image | 3 | 890 |
| Production | plugins/imgui | 5 | 775 |
| Production | plugins/nvim | 5 | 1,204 |
| Production | plugins/pdf | 3 | 843 |
| Production | plugins/picker | 12 | 3,623 |
| Production | plugins/tabs | 4 | 1,343 |
| Production | plugins/term | 13 | 2,890 |
| Production | plugins/web | 3 | 1,111 |
| Production | plugins/wl | 3 | 1,992 |
| Production | plugins/x11 | 1 | 602 |
| Production | server | 15 | 8,144 |
| Production | tools/cli | 17 | 8,006 |
| Production | tools/n2t_bridge.c | 1 | 162 |
| Tests | protocol/tests | 6 | 1,945 |
| Tests | tests | 59 | 27,271 |
| Tests | tools/bench | 5 | 622 |
| Tests | tools/cli | 1 | 2,707 |
| Benchmarks | tools/bench | 31 | 5,732 |
| Examples | contrib | 2 | 15 |
| Examples | examples | 8 | 2,098 |
| Generated | protocol | 4 | 6,723 |
| Dependencies | thirdparty | 4 | 1,710 |
| Dependencies | thirdparty/utf8proc | 3 | 18,433 |
| Support | build, CI and packaging | 10 | 974 |
| Support | generator and templates | 8 | 687 |
| Support | site | 3 | 1,098 |

## Counting rules

LOC is cloc's physical code line count, excluding blank and comment-only
lines. It includes headers, scripts and markup. The count covers tracked
source even when an optional target is disabled. Embedded code and mixed
files follow the enclosing file's language and primary purpose.

- Production includes the WebAssembly viewer, CLI configuration loader and
  bridge. Tests include `tools/cli/native/test_cli.cpp`, the four
  `tools/bench/smoke-*.sh` checks and their `native/gpu-marker.c` fixture.
  The remaining benchmark sources include their build fragments and fixtures.
- Examples include the three extensionless Python programs and two contrib
  profiles. Support covers build and release tooling, CI, the site, and the
  handwritten protocol generator with its four templates. Removing the
  templates' final `.in` in the temporary copy selects their source languages.
- Generated covers the four committed `protocol/n2t_proto.*` outputs.
  Vendored code takes precedence over generation, so the Unicode tables
  stay with utf8proc. System libraries and untracked build outputs are outside
  the snapshot.

Of 379 tracked entries, 98 are excluded. These comprise 38 JSON files
(including the protocol schema, descriptors and results), 17 Markdown files,
7 Typst files, 4 PDFs, 1 bibliography, 3 license files, 5 media assets,
5 benchmark patches, 8 Git metadata or placeholder files, 9 ELF binaries
under `tests/bin-codex-bs*` and the `thirdparty/ghostty` gitlink. The gitlink
records a revision only, so dependency LOC covers vendored blobs only.

The 113,740 code lines plus 5,197 blank and 2,680 comment lines match
121,617 physical lines counted independently with `wc -l` on the selected
files at this revision.

## Reproduce the count

Run from the repository root with Git, Python 3.9+ and cloc 2.10. This reads
committed blobs into a temporary directory. No checkout, build or submodule
initialization is required. Keep `--timeout=0` for this snapshot. With the
default filter timeout, cloc intermittently counted all 1,644 code lines
in `tools/cli/native/manager.cpp` as comments.

```bash
python3 - <<'PY'
from collections import Counter
import json
from pathlib import Path
from subprocess import check_output
from tempfile import TemporaryDirectory

rev = "169ffcb0df5f584f4592145fee3bc7ad2ea08e81"
assert check_output(["cloc", "--version"]).strip() == b"2.10"
paths = check_output(["git", "ls-tree", "-r", "--name-only", rev]).decode().splitlines()
scripts = {"tools/n2t-gen", "examples/external-app/n2t-counter",
           "examples/external-picker/n2t-alt-picker", "examples/external-viewer/n2t-alt-viewer"}
extensions = ".c .h .cpp .hpp .inc .lua .zig .in .sh .qml .html .css .mk .yml".split()

def classify(p):
    if p.startswith("thirdparty/"):
        return "Dependencies", p.rsplit("/", 1)[0]
    if p.startswith("protocol/n2t_proto."):
        return "Generated", "protocol"
    if p.startswith(("tests/", "protocol/tests/", "tools/bench/smoke-")) or p in {
        "tools/cli/native/test_cli.cpp", "tools/bench/native/gpu-marker.c"
    }:
        return "Tests", "/".join(p.split("/")[:2]) if p.startswith(("tools/", "protocol/")) else "tests"
    if p.startswith("tools/bench/"):
        return "Benchmarks", "tools/bench"
    if p.startswith(("examples/", "contrib/")):
        return "Examples", p.split("/")[0]
    if p.startswith(("site/", ".github/")) or p in {"Makefile", "tools/dist.sh"} or p.endswith(".mk"):
        return "Support", "site" if p.startswith("site/") else "build, CI and packaging"
    if p.startswith("tools/gen/") or p == "tools/n2t-gen":
        return "Support", "generator and templates"
    if p.startswith(("plugins/", "tools/cli/")):
        return "Production", "/".join(p.split("/")[:2])
    return "Production", p.split("/")[0] if not p.startswith("tools/") else p

groups = {}
lines = 0
with TemporaryDirectory() as tmp:
    for p in paths:
        if p not in scripts and p != "Makefile" and Path(p).suffix not in extensions:
            continue
        name = p.removesuffix(".in")
        assert name not in groups
        groups[name] = classify(p)
        data = check_output(["git", "cat-file", "blob", f"{rev}:{p}"])
        dest = Path(tmp, name)
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_bytes(data)
        lines += data.count(b"\n") + int(bool(data) and not data.endswith(b"\n"))
    result = json.loads(check_output([
        "cloc", "--quiet", "--by-file", "--json", "--skip-uniqueness",
        "--timeout=0", "--force-lang=C,inc", "."], cwd=tmp))

total = result.pop("SUM")
result.pop("header")
rows = {k.removeprefix("./"): v for k, v in result.items()}
assert rows.keys() == groups.keys(), rows.keys() ^ groups.keys()
assert rows["plugins/picker/picker_ui.inc"]["language"] == "C"
assert sum(total[k] for k in ("blank", "comment", "code")) == lines, (total, lines)
loc = Counter()
for name, row in rows.items():
    loc[groups[name]] += row["code"]
assert sum(loc.values()) == total["code"]
counts = Counter(groups.values())
for category in ("Production", "Tests", "Benchmarks", "Examples", "Generated", "Dependencies", "Support"):
    keys = sorted(k for k in counts if k[0] == category)
    for k in keys:
        print(f"| {category} | {k[1]} | {counts[k]} | {loc[k]:,} |")
    print(category, sum(counts[k] for k in keys), sum(loc[k] for k in keys))
print(len(paths), len(rows), total, lines)
PY
```

## Simplification review

At `169ffcb`, the best candidate is the decimal argument parser. Six
implementations have nearly the same overflow and syntax checks. Keep the
meaning of zero at each call site. The other changes save fewer lines or
touch more sensitive paths. These are proposals for after the freeze.
No implementation or language change is included.

The table counts handwritten production lines under the rules above.
Removed lines are source counts. Additions are estimates at the existing
formatting, including includes, declarations and guards. Net saved is
removed minus both addition columns. Existing helpers cost zero new lines.
Tests stay in their own category. Rerun the count on any implementation
and report test changes separately.

| Candidate | Removed from callers | Added in shared code | Added in callers | Net saved |
| --- | ---: | ---: | ---: | ---: |
| GUI and plugin decimal arguments | 57 | 22 in libn2t | 6 | 29 |
| Server monotonic clock | 6 | 0 | 0 | 6 |
| Server desktop failure exits | 32 | 0 | 22 | 10 |
| CLI option splitting | 35 | 0 | 29 | 6 |
| Wayland and X11 background rate | 24 | 17 in plugins | 4 | 3 |
| **Total if all adopted** | **154** | **39** | **61** | **54** |

The scopes do not overlap. The total is about 0.12% of production LOC.
Prioritize consistent validation over reaching that total. The tests below
are verification plans. Cases marked **Add** need explicit regression checks
before changing the corresponding code.

### GUI and plugins — share decimal conversion

Move the checked conversion in [GUI config](../gui/n2t_gui_config.c#L162)
to a private libn2t header. Return success separately from the output
value, leave the output untouched on failure and provide a small positive
value helper returning zero for absent or invalid input. Replace the GUI
parser (10 lines) and the helpers in
[board](../plugins/board/main.c#L166) (8),
[files](../plugins/files/main.c#L180) (12),
[image](../plugins/image/main.c#L364) (9),
[PDF](../plugins/pdf/main.c#L477) (9) and
[web](../plugins/web/main.c#L788) (9). Budget one include each.
Rename calls in place. Files can use the checked output form with a
positive minimum, while the GUI permits zero for the root surface.

Require a decimal first digit, reset and check `errno` around `strtoul`,
consume the entire string and check `UINT32_MAX` even on 64-bit hosts.
Keep `parse_dimension`'s positive `INT_MAX` bound, per-view pixel budgets,
optional session creation and each program's usage status. Leave Lua
numbers, font sizes and WebAssembly startup alone.

Run `test_config` in [test_gui.c](../tests/test_gui.c) and the
`test_board`, `test_files`, `test_image`, `test_pdf` and `test_web` suites.
Core rendering tests alone cannot establish argument handling.
**Add** a table covering missing, empty, signed, whitespace-prefixed,
zero, leading-zero, trailing-junk, maximum, maximum plus one and
`unsigned long` overflow inputs. Check unchanged output on failure.
Exercise invalid arguments in each binary before connection, including
web's exit 2, and distinguish omitted sessions from explicit zero.

### Server — reuse the clock

Replace the sole `<time.h>` include in
[n2t_server.c](../server/n2t_server.c#L266) with
[n2t_io_internal.h](../libn2t/n2t_io_internal.h) and remove the six-line
`now_ms`. Both versions use signed 64-bit monotonic milliseconds with the
same truncation. All calls stay in place. Keep the inline definition
visible to the pressure fixture's `clock_gettime` substitution. Moving it
into a separately compiled object would silently bypass simulated time.
Leave lease expiration, handshake deadlines and GPU backoff unchanged.

Run `test_server` and [test_gpu_join](../tests/test_server_pressure.c#L313)
in `test_server_pressure`. **Add** a direct assertion that advancing
`test_ms` by one advances the server clock by one, including across a
whole second. Retain the stale retirement and retry checks from the
[recovery audit](recovery-audit.md).

### Server — consolidate desktop serialization failures

In [desktop_event](../server/n2t_server.c#L4527) and
[send_desktop_scene](../server/n2t_server.c#L4591), route three and five
fatal guards respectively to a local failure label in each function.
Eight four-line blocks become eight two-line guards plus a success return,
label and `v->dead = true` per function. Keep normal early returns separate.
A missing manager, backpressure or a skipped unauthorized layer must
never kill the viewer. Keep all capacity, view lookup and encoder checks
before use. On failure mark the output dead, send no partial message and
do not deliver fresh snapshots.

Run `test_desktop_limit` and `test_desktop_resize_visibility` in
[test_server_pressure.c](../tests/test_server_pressure.c) and
`test_readonly_desktop_copy` in [test_server.c](../tests/test_server.c).
**Add** a missing reserved view and an injected encoder failure. Assert
the output dies, the manager survives and neither outbox gains a partial
frame. Check high-water deferral separately. Only adopt this change if
the shared exit makes the fatal cases easier to audit.

### CLI — simplify the option loop

In [split_options](../tools/cli/native/picker.cpp#L7), skip whitespace
between words, then scan one word at a time with a fresh quote state.
Emit once per word, including empty quoted words. This removes `started`,
the reset path and the final conditional push. Both `launch_args` and
[desktop entry discovery](../tools/cli/native/catalog.cpp#L573) keep their
current interfaces and error handling. Preserve unsigned-byte `isspace`,
adjacent quoted fragments, literal backslashes in single quotes and the
special double-quote escape rules. Keep distinct errors for a dangling
escape and an open quote. Never expand shell syntax.

Run `picker_tests` and `favorite_apps` in
[test_cli.cpp](../tools/cli/native/test_cli.cpp). **Add** exact argv and
exception comparisons for empty quotes, tabs and newlines, adjacent
fragments, escaped spaces, both error paths and literal shell expressions.
Keep [picker extra_args](../plugins/picker/catalog.c#L232) separate. It
splits only on space and tab, writes bounded protocol items and propagates
negative error codes. A shared tokenizer would need to preserve both
contracts for a small potential saving.

### Plugins — share background rate parsing only

Move `background_fps` and environment handling from
[Wayland](../plugins/wl/main.c#L1466) and [X11](../plugins/x11/main.c#L567)
into a private plugin header. Each loses a five-line parser and seven-line
environment block and gains an include and one call. Keep the explicit
option check in each loop. Accept 0 through 60 inclusive. Invalid explicit
values must still print usage and exit 2, while invalid environment values
leave defaults intact. Explicit rates suppress the environment override.
Preserve `off`, `false`, `--no-throttle` and zero's pause semantics.

Run `exercise` in [test_wl.c](../tests/test_wl.c) and
[test_x11.c](../tests/test_x11.c) with isolated software displays.
**Add** 60, 61, negative and trailing-junk cases through both sources and
combine `--no-throttle` with an explicit rate. At three lines saved, defer
this until both bridges need the same maintenance. Keep the option loops
separate. Repeated `--compress lz4 --compress auto` retains LZ4 on Wayland
and resets to automatic on X11.

### Existing APIs with different behavior

- The SDK accepts bare `unix://` in [n2t_client_connect_uri](../libn2t/n2t_client.c#L274).
  Substituting it for the GUI's resolved default would delay socket path
  errors until connection and break `test_config`'s path assertion.
- [n2t_utf8_fit](../plugins/imgui/n2t_utf8.h) fits columns and tolerates
  malformed bytes. [short_name](../tools/cli/native/tabs.cpp#L387) also
  enforces a packet byte budget and throws on malformed input encountered
  during scanning. Keep both limits and the combining-mark cases in
  `tab_tests`. Neither substitution contributes to the estimate.
