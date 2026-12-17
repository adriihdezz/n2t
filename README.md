# n2t

Run graphical apps in persistent, shareable tabs locally or over SSH.

The CLI discovers apps and desktop components on the destination host. Protocol 1.2 lets a server compose independent desktops for viewers sharing an app. See the [product vision](docs/product.md).

[S1, M0–M6, M7.2 and M7.3](ROADMAP.md#product-migration) are complete within scope, and the M5 server-hosted plugins and M6.2 external examples pass their checks. Next, switch standard SDL to the M5 plugins and finish the M7.1 physical display and live WAN checks.

To request the private beta source, email Hugo Coto at <hugo.coto@outlook.com>. Tell him who you are and why you want the source.

Before building from the ZIP, follow the [contributor guide](COLLABORATORS.md) to record the snapshot and fetch Ghostty.

For Git checkouts, run `git submodule update --init thirdparty/ghostty`. If Git does not track `.gitmodules` or the Ghostty gitlink, use the [pinned standalone checkout](COLLABORATORS.md#build-and-test). The full tarball includes Ghostty.

```sh
make -j4 programs                 # Or make -j4 core for a headless host
build/n2t                         # Open the app picker
build/n2t picker --overview       # Preview running sessions by group
build/n2t --name X                # Short for build/n2t launcher --name X
build/n2t term --name work        # Shell 1 opens a persistent terminal
build/n2t attach work             # Shell 2 joins as a second viewer
build/n2t attach work --read-only # Watch without typing
build/n2t connect                 # Sign in over SSH and open the remote picker
build/n2t --host dev attach work  # Join a session on dev over SSH
build/n2t list                    # List sessions
build/n2t -c                      # Continue the last recorded writer exit
```

`-c` reattaches to live sessions or relaunches a closed temporary app with fresh state.

Press **Ctrl+Space**, then **?** for shortcuts.

[Setup and usage](docs/guide.md) · [GPLv3](LICENSE)
