# n2t guide

A networked graphical environment. A C server retains surfaces and sessions, apps send draw commands and raster tiles, and SDL3 viewers render them locally or over SSH.

This guide covers the current build. The [product vision](product.md) and the full tree’s [migration plan](../ROADMAP.md#product-migration) describe future behavior. In particular, automatic plugin discovery, a replaceable desktop and the proposed `n2t gui` command are planned work.

## Quick start

Build and run on Linux with GNU Make, C and C++17 compilers, pkg-config, Zig 0.17.x for Ghostty, and development packages for JsonCpp, Lua, LZ4, Zstd, libsodium, SDL3, SDL3_ttf, libpng, Poppler GLib and Cairo. Unicode support ships with the source. Install Fontconfig development files for automatic font fallback in native windows. Use a source path without spaces because the default build passes unquoted paths to Zig and the compiler.

The CLI uses the `lua` executable for optional configuration. The native picker reuses the SDL3 viewer libraries. Install Neovim to use the `nvim` app. Keep the programs, `n2t_config.lua` and Ghostty shared library in place after building.

```sh
make -j4 programs
build/n2t
build/n2t term --name work
build/n2t list
build/n2t attach work
```

Bare `n2t` or `n2t picker` opens All in `n2t-gui`. When you choose an app or session, it takes the picker’s place in the same window. Launching an app starts the local server and supervisor as needed. Managed app tabs support `term`, `nvim`, `files`, `image`, `pdf`, `web`, `layout`, `board`, `launcher` and `demo`. Run `build/n2t APP --help` for app arguments.

The CLI currently lists a fixed set of apps. Installing another executable beside it does not add a picker entry. A listed app whose executable is missing will fail when launched. An independent program can already use the [client API](../libn2t/n2t_client.h) or the [wire schema](../protocol/n2t.json) to produce surfaces. Joining the managed catalog is a separate capability.

For a local terminal with the default picker, the executable set is `n2t`, `n2t-server`, `n2t-gui` and `n2t-term`, plus runtime libraries and a shell. The viewer contains the managed picker. The separate `n2t-picker` program can run as a plugin or open its own window. Neither the CLI alone nor an arbitrary copy of the build directory is a portable installation.

Run `n2t -c` or `n2t --continue` to reopen the last viewer recorded by a close or detach on this host. It reconnects to live sessions, restores saved tab groups and can relaunch a closed temporary app with its original options and working directory. A relaunched app starts with fresh process state. Apps you explicitly stopped stay stopped. History records the viewer’s prefix and read-only setting and lasts until the runtime directory is cleared.

With [CEF and a working Chromium sandbox](../plugins/web/README.md), choose **Web browser** in the picker or run `build/n2t web example.org`. Addresses without a scheme use HTTPS. Include `http://` for a plain HTTP server. Add `--no-shm` to send raster tiles over the connection instead of using local shared memory.

`n2t --name work` (or `n2t --name=work`) is shorthand for `n2t launcher --name work`. Choosing an app closes the launcher tab. The named session stays available to reattach by default. Use `--temporary` to override this.

### Tabs and picker

The tab workflow puts independent app sessions in one SDL window. When there is room, the window shows a tab strip. A background highlight marks the active tab. Labels stay the same when you switch tabs. The viewer renders one app at a time while the other apps keep running. Tab groups have no pane splits.

Press and release **Ctrl+Space**, then press a command key within three seconds. The title and tab strip stay in place while the viewer waits. Use `--prefix C-b` to change the prefix.

| Key | Action |
| --- | --- |
| ? | Show the current app’s n2t commands |
| Space, w | Open All or Running in a temporary tab |
| s | Open Session Overview in this window |
| c, Shift+c | Open a terminal tab or a separate terminal window |
| f | Open Folders in a temporary tab and choose a terminal directory |
| n, p, 1–9 | Select the next, previous, or numbered tab |
| Shift+p | Toggle persistence for the active app |
| x | Ask to stop the active app in the current window |
| Shift+d | Detach only the active tab and keep it running |
| d | Detach the window and pin all its apps |

**Shortcut help** follows the current app and the configured prefix. Scroll with j/k, ↑/↓, Page Up/Down or the mouse wheel. Press Esc or q to dismiss it. The list covers n2t commands. Programs running inside the terminal, Neovim and web pages handle their own shortcuts.

A **◆** beside a tab name means the session is persistent. The same diamond appears in green on Overview cards. Press the prefix then **Shift+p** to toggle it.

When you press the prefix followed by **x**, the viewer asks before stopping the active app for all viewers. **Cancel** is selected by default. Press **y** or **Y** to stop, or **n**, **N** or Esc to cancel. You can also select a button with ← or → and press Enter, or click either button.

A read-only viewer ignores **Shift+p**, **x**, **Shift+d** and **d** after the prefix. Use the window’s normal close control to leave.

Press **Ctrl+Space**, release both keys, then press **Space** to open **All** alongside the current app. Esc returns to that app. Choosing a result closes the picker and opens or focuses the selected app. A failed launch leaves the picker open.

Type immediately to filter the **All**, **Running** and **Folders** lists. Esc clears the query or closes an empty picker. The Launcher plugin, Files and Session Overview start in navigation mode. Press **/** there to search. While search is open, printable keys such as h, j, k, l and / enter text. Ctrl+U clears the query. Esc exits search in the overview and plugins.

**All** searches apps and sessions. **Running** (`n2t picker --running`) lists sessions only. In picker menus, Ctrl+N moves down and Ctrl+P moves up. The arrow keys and Ctrl+J/K also work.

Press **Enter** to launch the selected app with defaults or attach to an existing session. With an empty query, press **Backspace** on an app to set its session name, working directory or other launch options. Move between fields with Tab or Ctrl+N/P. Press Enter to launch or Esc to go back. In search and text fields, Backspace deletes the previous character.

Every app can start without arguments from the CLI or picker. Image and PDF open a prompt for a file path, Web asks for a URL and Layout asks for a specification using existing surface IDs in the same session. Enter submits, Ctrl+U clears the field and Esc closes the prompt. File paths refer to the app host. Supply the argument at launch to open the content directly.

**Session Overview** zooms out to show the current window’s tabs, saved groups and other sessions in rows. Open it with the prefix followed by **s**. The current tab starts with a highlighted border. Use ↑/↓ or k/j to move between rows and ←/→ or h/l to move between tabs. Enter opens the focused tab in the same window. You can also click to focus or double-click to open. Esc returns to the previous app. To open a separate viewer from a shell, run `n2t picker --overview`. The old `--tree` flag is an alias.

With search closed, use these keys on the focused card.

| Key | Action |
| --- | --- |
| g / Shift+g | Focus the first / last tab in this row |
| Shift+h / Shift+l | Move the tab left / right |
| Shift+j / Shift+k | Move the tab into the row below / above |
| r | Enter a new session name, then Enter to save or Esc to cancel |
| p | Pin or unpin the session |
| d | Detach this tab from the current window and keep its session running |
| x | Ask to stop this session for everyone. Press y to confirm or Esc to cancel |

Moving a tab into **This window** attaches it. Moving it out keeps the session running and pins it. If this window is the only row and has several tabs, Shift+j moves the selected tab into **Other sessions**. Reordering other sessions lasts for this window. Saved groups retain their order for reattachment. Renaming preserves the session’s persistence setting and running process. Names can include dots and slashes.

The focused preview stays centered as you move, even at the first or last tab or group. The edges show roughly a third of each neighboring preview, with adjacent tabs on the left and right and adjacent groups above and below. An edge stays empty if there’s no neighbor in that direction. The session total stays in the corner. Search shows matches out of that total.

The overview shows up to nine live read-only previews. Previews use the viewer’s terminal fonts and scale each scene into its card without sending input or resizing the app. This works locally and over SSH. A card remains selectable if its preview is unavailable.

Press / or Ctrl+F to search. While editing, ←/→ move the caret and ↑/↓ change groups without leaving search. F5 reloads sessions. Ctrl+Shift+P toggles persistence (◆), and Ctrl+Delete asks before stopping the focused session. Read-only viewers can search, navigate and open sessions in read-only mode.

### Persistence and SSH

Today the local CLI coordinates tabs, reads the local CLI profile and supplies the picker to the SDL viewer. SSH runs the selected app on the destination host. In the [planned remote experience](product.md#remote-use-and-collaboration), desktop controls and mappings also run on the destination. Sharing a running app will continue to allow independent navigation.

If you used the retired system monitor, remove its `monitor` entry from the `persistent` table in `cli.lua`. The CLI rejects unknown app names.

Sessions launched with an explicit name, local Neovim and whiteboard sessions, and remote sessions are persistent by default. Other local apps are temporary by default. Use `-p` or `--persistent` to keep a session running, `--temporary` to override a default, or `--detach` to launch a persistent session without a viewer.

Closing the last viewer normally stops a temporary app immediately. Deliberate detach pins every app in the window. If the supervisor detects loss of the last viewer, including a managed GUI killed by `SIGTERM`, you have 30 seconds to reattach to a temporary app. Only close and detach record the viewer’s exit in continuation history. Change the grace period with `--timeout SECONDS` at launch. `n2t list` shows each session’s lifetime and any remaining grace time. `n2t list --json` includes `expires_in` in seconds during the countdown.

Configure defaults in `$XDG_CONFIG_HOME/n2t/cli.lua` (normally `~/.config/n2t/cli.lua`). Persistence keeps processes alive in memory while the server and supervisor run. After detaching a group, attach to one of its sessions to reopen the surviving tabs when available.

All-digit names are reserved for session IDs. Use `list --json`, `attach ID_OR_NAME [--read-only]`, `pin ID_OR_NAME [--name NAME]`, `unpin ID_OR_NAME`, `toggle ID_OR_NAME` or `stop ID_OR_NAME` to manage sessions. Use `server start|status|stop` to manage the server. `shutdown` is an alias for `server stop`.

Run **`build/n2t connect`** locally to open the remote picker. Keep `n2t-connect` next to `n2t` and install the OpenSSH client. The remote host needs a matching build with `n2t` and `n2t-bridge` on its noninteractive PATH. App paths refer to the remote host. Tabs share one host per window.

1. Enter your SSH username, press Tab, enter the hostname or SSH alias and press Enter.
2. If OpenSSH asks about a new host, compare the fingerprint with one obtained independently from the host administrator. Use Page Down to read a long prompt. Cancel is selected by default. Only after a match, press Tab then Enter to approve. Press Esc to cancel.
3. If prompted, enter your password or key passphrase in the masked window. The local helper sends the answer directly to OpenSSH. A key or agent may sign you in without a prompt.

The picker and its viewers reuse a private SSH connection for that exact `user@host`. OpenSSH checks your configured host keys. New approvals last only for this run, even if OpenSSH reports that it permanently added a key. On exit, the command closes the connection and removes its temporary files. If the connection drops and batch authentication fails, run `n2t connect` again.

The current native viewer and overview previews automatically request lossless Zstd compression for large draw lists over SSH. Both the server and the receiving viewer or preview must support `DRAW_ZSTD`. A server or receiver from the frozen private beta keeps the connection on raw draw lists. A beta terminal can still supply draws for compression by a current server. Small lists and direct Unix connections stay raw. This works independently of OpenSSH compression.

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

By default, SSH viewers require explicit release. A lost acquisition reply or a coordinator crash before release can leave a temporary app running indefinitely. To recover from these losses, set `N2T_SSH_LEASES=1` on the client when starting a window. Older clients, remote helpers or supervisors still require explicit release.

**Enable this only if SSH has spare command channels while the display is connected.** The client confirms each negotiated lease and renews it every 10 seconds, including for hidden tabs. After 45 seconds without renewal, the supervisor counts that viewer as lost. If it was the last viewer, a temporary app stops after its additional `--timeout` grace period unless you reattach, even if the display still works.

Once SSH reports a lost connection for an active managed tab, the window shows **Reconnecting...** and retries after 250 ms, 500 ms, 1 second and 2 seconds. Each attempt has up to 5 seconds to restore the same running session. Read-only viewers stay read-only. Input typed on the reconnect screen is discarded. Input sent before SSH detects the outage can still reach the app. Check the restored screen before repeating a command.

If a silent network outage leaves the viewer waiting, consider setting `ServerAliveInterval 5` and `ServerAliveCountMax 3` in the relevant SSH host block. These settings apply when the SSH connection is established. Short intervals can disconnect a slow but working link.

Switching remote tabs and opening the overview require a fresh session list. If the manager cannot answer within two seconds, the viewer stays on the current tab. This can happen even when the display connection works. Retry the shortcut when the host responds.

Closing the window or detaching cancels retries. Releasing remote tabs can take up to two seconds per tab. If SSH is still down, the CLI queues failed releases. Run `n2t --host dev list` once connectivity returns to retry cleanup and check which sessions survived. A queued close or detach can save `--continue` history if its viewer lease still exists and no history for that host was written since the lease opened. Use `n2t --host dev attach ID` to rejoin a surviving session. Automatic recovery never relaunches an app.

### Fixed-size sessions

Start `build/n2t-server --resize-policy fixed` to keep the session canvas at its original size for everyone. Each viewer fits the canvas into its own window, preserves its aspect ratio and centers it between any unused margins. Clicks and scrolling in the margins do not reach the app.

To fit one viewer without asking the app to resize, run `build/n2t-gui --session NAME --resize-policy fixed` against an existing session. Other viewers can still change the canvas size if the server allows it. The server's default `active` policy follows the active viewer. Its `min` policy uses the smallest reported width and height independently.

### Folder terminals

Press **Ctrl+Space**, then **f**, or run `n2t picker --folders`. Type to filter, use ↑/↓ to select, then press Enter. Esc cancels. The picker searches the active host’s home directory, Documents, code, .config, Downloads and uni, including one level of subdirectories. To replace the roots, add `folder_roots = {"~/code", "~/projects", "/srv/work"}` to the table returned by your local `cli.lua`. The SSH host expands `~` for remote sessions.

Selecting a folder reuses a managed terminal launched there without changing its pin state, even if the shell has since changed directory. New folder terminals use the usual `term` settings. By default they are temporary locally and persistent over SSH.

**To keep shell jobs running in a temporary local folder terminal**, pin it (prefix then **Shift+p**) or detach (prefix then **d**) before closing the last viewer.

New folder terminals keep the folder name, including dots. Collisions and numeric names get a suffix such as `-2`. Symlinks to the same directory share a terminal.

### Files

Run `build/n2t files DIR` or `build/n2t --host dev files DIR`. Files reads the directory on the selected host. Move with ↑/↓ to preview the selection. Press → to expand a folder and → again to select its first child. Press ← to collapse the folder or select the parent. Enter makes a folder the new root. Alt+↑ moves the root up one level.

Use h/j/k/l like ←/↓/↑/→. Press / to fuzzy-search filenames in the expanded tree. Search ignores case. Ctrl+U clears the query. Ctrl+R reloads the directory.

### tmux settings

The [tmux profile](../contrib/tmux.lua) maps the prefix and folder roots from `tmux.conf` and `tmux-session-dispensary.sh`. Both already match n2t defaults. To combine it with the [Foot profile](../contrib/foot.lua), put `prefix`, `folder_roots` and `term` in the same returned table.

Tabs are numbered from one, renumber on close and appear at the top. The terminal supports truecolor, mouse and focus events. The shared Gogh palette and tab styling are built in. Hyprland manages desktop shortcuts and Neovim keeps its own mappings.

The profile does not import pane splitting, pane navigation, status formatting, vi copy mode, shell clipboard commands, fzf options or the script’s Neovim directory sync. If you run tmux inside n2t, use a different outer prefix such as `n2t --prefix C-b term` so Ctrl+Space reaches tmux.

### Terminal settings

The native interface uses the `term` profile for text throughout the window, including Neovim, tabs, dialogs, All, Running and Session Overview. The defaults are a 16 px monospace font and 10 × 20 px cells. Set `font_path` and `font_size` for the local viewer and `cell_w` and `cell_h` for layout. The [shared grid](../plugins/imgui/n2t_grid.h) also sizes app controls. Web pages, document pixels, images and drawing canvases keep their own scale.

[This sample profile](../contrib/foot.lua) maps Foot’s Iosevka NFM and Gogh settings to the `term` table in `~/.config/n2t/cli.lua`. Merge the table into an existing config or copy the sample if you have none. The font path is local to the viewer. For a configured `-Regular.ttf` or `-Regular.otf` file, the viewer looks for the same family’s `-Bold` file alongside it and otherwise uses synthetic bold. The sample rounds 22 pt at 96 DPI to 29 pixels. If you change the font or size, adjust `cell_w` and `cell_h` to match its pixel dimensions.

New terminals use the configured grid, scrollback limit (zero disables history) and selection colors (foreground/background). Explicit terminal or Neovim cell flags override the grid for that app. The viewer controls the font and hides the pointer while typing when `hide_mouse` is enabled. New windows read the current profile. Removing a font or pointer setting restores its default in new windows. Running apps keep their cell dimensions on reattach. After a grid change, start new sessions to match the new window.

### Building text controls

For C plugins, [`n2t_ui.h`](../plugins/imgui/n2t_ui.h) exposes immediate-mode widgets linked through `libn2t.a`. Pass zero for both cell dimensions to `n2t_ui_init` to use the launch profile. For custom layouts, read `n2t_grid_env()` once at startup, use the same grid for drawing and hit testing, and emit labels with `n2t_grid_text`. The renderer chooses the font size. [UI tests](../tests/test_ui.c) show the input and drawing sequence.

The [roadmap](../ROADMAP.md) and its [v0.2 release checklist and limits](../ROADMAP.md#v02-release-checklist) are available only in the full source tree.

## Development and verification

The CLI, session supervisor, tab coordinator and picker dispatcher build into one C++17 executable. It uses JsonCpp for the existing JSON RPC over local sockets and SSH, and the C SDK for server access. The executable finds its helpers beside itself. Deploy `n2t_config.lua` alongside it on each host. Optional trusted settings still come from `n2t/cli.lua` under the user's configuration directory. Local tab transfers pass the open manager connection to the receiving window so a coordinator exit also releases hidden tabs.

The [wire schema](../protocol/n2t.json) generates C, Lua and Zig bindings. `make gen` needs Lua 5.3 or later and jq. Use `tools/n2t-gen --lang lua protocol/n2t.json --check` to check a single binding without writing. The [Lua demo](../plugins/demo/demo_lua.lua) accepts `--connect unix:///path` or `--connect tcp://host:port` and an optional `--session ID`. Its blocking client requires LuaSocket with Unix socket support. Record codecs use only Lua's standard library. See [the binding tests](../tests/test_bindings.lua) for examples.

| Command | Coverage |
| --- | --- |
| `make test` | Native unit suites, SDL shortcuts and CLI policy tests |
| `make test-clean` | Simulate cleanup and check that the build root and `dist` are excluded |
| `make test-gen` | Generated files, invalid schemas, Lua framing and Zig round trips |
| `make smoke` | Live plugins and terminal recovery with LuaSocket, Typst and optional Neovim |
| `make smoke-cli smoke-continue` | Process lifetime, persistence, reconnect and history |
| `make smoke-picker smoke-tabs smoke-readonly smoke-terminal` | Interactive viewer behavior under Xvfb |
| `make smoke-multiview` | Two writers and a read-only viewer share a named terminal under Xvfb |
| `make smoke-tabs-wayland smoke-terminal-wayland smoke-viewer-close` | Nested Qt Wayland compositor and viewer loss |
| `make smoke-ssh-cli smoke-bridge` | Local OpenSSH over pipes and bridge replay |
| `make smoke-ssh-loss` | OpenSSH reconnect after 100% packet loss on private loopback. Requires Linux user and network namespaces, iproute2 and netem |
| `make smoke-web` | Sandboxed CEF with a loopback page |
| `make benchmarks test-bench-native` | [Native workloads](../tools/bench/native/README.md) and archived results |

Pass `BUILD_DIR` and `TEST_DIR` on the Make command line for a private build. Use the same overrides for cleanup. `make clean` removes listed outputs, including generated subdirectories, and leaves `build/dist` in place. The original release files are currently missing. Before creating a new archive, see the [packaging notes](packaging.md), available only in the full source tree.

The desktop smoke runner needs X11 and Xtst development files and Xvfb. Wayland checks use Qt 6 QML and Qt Wayland Compositor. The SSH fixture uses local OpenSSH client and server binaries with temporary keys. The benchmark build also needs OpenSSL libcrypto and zlib development files. The codec comparison uses pdftoppm and ImageMagick.


## License

GNU General Public License v3.0 — see [LICENSE](../LICENSE).
