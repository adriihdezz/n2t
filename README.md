# n2t

Run terminals, Wayland/X11 apps, and GPU-rendered games in persistent, shareable tabs — locally or over SSH.

[![n2t demo showing a terminal, PDF, Helium, VLC, and Balatro in live tabs](site/assets/demo.webp)](site/assets/demo.mp4)

## Quick start

Download and run. It builds automatically on the first run and caches the binary.

```sh
curl -fLO https://github.com/hugoocoto/n2t/releases/latest/download/n2t
chmod +x n2t
./n2t
```

### Common commands

```sh
./n2t term --name work   # open a persistent terminal
./n2t wl firefox         # run a Wayland app in a tab (or `x11` for X11)
./n2t attach work        # attach to a running session
./n2t connect            # connect to a remote host over SSH
```

## Dependencies

On first run, `./n2t` checks that the required build tools and libraries are installed. Wayland (`n2t-wl`) and X11 (`n2t-x11`) bridges are auto-detected.

<details>
<summary>Arch Linux</summary>

```sh
sudo pacman -S --needed base-devel pkgconf zig lua jsoncpp lz4 zstd libsodium \
  sdl3 sdl3_ttf fontconfig libpng poppler-glib cairo \
  wayland wayland-protocols libxkbcommon pixman mesa libdrm \
  xorg-server-xvfb libx11 libxdamage libxtst libxrandr libxext
```

</details>

<details>
<summary>Debian / Ubuntu (SDL3 ≥ 3.2)</summary>

```sh
sudo apt install build-essential pkg-config liblua5.4-dev libjsoncpp-dev \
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
- **Desktop & built-in apps (`make programs`)**: `sdl3`, `sdl3-ttf`, `fontconfig`, `libpng`, `poppler-glib`, `cairo`, `zig`.
- **Optional bridges**:
  - `n2t-wl` (Wayland): `wayland`, `wayland-protocols`, `libxkbcommon`, `pixman` (+ `mesa`/`libdrm` for DMA-BUF).
  - `n2t-x11` (X11): `xorg-server-xvfb`, `libx11`, `libxdamage`, `libxtst`, `libxrandr`, `libxext`.

Run `make check-program-deps` to verify prerequisites before compiling from source.

</details>

## Docs

[Guide](docs/guide.md) · [Technical paper](docs/paper/n2t-paper.pdf) · [Protocol RFC](docs/rfc/n2t-protocol.pdf) · [Roadmap](ROADMAP.md) · [Contributing](CONTRIBUTING.md)

---

Copyright (C) 2026 Hugo Coto Flórez. Licensed under [GNU GPLv3](LICENSE). Contact: `<hugo.coto@outlook.com>`.
