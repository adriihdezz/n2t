# n2t guide

A networked graphical environment. A C server retains surfaces and sessions, apps send draw commands and raster tiles, and SDL3 viewers render them locally or over SSH.

## Quick start

Build and run on Linux with GNU Make, C and C++17 compilers, pkg-config, Zig for Ghostty, and development packages for JsonCpp, Lua, LZ4, Zstd, libsodium, SDL3, SDL3_ttf, libpng, Poppler GLib and Cairo. The CLI uses the `lua` executable for optional configuration. The native picker reuses the SDL3 viewer libraries. Install Neovim to use the `nvim` app. Keep the programs, `n2t_config.lua` and Ghostty shared library in place after building.

```sh
make -j4 programs
build/n2t
build/n2t term --name work
build/n2t list
build/n2t attach work
```

Bare `n2t` or `n2t picker` opens the local `n2t-picker` window. This native picker landed after the frozen v0.2 archive. Launching an app starts the local server and supervisor as needed. Managed app tabs support `term`, `nvim`, `files`, `image`, `pdf`, `web`, `layout`, `board`, `launcher` and `demo`. Run `build/n2t APP --help` for app arguments.

Run `n2t -c` or `n2t --continue` to reopen the last viewer you closed or detached on this host. It reconnects to live sessions, restores tab groups and relaunches closed temporary apps with their original options and working directory. Apps you explicitly stopped stay stopped. History lasts until the runtime directory is cleared.

With [CEF and a working Chromium sandbox](../plugins/web/README.md), choose **Web browser** in the picker or run `build/n2t web example.org`. Addresses without a scheme use HTTPS. Include `http://` for a plain HTTP server. Add `--no-shm` to send raster tiles over the connection instead of using local shared memory.

`n2t --name work` (or `n2t --name=work`) is shorthand for `n2t launcher --name work`. The named launcher session persists by default. Use `--temporary` to override this.

### Tabs and picker

The tab workflow puts independent app sessions in one SDL window. When there is room, the window shows a tab strip. A background highlight marks the active tab. Labels stay the same when you switch tabs. The viewer renders one app at a time while the other apps keep running. Tab groups have no pane splits.

Press and release **Ctrl+Space**, then press a command key within three seconds. The title and tab strip stay in place while the viewer waits. Use `--prefix C-b` to change the prefix.

| Key | Action |
| --- | --- |
| Space, w | Open the All or Running picker window |
| s | Open Tree in a tab in this window |
| c, Shift+c | Open a terminal tab or a separate terminal window |
| f | Find a folder and switch to its terminal on the active host |
| n, p, 1–9 | Select the next, previous, or numbered tab |
| Shift+p | Toggle persistence for the active app |
| x | Ask to stop the active app in the current window |
| d | Detach the window and pin all its apps |

When you press the prefix followed by **x**, the viewer asks before stopping the active app for all viewers. **Cancel** is selected by default. Press **y** or **Y** to stop, or **n**, **N** or Esc to cancel. You can also select a button with ← or → and press Enter, or click either button.

In **All**, type to fuzzy-search apps and sessions. Enter attaches to a session or launches an app. **Running** (`n2t picker --running`) lists sessions only. In both lists, move with ↑/↓ or Ctrl+K/J. Ctrl+N opens a new session form for the selected program, where you can browse local paths or type remote paths.

Every app can start without arguments from the CLI or picker. Image and PDF open a prompt for a file path, Web asks for a URL and Layout asks for a specification using existing surface IDs in the same session. Enter submits, Ctrl+U clears the field and Esc closes the prompt. File paths refer to the app host. Supply the argument at launch to open the content directly.

**Tree** groups existing sessions and tabs. Use the prefix followed by **s** to open a temporary tab in the current window. Esc returns to the previous app. Running `n2t picker --tree` from a shell opens a separate picker window. Move up or down with ↑/↓ or k/j. Collapse or expand a group with ←/→ or h/l. Use Ctrl+F to search for names starting with a navigation key. Selecting a session shows a live read-only preview locally or over SSH. Press Enter to switch to it. Tree has no app launch entries or Ctrl+N shortcut.

