# n2t

Run graphical apps in persistent, shareable tabs locally or over SSH.

The CLI discovers apps and desktop components on the destination host. Protocol 1.2 lets a server compose independent desktops for viewers sharing an app. See the [product vision](docs/product.md).

The standard SDL workflow below still uses an embedded picker, local shortcuts and a private tab coordinator. The [migration plan](ROADMAP.md#product-migration) tracks replacement plugins and remaining validation in the full tree.

To request the private beta source, email Hugo Coto at <hugo.coto@outlook.com>. Tell him who you are and why you want the source.

Before building from the ZIP, follow the [contributor guide](COLLABORATORS.md) to record the snapshot and fetch Ghostty.

From a Git checkout, run `git submodule update --init thirdparty/ghostty` before building. The full source tarball already includes Ghostty.

```sh
make -j4 programs
build/n2t                         # Open the app picker
build/n2t picker --overview       # Preview running sessions by group
build/n2t --name X                # Short for build/n2t launcher --name X
build/n2t term --name work        # Shell 1 opens a persistent terminal
build/n2t attach work             # Shell 2 joins as a second viewer
build/n2t attach work --read-only # Watch without typing
build/n2t connect                 # Sign in over SSH and open the remote picker
build/n2t --host dev attach work  # Join a session on dev over SSH
build/n2t list                    # List sessions
build/n2t -c                      # Reopen the last closed or detached viewer
```

Press **Ctrl+Space**, then **?** for shortcuts.

[Setup and usage](docs/guide.md) · [GPLv3](LICENSE)
