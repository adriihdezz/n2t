# n2t

Run terminals, Wayland/X11 apps, and GPU-rendered games in persistent, shareable tabs locally or over SSH.

![n2t Overview showing Balatro, a bash terminal, and a web browser running side by side](site/assets/screenshot.png)

## Quick start

```sh
git submodule update --init thirdparty/ghostty
make -j4 programs                 # or make -j4 core for a headless host
build/n2t                         # open the app picker
build/n2t term --name work        # open a persistent terminal
build/n2t wl firefox              # run a Wayland app in a persistent tab
build/n2t attach work             # join as a second viewer (--read-only to watch)
build/n2t picker --overview       # preview and manage sessions by group
build/n2t connect                 # sign in over SSH and open the remote picker
build/n2t --host dev attach work  # join a session on dev over SSH
build/n2t list                    # list sessions
build/n2t -c                      # continue the last session
```

## Docs

- [Guide](docs/guide.md) — setup, shortcuts and configuration
- [Expected behavior](docs/expected-behavior.md) — concrete behavior matrix
- [Product vision](docs/product.md) · [Roadmap](ROADMAP.md) · [Research proposals](docs/research.md)
- [Benchmarks](tools/bench/README.md) · [Contributing](CONTRIBUTING.md) · [License (GPLv3)](LICENSE)

Copyright (C) 2026 Hugo Coto Flórez. Licensed under [GNU GPLv3](LICENSE). Contact: `<hugo.coto@outlook.com>`.
