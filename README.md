# n2t

Run terminals, Wayland/X11 apps, and GPU-rendered games in persistent, shareable tabs. Locally or over SSH.

[![n2t demo showing a terminal, PDF, Helium, VLC, and Balatro in live tabs](site/assets/demo.webp)](site/assets/demo.mp4)

## Quick start

Download the nightly build from `main`. It builds automatically on the first run and caches the binary.

```sh
curl -fLO https://github.com/hugoocoto/n2t/releases/download/nightly/n2t
chmod +x n2t
./n2t
```

### Termux and headless hosts

Run `./n2t --headless` (or set `N2T_HEADLESS=1`) to build the core and terminal without desktop libraries. Termux and Android select this automatically. From source, run `make term` or `make headless-apps`.

On Termux, install the packaged Ghostty library and point the launcher at it on the first run.

```sh
pkg install openssh unzip make clang pkg-config lua54 liblz4 zstd libsodium jsoncpp libpng libghostty-vt libandroid-spawn
GHOSTTY="$PREFIX" ./n2t --headless
```

To show your phone’s shell on a laptop, start `n2t server start` on the laptop and put `n2t` on its SSH PATH. From Termux or another host with OpenSSH, run one of these in an interactive terminal. SSH can prompt for authentication without prior key setup.

```sh
./n2t --headless --connect ssh://user@host   # downloaded ZIP
build/n2t-term --connect ssh://user@host     # source build
```

### Common commands

```sh
./n2t term --name work   # open a persistent terminal
./n2t wl firefox         # run a Wayland app in a tab (or `x11` for X11)
./n2t attach work        # attach to a running session
./n2t connect            # connect to a remote host over SSH
```

## Dependencies

If dependencies are missing, `./n2t` prints an install command for the detected package manager before creating its cache. It never runs the command. Wayland (`n2t-wl`) and X11 (`n2t-x11`) bridges are auto-detected.

<details>
<summary>Arch Linux</summary>

```sh
sudo pacman -S --needed base-devel unzip git pkgconf zig lua jsoncpp lz4 zstd libsodium \
  sdl3 sdl3_ttf fontconfig libpng poppler-glib cairo \
  wayland wayland-protocols libxkbcommon pixman mesa libdrm \
  xorg-server-xvfb libx11 libxdamage libxtst libxrandr libxext
```

</details>

<details>
<summary>Debian / Ubuntu (SDL3 ≥ 3.2)</summary>

```sh
sudo apt install unzip git build-essential pkg-config liblua5.4-dev libjsoncpp-dev \
  liblz4-dev libzstd-dev libsodium-dev libsdl3-dev libsdl3-ttf-dev \
  libfontconfig-dev libpng-dev libpoppler-glib-dev libcairo2-dev \
  libwayland-dev wayland-protocols libxkbcommon-dev libpixman-1-dev \
  libgbm-dev libegl-dev libgles2-mesa-dev libdrm-dev \
  xvfb libx11-dev libxdamage-dev libxtst-dev libxrandr-dev libxext-dev
```

</details>

<details>
<summary>Manual build &amp; dependency breakdown</summary>

- **Core (`make core`)**: C11 & C++17 compiler, `pkg-config`, `lua` (5.3+), `jsoncpp`, `liblz4`, `libzstd`, `libsodium`.
- **Terminal (`make term`)** requires `libpng` for [inline Kitty images](docs/guide.md#terminal-settings) and builds `libghostty-vt` with Zig from the pinned Ghostty source. The launcher fetches it with Git. To skip both tools, point the launcher’s `GHOSTTY` at a matching library prefix with Kitty graphics enabled. For [manual builds with a non-system prefix](docs/guide.md#private-installations), link the prefix into the build directory.
- **Desktop & built-in apps (`make programs`)** also use `sdl3`, `sdl3-ttf`, `poppler-glib` and `cairo`. Install `fontconfig` for automatic font fallback.
- **Optional bridges**:
  - `n2t-wl` (Wayland): `wayland`, `wayland-protocols`, `libxkbcommon`, `pixman` (+ `mesa`/`libdrm` for DMA-BUF).
  - `n2t-x11` (X11): `xorg-server-xvfb`, `libx11`, `libxdamage`, `libxtst`, `libxrandr`, `libxext`.

Run `make check-program-deps` to verify prerequisites before compiling from source.

</details>

## Docs

[Guide](docs/guide.md) · [Technical paper](docs/paper/n2t-paper.pdf) · [Protocol RFC](docs/rfc/n2t-protocol.pdf) · [Roadmap](ROADMAP.md) · [Contributing](CONTRIBUTING.md)

---

Copyright (C) 2026 Hugo Coto Flórez. Licensed under [GNU GPLv3](LICENSE).
