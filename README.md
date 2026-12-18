# n2t

Run terminals, Wayland/X11 apps, and GPU-rendered games in persistent, shareable tabs locally or over SSH.

## Quick start

You don't have to build it. It builds in the first run.

```sh
  curl -fLO https://github.com/hugoocoto/n2t/releases/latest/download/n2t
  chmod +x n2t
  ./n2t 
```

### Dependencies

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

---

Copyright (C) 2026 Hugo Coto Flórez. Licensed under [GNU GPLv3](LICENSE). Contact: `<hugo.coto@outlook.com>`.
