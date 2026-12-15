# n2t

Run graphical apps in persistent, shareable tabs locally or over SSH.

To request the private beta source, email Hugo Coto at <hugo.coto@outlook.com>. Tell him who you are and why you want the source.

Before building from the ZIP, follow the [contributor guide](COLLABORATORS.md) to record the snapshot and fetch Ghostty.

```sh
make -j4 programs
build/n2t                         # Open the app picker
build/n2t --name X                # Short for build/n2t launcher --name X
build/n2t term --name work        # Shell 1 opens a persistent terminal
build/n2t attach work             # Shell 2 joins as a second viewer
build/n2t attach work --read-only # Watch without typing
build/n2t connect                 # Sign in over SSH and open the remote picker
build/n2t --host dev attach work  # Join a session on dev over SSH
build/n2t list                    # List sessions
build/n2t -c                      # Reopen the last closed or detached viewer
```

Press **Ctrl+Space**, then **c** for a terminal, **f** for a folder terminal, **n** or **p** to switch tabs, or **d** to detach.

[Setup and usage](docs/guide.md) · [GPLv3](LICENSE)
