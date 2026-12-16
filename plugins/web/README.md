# n2t-web

The browser is an application that produces a surface. It is separate from the [WASM viewer](../../gui/wasm/README.md), which displays surfaces. Today the CLI lists Web even if CEF is unavailable. Under [planned discovery](../../docs/product.md#discovery), the host running Web will advertise its availability. A viewer connecting to that host should need no local CEF installation.

A Linux CEF 158 off-screen browser surface. It sends dirty BGRA tiles using
negotiated LZ4 with raw fallback. With local shared memory, it submits dirty
regions and waits for the server to release the buffer before reuse.
It forwards keyboard, committed text, pointer, wheel and focus events and
follows n2t viewport resizes. The initial viewport is 960 × 640.

## Build and run

From the repository root, with the CEF headers in `/usr/include/cef` and the
matching runtime in `/usr/lib/cef`:

```sh
web_build=$(mktemp -d)
cc -std=gnu11 -Wall -Wextra -Wpedantic -Werror -DCEF_API_VERSION=15800 \
  -isystem /usr/include/cef -Ilibn2t -Iprotocol \
  plugins/web/main.c plugins/web/web_core.c libn2t/*.c protocol/n2t_proto.c \
  -L/usr/lib/cef -Wl,-rpath,/usr/lib/cef -lcef \
  $(pkg-config --cflags --libs liblz4 libzstd libsodium) -pthread -lm \
  -o "$web_build/n2t-web"
"$web_build/n2t-web" --help
```

Keep the matching CEF resource packs, `locales/`, ICU data, V8 snapshot and
graphics libraries together. For CEF builds that resolve assets relative to
the executable, stage them alongside it. For the installed bundle:

```sh
for asset in chrome_100_percent.pak chrome_200_percent.pak icudtl.dat \
  resources.pak v8_context_snapshot.bin locales libvk_swiftshader.so \
  libvulkan.so.1 vk_swiftshader_icd.json; do
  ln -s "/usr/lib/cef/$asset" "$web_build/$asset"
done
```

Run as a regular user with a working Chromium Linux sandbox and an X11 or
Wayland session. If the CEF build uses the setuid helper, the runtime
administrator must provision a root-owned mode-4755 `chrome-sandbox` on a
filesystem that honors setuid. Consult the CEF and Chromium setup instructions
for the host. [CEF sandbox setup](https://chromiumembedded.github.io/cef/sandbox_setup)
[Chromium setuid helper setup](https://chromium.googlesource.com/chromium/src/+/main/docs/linux/suid_sandbox_development.md)

## Managed tabs

With the CLI, GUI, server and web plugin installed together, choose **Web
browser** in the picker or run `n2t web` and enter an address in the tab.
Pass an address on the command line to open it directly. The plugin adds
`https://` to a bare host, preserving the port, path, query and fragment.
It leaves explicit `http://` and `https://` URLs unchanged.

```sh
n2t web example.org/docs
n2t web http://127.0.0.1:8000/
n2t web --no-shm 'http://127.0.0.1:8000/search?q=two&limit=5'
```

The manager supplies the session ID. Each web tab has its own browser
surface. Use `--no-shm` to send raster tiles even on a local connection.

## Direct plugin use

Start `n2t-server`, launch the browser, then attach the GUI. By default the
plugin creates an `n2t-web` session. Pass `--session ID` to add a surface to
an existing session using its positive numeric ID.

```sh
"$web_build/n2t-web" https://example.org/
"$web_build/n2t-web" --session 42 --no-shm http://127.0.0.1:8000/
"$web_build/n2t-web" --connect unix:///path/to/n2t.sock --no-shm https://example.org/
"$web_build/n2t-web" --connect ssh://host https://example.org/
```

`ssh://` uses the existing n2t SSH bridge. The plugin accepts Unix and SSH
connections to trusted servers. CEF uses a writable profile root at
`$XDG_CACHE_HOME/n2t-web` or `$HOME/.cache/n2t-web`. Set
`N2T_WEB_CACHE_DIR` to override that root with an absolute directory.
With `--session ID`, the plugin uses a `session-ID` subdirectory so concurrent
tabs can run independently. Use separate roots for concurrent standalone
instances or identical IDs on different servers. The browser context uses
in-memory site storage.

Chromium's sandbox, certificate checks and web security stay enabled. The
plugin allows HTTP(S) top-level navigation and blocks new browser windows,
downloads, native file dialogs and context menus. There is no n2t clipboard
bridge. The off-screen browser uses device scale 1 and supports viewports up to
4096 pixels per side. The initial URL and in-page navigation drive a single
surface. The plugin has no address bar, IME preedit, or multiple-click tracking.

`web_core.c` builds independently of CEF and libn2t for tests of clipping,
dirty tiles, resize, BGRA popup compositing and URL validation. Until the next
commit the server can discard stale damage that fits a recent pre-resize
viewport.

## Scroll updates

After the first full paint, the plugin compares repainted pixels with the
retained view in 64 × 64 tiles. It skips unchanged tiles and combines adjacent
dirty tiles into larger regions. Damage accumulates while an upload is pending.
For 250 ms after a wheel event, the plugin limits its network wait to 2 ms
instead of 10 ms so it can service CEF sooner. The browser still requests
up to 30 frames per second.

Run `make smoke-web` to check painting, clicking and scrolling on a loopback
page under Xvfb with both shared memory and tile uploads. The test also
checks stderr for stack protection failures in short-lived Chromium helpers.

## Viewer delivery

The server retains RGBA8 pixels regardless of how CEF sent the update.
Attach and resync use full snapshots. For immediate updates, a viewer
that acknowledged the raster base and has no outstanding commits can
receive just the damaged regions.

The server packs these regions or a snapshot into tiles before choosing
an encoding for each tile. On a nonlocal server transport such as TCP,
a viewer that negotiated Zstd can receive level 1 compression for tiles
with at least 4,096 pixel bytes and at least 12.5% savings. Other tiles
stay raw. On a Unix socket the same policy applies only if the viewer
negotiated both `ZSTD` and `REMOTE_REPLAY` (`0x0200`). The GUI offers
the hint over SSH and TCP, including through a tailnet relay. Direct
Unix GUI connections keep raw replay. The plugin's `--no-shm` option
affects only uploads.
Keyboard and pointer events stay outside the pixel codec.