Both Tree views draw managed terminals at the session’s full cell size using the local viewer’s regular and bold fonts. They scale the finished image to fit the pane and reuse it while you search. This also works over SSH without sending screenshots or resizing the terminal. Narrow Tree windows hide the preview until there is room. The standalone picker reads the local terminal profile when it opens. The in-window Tree uses the profile of its window.

F5 reloads the list. Ctrl+F focuses search, Ctrl+P toggles persistence (◆), Ctrl+Delete asks before stopping a session and Esc goes back or closes the picker. A window’s picker adds or selects a tab. Launching from a shell can open a separate window.

### Persistence and SSH

If you used the retired system monitor, remove its `monitor` entry from the `persistent` table in `cli.lua`. The CLI rejects unknown app names.

Named sessions, local Neovim and whiteboard sessions, and remote sessions are persistent by default. Other local apps are temporary by default. Use `-p` or `--persistent` to keep a session running, `--temporary` to override a default, or `--detach` to launch a persistent session without a viewer. A normal close of the last viewer stops a temporary app. An unexpected viewer exit gives a temporary app 30 seconds to reconnect by default. Set `--timeout SECONDS` on launch or configure defaults in `$XDG_CONFIG_HOME/n2t/cli.lua` (normally `~/.config/n2t/cli.lua`). Persistence keeps processes alive in memory while the server and supervisor run. After detaching a group, attach to one of its sessions to reopen the surviving tabs when available.

All-digit names are reserved for session IDs. Use `list --json`, `attach ID_OR_NAME [--read-only]`, `pin ID_OR_NAME [--name NAME]`, `unpin ID_OR_NAME`, `toggle ID_OR_NAME` or `stop ID_OR_NAME` to manage sessions. Use `server start|status|stop` to manage the server. `shutdown` is an alias for `server stop`.

Run **`build/n2t connect`** locally to open the remote picker. Keep `n2t-connect` next to `n2t` and install the OpenSSH client. The remote host needs a matching build with `n2t` and `n2t-bridge` on its noninteractive PATH. App paths refer to the remote host. Tabs share one host per window.

1. Enter your SSH username, press Tab, enter the hostname or SSH alias and press Enter.
2. If OpenSSH asks about a new host, compare the fingerprint with one obtained independently from the host administrator. Use Page Down to read a long prompt. Cancel is selected by default. Only after a match, press Tab then Enter to approve. Press Esc to cancel.
3. If prompted, enter your password or key passphrase in the masked window. The local helper sends the answer directly to OpenSSH. A key or agent may sign you in without a prompt.

The picker and its viewers reuse a private SSH connection for that exact `user@host`. OpenSSH checks your configured host keys. New approvals last only for this run, even if OpenSSH reports that it permanently added a key. On exit, the command closes the connection and removes its temporary files. If the connection drops and batch authentication fails, run `n2t connect` again.

If you customize `UserKnownHostsFile`, use paths without spaces. For multiple files, use absolute paths. OpenSSH's `ssh -G` output drops quotes, so `connect` rejects ambiguous paths that could cause it to read a different trust file.

For direct access, try `build/n2t --host user@hostname list` or `build/n2t --host user@192.0.2.10 nvim README.md`. An SSH alias is optional. `attach ID --read-only` opens a separate viewer and limits input there. It leaves the SSH account’s permissions unchanged.

Direct `--host` commands, management requests and the GUI bridge use `ssh -T -o BatchMode=yes`. They require noninteractive authentication or an existing connection. To share a connection across separate commands on a trusted computer, optionally add this block to your local `~/.ssh/config`. Replace `host` with the same hostname or IP throughout and keep `~/.ssh` private.

```sshconfig
Host host
    ControlMaster auto
    ControlPath ~/.ssh/n2t-%C
    ControlPersist 10m
```

