# n2t

Run terminals, Wayland/X11 apps, and GPU-rendered games in persistent, shareable tabs locally or over SSH.

![n2t Overview showing Balatro, a bash terminal, and a web browser running side by side](site/assets/screenshot.png)

## Dependencies

Required for a full build (`make programs`; `make check-program-deps` verifies them before compiling):
- **Core / headless (`make core`)**: C11 & C++17 compiler, `pkg-config`, `lua` (5.3+), `jsoncpp`, `liblz4`, `libzstd`, `libsodium`.
- **Desktop & built-in apps (`make programs`)**: `sdl3`, `sdl3-ttf`, `fontconfig`, `libpng`, `poppler-glib`, `cairo`, and `zig` (for `thirdparty/ghostty`).
- **Optional bridges** (auto-detected):
  - `n2t-wl` (Wayland): `wayland`, `wayland-protocols`, `libxkbcommon`, `pixman` (+ `mesa`/`libdrm` for hardware DMA-BUF GPU).
  - `n2t-x11` (legacy X11): `xorg-server-xvfb`, `libx11`, `libxdamage`, `libxtst`, `libxrandr`, `libxext`.

```sh
# Arch Linux
sudo pacman -S --needed base-devel pkgconf zig lua jsoncpp lz4 zstd libsodium \
  sdl3 sdl3_ttf fontconfig libpng poppler-glib cairo \
  wayland wayland-protocols libxkbcommon pixman mesa libdrm \
  xorg-server-xvfb libx11 libxdamage libxtst libxrandr libxext

# Debian / Ubuntu (SDL3 >= 3.2 required)
sudo apt install build-essential pkg-config liblua5.4-dev libjsoncpp-dev \
  liblz4-dev libzstd-dev libsodium-dev libsdl3-dev libsdl3-ttf-dev \
  libfontconfig-dev libpng-dev libpoppler-glib-dev libcairo2-dev \
  libwayland-dev wayland-protocols libxkbcommon-dev libpixman-1-dev \
  libgbm-dev libegl-dev libgles2-mesa-dev libdrm-dev \
  xvfb libx11-dev libxdamage-dev libxtst-dev libxrandr-dev libxext-dev
```

## Quick start

```sh
build/n2t                         # open the app picker
build/n2t term --name work        # open a persistent terminal
build/n2t wl firefox              # run a Wayland app (GPU DMA-BUF or wl_shm) in a tab
build/n2t x11 vlc                 # run a legacy X11 app in a tab
build/n2t attach work             # join as a second viewer (--read-only to watch)
build/n2t picker --tree           # tmux-style text session tree (<leader>s)
build/n2t picker --overview       # live graphical card overview (<leader>o)
build/n2t connect                 # sign in over SSH and open the remote picker
build/n2t --host dev attach work  # join a session on dev over SSH
build/n2t list                    # list sessions
build/n2t -c                      # continue the last session
build/n2t config init             # write default cli.lua to ~/.config/n2t (--force to overwrite)
build/n2t config default          # print default cli.lua to stdout (config path shows file location)
```

## Docs

- [Guide](docs/guide.md) — setup, shortcuts, Lua hot-reload, Wayland/X11 favorites and packaging
- [Technical paper](docs/paper/n2t-paper.pdf) · [Protocol 1.2 RFC](docs/rfc/n2t-protocol.pdf) · [Expected behavior](docs/expected-behavior.md)
- [Product vision](docs/product.md) · [Roadmap](ROADMAP.md) · [Research proposals](docs/research.md)
- [Benchmarks](tools/bench/README.md) · [Contributing](CONTRIBUTING.md) · [License (GPLv3)](LICENSE)

## Packaging & executable ZIP

Download the latest release directly from [GitHub Releases](https://github.com/hugoocoto/n2t/releases/latest) or run `make package` locally to produce both:
- **`n2t` (executable source ZIP, ~1.3 MB)** and `n2t.sha256` — a POSIX `sh` + ZIP polyglot you can either run directly or unzip for the source code:
  ```sh
  curl -fLO https://github.com/hugoocoto/n2t/releases/latest/download/n2t
  chmod +x n2t
  ./n2t term --name work   # checks build deps, builds once in ~/.cache/n2t/<hash>, then runs instantly
  unzip n2t                # extracts the n2t-source/ tree with zero warnings
  ```
  On first run `./n2t` verifies all required tools and `pkg-config` packages before extracting anything, fetches the pinned Ghostty revision (or reuses `GHOSTTY=/path/to/ghostty-vt` if set), builds into `~/.cache/n2t/<sha256>/`, and `exec`s the cached binary on all subsequent runs.
- **`n2t-source.zip`** and `n2t-source.zip.sha256` — plain source archive for manual builds (in a fresh directory without spaces):
  ```sh
  sha256sum -c n2t-source.zip.sha256
  unzip n2t-source.zip && cd n2t-source
  mkdir -p thirdparty/ghostty
  curl -fL https://release.files.ghostty.org/libghostty-vt/1.1.0/libghostty-vt-1.1.0.tar.gz \
    | tar -xz --strip-components=1 -C thirdparty/ghostty
  make -j4 programs  # or make -j4 core for a headless host
  make -j4 test      # optional
  ```

Copyright (C) 2026 Hugo Coto Flórez. Licensed under [GNU GPLv3](LICENSE). Contact: `<hugo.coto@outlook.com>`.
