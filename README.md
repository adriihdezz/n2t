# n2t

Run terminals, Wayland/X11 apps, and GPU-rendered games in persistent, shareable tabs. Locally or over SSH.

[![n2t demo showing a terminal, PDF, Helium, VLC, and Balatro in live tabs](site/assets/demo.webp)](site/assets/demo.mp4)

## Quick start

Download the nightly launcher from `main`. For a fixed version, replace `nightly` with the exact [release tag](https://github.com/hugoocoto/n2t/releases).

```sh
curl -fLO https://github.com/hugoocoto/n2t/releases/download/nightly/n2t
chmod +x n2t
./n2t
```

When the release includes a matching build, `./n2t` downloads and verifies the app and its shared runtime. No compiler or sudo is needed. Later releases reuse the cached runtime when its checksum matches. Check the [Linux targets and libc requirements](docs/guide.md#quick-start) for your system.

If no compatible build is available or a download fails, the launcher [builds from source](#dependencies). Run `N2T_FROM_SOURCE=1 ./n2t` to choose that path explicitly. For offline use, place both [matching archives](docs/guide.md#quick-start) beside `n2t`.

### Termux and headless hosts

Run `./n2t --headless` (or set `N2T_HEADLESS=1`) to use the core and terminal without desktop libraries. Termux and Android select this automatically. From source, run `make term` or `make headless-apps`.

On Termux, the launcher finds the packaged `libghostty-vt` under `$PREFIX` automatically.

```sh
pkg install openssh unzip make clang pkg-config lua54 liblz4 zstd libsodium jsoncpp libpng libghostty-vt libandroid-spawn
./n2t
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

### Reporting a bug

Run `./n2t --report` to preview a Markdown template with the CLI build fingerprint, protocol version, OS, kernel, CPU architecture and desktop/display details. The installed CLI prepares it offline without starting a session. In a desktop terminal, answer `y` to open a prefilled [GitHub issue](https://github.com/hugoocoto/n2t/issues/new). Add reproduction steps, review the details and submit it yourself.

To save the template without a prompt, run `./n2t --report > report.md`.

## Dependencies

The precompiled app uses the host’s libc, desktop libraries, graphics drivers and fonts. The runtime archive supplies Ghostty, Lua, SDL3 and other shared libraries.

### Building from source

The launcher tries the bundled `libghostty-vt` for your system, then checks installed libraries for compatibility and Kitty graphics support. If none works, it needs Git and Zig 0.17.x to fetch and build the pinned Ghostty source. To override detection, run `GHOSTTY=/path/to/ghostty-vt ./n2t` with a compatible prefix containing `include/` and `lib/`.

The lists below cover a first desktop build with a compatible library. They include the optional Wayland and X11 bridges, which Make detects automatically. If dependencies are missing, `./n2t` suggests an install command for the detected package manager. It never runs the command.

<details>
<summary>Arch Linux</summary>

```sh
sudo pacman -S --needed base-devel unzip pkgconf lua jsoncpp lz4 zstd libsodium \
  sdl3 sdl3_ttf fontconfig libpng poppler-glib cairo \
  wayland wayland-protocols libxkbcommon pixman mesa libdrm \
  xorg-server-xvfb libx11 libxdamage libxtst libxrandr libxext
```

</details>

<details>
<summary>Debian / Ubuntu (SDL3 ≥ 3.2)</summary>

```sh
sudo apt install unzip build-essential pkg-config liblua5.4-dev libjsoncpp-dev \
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
- **Terminal (`make term`)** requires `libpng` for [inline Kitty images](docs/guide.md#terminal-settings). By default, Make builds `libghostty-vt` with Zig 0.17.x from the Ghostty submodule. For `n2t-source.zip`, [fetch the pinned source with Git](docs/guide.md#quick-start) or [link an existing prefix](docs/guide.md#private-installations).
- **Desktop & built-in apps (`make programs`)** also use `sdl3`, `sdl3-ttf`, `poppler-glib` and `cairo`. Install `fontconfig` for automatic font fallback.
- **Optional bridges**:
  - `n2t-wl` (Wayland): `wayland`, `wayland-protocols`, `libxkbcommon`, `pixman` (+ `mesa`/`libdrm` for DMA-BUF).
  - `n2t-x11` (X11): `xorg-server-xvfb`, `libx11`, `libxdamage`, `libxtst`, `libxrandr`, `libxext`.

Run `make check-program-deps` to verify prerequisites before compiling from source.

</details>

## Docs

[Guide](docs/guide.md) · [Display pipelines](docs/pipelines.md) · [Technical paper](docs/paper/n2t-paper.pdf) · [Protocol RFC](docs/rfc/n2t-protocol.pdf) · [Roadmap](ROADMAP.md) · [Contributing](CONTRIBUTING.md)

---

Copyright (C) 2026 Hugo Coto Flórez. Licensed under [GNU GPLv3](LICENSE).