Run `ssh user@host true` interactively, verify any new host key and sign in. Then `build/n2t --host user@host list` reuses that connection. It expires after 10 minutes with no clients. Repeat the interactive login after expiry, or run `ssh -O exit user@host` to close it early once all viewers are done.

If an active managed SSH tab loses its connection, the window shows **Reconnecting...** and retries after 250 ms, 500 ms, 1 second and 2 seconds. Each attempt has up to 5 seconds to restore the same running session. Read-only viewers stay read-only. Input during the outage is discarded. Check the restored screen before repeating a command.

Switching remote tabs and opening Tree require a fresh session list. If the manager cannot answer within two seconds, the viewer stays on the current tab. This can happen even when the display connection works. Retry the shortcut when the host responds.

Closing the window or detaching cancels retries. Releasing remote tabs can take up to two seconds per tab. If SSH is still down, the CLI saves failed releases. Run `n2t --host dev list` once connectivity returns to retry cleanup and check which sessions survived. Use `n2t --host dev attach ID` to rejoin one. Automatic recovery never relaunches an app.

### Folder terminals

Press **Ctrl+Space**, then **f**, or run `n2t picker --folders`. Type to filter, use ↑/↓ to select, then press Enter. Esc cancels. The picker searches the active host’s home directory, Documents, code, .config, Downloads and uni, including one level of subdirectories. To replace the roots, add `folder_roots = {"~/code", "~/projects", "/srv/work"}` to the table returned by your local `cli.lua`. The SSH host expands `~` for remote sessions.

Selecting a folder pins and switches to an existing managed terminal launched there, even if its shell has since changed directory. Otherwise n2t starts a persistent terminal there. The session name comes from the folder name with dots replaced by underscores. Collisions and numeric names get a suffix such as `-2`. Symlinks to the same directory share a terminal.

### Files

Run `build/n2t files DIR` or `build/n2t --host dev files DIR`. Files reads the directory on the selected host. Move with ↑/↓ to preview the selection. Press → to expand a folder and → again to select its first child. Press ← to collapse the folder or select the parent. Enter makes a folder the new root. Alt+↑ moves the root up one level.

Type to fuzzy-search filenames in the expanded tree. Search ignores case. Ctrl+U clears the query. Ctrl+R reloads the directory.

### tmux settings

The [tmux profile](../contrib/tmux.lua) maps the prefix and folder roots from `tmux.conf` and `tmux-session-dispensary.sh`. Both already match n2t defaults. To combine it with the [Foot profile](../contrib/foot.lua), put `prefix`, `folder_roots` and `term` in the same returned table.

Tabs are numbered from one, renumber on close and appear at the top. The terminal supports truecolor, mouse and focus events. The shared Gogh palette and tab styling are built in. Hyprland manages desktop shortcuts and Neovim keeps its own mappings.

The profile does not import pane splitting, pane navigation, status formatting, vi copy mode, shell clipboard commands, fzf options or the script’s Neovim directory sync. If you run tmux inside n2t, use a different outer prefix such as `n2t --prefix C-b term` so Ctrl+Space reaches tmux.

### Terminal settings

The native interface uses the `term` profile for text throughout the window, including Neovim, tabs, dialogs, All, Running and both Tree views. The defaults are a 16 px monospace font and 10 × 20 px cells. Set `font_path` and `font_size` for the local viewer and `cell_w` and `cell_h` for layout. The [shared grid](../plugins/imgui/n2t_grid.h) also sizes app controls. Web pages, document pixels, images and drawing canvases keep their own scale.

[This sample profile](../contrib/foot.lua) maps Foot’s Iosevka NFM and Gogh settings to the `term` table in `~/.config/n2t/cli.lua`. Merge the table into an existing config or copy the sample if you have none. The font path is local to the viewer. For a configured `-Regular.ttf` or `-Regular.otf` file, the viewer looks for the same family’s `-Bold` file alongside it and otherwise uses synthetic bold. The sample rounds 22 pt at 96 DPI to 29 pixels. If you change the font or size, adjust `cell_w` and `cell_h` to match its pixel dimensions.

