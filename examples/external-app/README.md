# Counter

A single Python 3 executable using only the standard library and n2t wire
protocol 1.0–1.1. Install it **only on the server** under the account running
n2t. From this directory on that host, with discovery support enabled, run

```sh
plugins="${XDG_DATA_HOME:-$HOME/.local/share}/n2t/plugins"
install -Dm755 n2t-counter "$plugins/n2t-counter"
n2t plugins
n2t counter --help
n2t counter 'Cups of tea' --start 3
```

Use an absolute data directory. Discovery rejects symlinks and group- or
world-writable path components. The picker should show **Counter** under
Applications. The label is required. The initial value defaults to zero
and accepts signed 64-bit decimal integers. Press **+** or **Space** to add,
**-** to subtract, or click either button. Press **q** to quit.

## Discovery checks

From a client with SSH access to the server (here called `studio`), run

```sh
n2t --host studio counter --help
n2t --host studio counter                    # missing label, no session created
n2t --host studio counter 'Música 1' --start=-2 --name work
```

Detach, remove only the installed copy on the server, then refresh the picker.
Counter should disappear from Applications and help. The named session should
remain in Running. Use `n2t --host studio attach work` and increment it again.

To test conflicts in a disposable server environment, start the manager with
`N2T_PLUGIN_PATH` set to two trusted absolute directories containing copies of
`n2t-counter`. Check that `n2t plugins` reports both paths and no winner in
either order. Remove one copy and add an executable `n2t-broken` that prints
invalid JSON. The counter should be available alongside the diagnostic.

## Direct use

```sh
./n2t-counter --n2t-describe | python3 -c 'import json, sys; d = json.load(sys.stdin); assert d["schema_version"] == 1 and d["id"] == "counter" and d["roles"] == ["app"]'
./n2t-counter --connect unix:// --session 42 --start 5 'Cups of tea'
```

Replace 42 with a session ID accessible on the direct listener. Managed launches receive a scoped socket URI. The manager supplies both connection
and session even for SSH launches. Direct connections also accept
`--socket PATH`, `--connect unix:///path`, `--connect stdio://` (binary streams)
or `--connect tcp://HOST:PORT` (plain TCP on trusted networks only).

Bare `unix://` uses `$XDG_RUNTIME_DIR/n2t.sock` first. If that variable is
unset or empty, Android and Termux use an absolute `$TMPDIR`, then an
existing absolute `$PREFIX/tmp` directory. macOS uses `$TMPDIR`. The socket
in each directory is `n2t.sock`. The final fallback is `/tmp/n2t-UID.sock`.
