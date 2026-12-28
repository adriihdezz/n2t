# Alt Picker

A Unix desktop plugin for the `picker` and `overview` slots. Copy
`n2t-alt-picker` to a trusted plugin directory or run it directly with
Python 3.6+ and the standard library. The executable runs on the destination
host. A viewer displays its surface. The descriptor offers protocol 1.1 with a 1.0 minimum. Management requires 1.1 and a grant.

```sh
./n2t-alt-picker --n2t-describe
./n2t-alt-picker --socket /path/to/n2t.sock
./n2t-alt-picker --connect unix:///path/to/ui.sock --session 7 \
    --control-socket /path/to/desktop.sock --read-only
```

- `--socket PATH` and `--connect unix://[PATH]` are alternatives.
  A bare absolute path also works with `--connect`.
  The default is `$XDG_RUNTIME_DIR/n2t.sock`. If that variable is unset or
  empty, Android and Termux look for `n2t.sock` under an absolute `$TMPDIR`,
  then under an existing absolute `$PREFIX/tmp` directory. macOS uses
  `$TMPDIR/n2t.sock`. The final fallback is `/tmp/n2t-UID.sock`.
- `--session ID` joins an assigned UI room. Omit it to create a room named
  **Alt Picker**. Attach a viewer to that room to interact.
- By default one PLUGIN connection requests drawing and management.
  The current server separates these permissions. Its ordinary socket
  allows drawing and shows an unavailable message. Use `--control-socket PATH`
  for a separate, host-authorized PLUGIN channel when provisioned. The picker
  cannot grant itself access. **Only expose a privileged picker in a private
  UI room** since anyone able to send it input can request its actions.
- `--read-only` omits launch and management capabilities, blocks mutations
  locally and requests spectator views. The host must enforce its own grants.

With `--preview --control-socket PATH`, Enter requests a PREVIEW lease
for one running session. The status line shows the root dimensions and
a live excerpt of committed text runs. This mode is read-only and sends
no focus or resize to the app. Reopen the picker to preview another session.

## Keys

| Key | Action |
| --- | --- |
| Up / Down or k / j | Move through running sessions and installed applications |
| / | Filter by name, ID or plugin using committed text. Backspace deletes one character. Use arrows while typing. |
| Enter | Request a session view or launch the selected application |
| p | Toggle persistence for a managed session |
| x then y | Stop the identified session for everyone. Any other key cancels. |
| Esc | Clear search, cancel confirmation or dismiss the surface |

Sessions use a watch when granted and poll every three seconds otherwise.
Launch uses the catalog generation, descriptor persistence default, current
directory, default grid, 30 seconds of grace and no arguments. Apps requiring
arguments may return a validation error. Reopen to refresh the catalog.

This is a list overview with local connection-bound leases. Launch and attach
show the server's reply. The host handles presentation and focus. There are
no live thumbnails, launch forms, remote lease renewals or layout operations.
Closing the connection can start grace expiry for a temporary session.

## Headless smoke check

Run from this directory. Both discovery paths work without a socket or display.
This also checks the little-endian frame header and length-prefixed text.

```sh
python3 - <<'PY'
import json, os, runpy, socket, subprocess
exe = "./n2t-alt-picker"
env = dict(PATH="/usr/bin:/bin", LC_ALL="C")
d = json.loads(subprocess.check_output([exe, "--n2t-describe"], env=env, timeout=.75))
assert d == json.loads(subprocess.check_output([exe], env=dict(env, N2T_DESCRIBE="1"), timeout=.75))
assert (d["schema_version"], d["id"], d["roles"]) == (1, "alt-picker", ["desktop"])
assert d["provides"] == ["picker", "overview"] and d["arguments"] == []
assert d["capabilities"]["required"] == ["DRAW_LIST"]
module = runpy.run_path(exe)
a, b = socket.socketpair()
with a, b:
    peer = object.__new__(module["Peer"])
    peer.sock, peer.limit = a, 256
    peer.send(0x113, module["blob"](b"Hi"), 7)
    assert b.recv(18, socket.MSG_WAITALL).hex() == "060000001301000007000000020000004869"
PY
```