New terminals use the configured grid, scrollback limit (zero disables history) and selection colors (foreground/background). Explicit terminal or Neovim cell flags override the grid for that app. The viewer controls the font and hides the pointer while typing when `hide_mouse` is enabled. New windows read the current profile. Removing a font or pointer setting restores its default in new windows. Running apps keep their cell dimensions on reattach. After a grid change, start new sessions to match the new window.

### Building text controls

For C plugins, [`n2t_ui.h`](../plugins/imgui/n2t_ui.h) exposes immediate-mode widgets linked through `libn2t.a`. Pass zero for both cell dimensions to `n2t_ui_init` to use the launch profile. For custom layouts, read `n2t_grid_env()` once at startup, use the same grid for drawing and hit testing, and emit labels with `n2t_grid_text`. The renderer chooses the font size. [UI tests](../tests/test_ui.c) show the input and drawing sequence.

See the [v0.2 release checklist and limits](../ROADMAP.md#v02-release-checklist) and [roadmap](../ROADMAP.md).

## Development and verification

The CLI, session supervisor, tab coordinator and picker dispatcher build into one C++17 executable. It uses JsonCpp for the existing JSON RPC over local sockets and SSH, and the C SDK for server access. The executable finds its helpers beside itself. Deploy `n2t_config.lua` alongside it on each host. Optional trusted settings still come from `n2t/cli.lua` under the user's configuration directory. Local tab transfers pass the open manager connection to the receiving window so a coordinator exit also releases hidden tabs.

The [wire schema](../protocol/n2t.json) generates C, Lua and Zig bindings. `make gen` needs Lua 5.3 or later and jq. Use `tools/n2t-gen --lang lua protocol/n2t.json --check` to check a single binding without writing. The [Lua demo](../plugins/demo/demo_lua.lua) accepts `--connect unix:///path` or `--connect tcp://host:port` and an optional `--session ID`. Its blocking client requires LuaSocket with Unix socket support. Record codecs use only Lua's standard library. See [the binding tests](../tests/test_bindings.lua) for examples.

| Command | Coverage |
| --- | --- |
| `make test` | Native unit suites and CLI policy tests |
| `make test-clean` | Simulate cleanup and check that the build root and `dist` are excluded |
| `make test-gen` | Generated files, invalid schemas, Lua framing and Zig round trips |
| `make smoke` | Live plugins and terminal recovery with LuaSocket, Typst and optional Neovim |
| `make smoke-cli smoke-continue` | Process lifetime, persistence, reconnect and history |
| `make smoke-picker smoke-tabs smoke-readonly smoke-terminal` | Interactive viewer behavior under Xvfb |
| `make smoke-multiview` | Two writers and a read-only viewer share a named terminal under Xvfb |
| `make smoke-tabs-wayland smoke-terminal-wayland smoke-viewer-close` | Nested Qt Wayland compositor and viewer loss |
| `make smoke-ssh-cli smoke-bridge` | Local OpenSSH over pipes and bridge replay |
| `make smoke-web` | Sandboxed CEF with a loopback page |
| `make benchmarks test-bench-native` | [Native workloads](../tools/bench/native/README.md) and archived results |

Pass `BUILD_DIR` and `TEST_DIR` on the Make command line for a private build. Use the same overrides for cleanup. `make clean` removes listed outputs, including generated subdirectories, and leaves `build/dist` in place. The original release files are currently missing. See [packaging](packaging.md) before creating a new archive.

The desktop smoke runner needs X11 and Xtst development files and Xvfb. Wayland checks use Qt 6 QML and Qt Wayland Compositor. The SSH fixture uses local OpenSSH client and server binaries with temporary keys. The benchmark build also needs OpenSSL libcrypto and zlib development files. The codec comparison uses pdftoppm and ImageMagick.


## License

GNU General Public License v3.0 — see [LICENSE](../LICENSE).
