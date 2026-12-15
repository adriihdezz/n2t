# n2t

A networked graphical environment. A C server retains surfaces and sessions, apps send draw commands and raster tiles, and SDL3 viewers render them locally or over SSH.

## v0.2 quick start

Build and run on Linux with GNU Make, a C compiler, pkg-config, Zig for Ghostty, and development packages for Lua, LZ4, Zstd, libsodium, SDL3, SDL3_ttf, libpng, Poppler GLib and Cairo. The CLI needs Python 3, the picker needs Tkinter and uses Pycairo for previews, and the optional CLI config needs the `lua` executable. Install Neovim to use the `nvim` app. Keep the programs, Python modules and Ghostty shared library in place after building.

```sh
make -j4 programs
build/n2t
build/n2t term --name work
build/n2t list
build/n2t attach work
```

Bare `n2t` opens the picker. Launching an app starts the local server and supervisor as needed. Managed app tabs support `term`, `nvim`, `files`, `image`, `pdf`, `web`, `layout`, `monitor`, `board`, `launcher` and `demo`. Run `build/n2t APP --help` for app arguments.

Run `n2t -c` or `n2t --continue` to reopen the last viewer you closed or detached on this host. It reconnects to live sessions, restores tab groups and relaunches closed temporary apps with their original options and working directory. Apps you explicitly stopped stay stopped. History lasts until the runtime directory is cleared.

With [CEF and a working Chromium sandbox](plugins/web/README.md), choose **Web browser** in the picker or run `build/n2t web URL`. Add `--no-shm` to send raster tiles over the connection instead of using local shared memory.

### Tabs and picker

The v0.2 tab workflow puts independent app sessions in one SDL window. The title marks the active tab, and the window shows a tab strip when there is room. The viewer renders one app at a time while the other apps keep running. Tab groups have no pane splits.

Press and release **Ctrl+Space**, then press a key when `[PREFIX]` appears. Use `--prefix C-b` to change the prefix.

| Key | Action |
| --- | --- |
| Space, s, w | Open the picker in All, Tree, or Running mode |
| c, Shift+c | Open a terminal tab or a separate terminal window |
| f | Choose a local folder for a Files tab, or open Files remotely |
| n, p, 1–9 | Select the next, previous, or numbered tab |
| Shift+p | Toggle persistence for the active app |
| x | Confirm and stop the active app |
| d | Detach the window and pin all its apps |

Type in `n2t` to fuzzy-search apps and running sessions. For example, `trml` finds Terminal. Move with ↑/↓ or Ctrl+K/J and press Enter to launch or attach. Apps requiring a file, URL or layout prompt for it. Ctrl+N opens launch options for the selected app. Esc goes back or closes the picker.

Use `picker --running` for sessions only or `picker --tree` for grouped sessions and live read-only previews. Ctrl+F focuses search, F5 refreshes, Ctrl+P toggles persistence (◆) and Ctrl+Delete stops a session after confirmation. Opening a session from the window's picker adds or selects its tab. Launching from a shell or the standalone launcher can open a separate window.

### Persistence and SSH

Named sessions, local Neovim and whiteboard sessions, and remote sessions are persistent by default. Other local apps are temporary by default. Use `-p` or `--persistent` to keep a session running, `--temporary` to override a default, or `--detach` to launch a persistent session without a viewer. A normal close of the last viewer stops a temporary app. An unexpected viewer exit gives a temporary app 30 seconds to reconnect by default. Set `--timeout SECONDS` on launch or configure defaults in `$XDG_CONFIG_HOME/n2t/cli.lua` (normally `~/.config/n2t/cli.lua`). Persistence keeps processes alive in memory while the server and supervisor run. After detaching a group, attach to one of its sessions to reopen the surviving tabs when available.

All-digit names are reserved for session IDs. Use `list --json`, `attach ID_OR_NAME [--read-only]`, `pin ID_OR_NAME [--name NAME]`, `unpin ID_OR_NAME`, `toggle ID_OR_NAME` or `stop ID_OR_NAME` to manage sessions. Use `server start|status|stop` to manage the server. `shutdown` is an alias for `server stop`.

Use `build/n2t --host dev list` or `build/n2t --host dev nvim README.md` over SSH. The remote host needs the matching build, with `n2t` and `n2t-bridge` on the remote noninteractive PATH, and SSH must work without prompting. Remote app paths refer to the SSH host. Tabs share one host per window and read-only attaches open separately.

See the [release checklist and limits](RELEASE.md) and [roadmap](ROADMAP.md).

## License

GNU General Public License v3.0 — see [LICENSE](LICENSE).
