# n2t guide

A networked graphical environment. A C server retains surfaces and sessions, apps send draw commands and raster tiles, and SDL3 viewers render them locally or over SSH.

This guide covers the current build. See the [product vision](product.md) for design goals and the [roadmap](../ROADMAP.md) for active work.

## Quick start

Build and run on Linux with GNU Make, C and C++17 compilers, pkg-config, Zig 0.17.x for Ghostty, and development packages for JsonCpp, Lua, LZ4, Zstd, libsodium, SDL3, SDL3_ttf, libpng, Poppler GLib and Cairo. Unicode support ships with the source. Install Fontconfig development files for automatic font fallback in native windows. Use a source path without spaces because the default build passes unquoted paths to Zig and the compiler.

The full tarball includes Ghostty. In Git, run `git submodule update --init thirdparty/ghostty` if Git tracks both `.gitmodules` and the gitlink. Otherwise, follow the [standalone libghostty-vt setup](../CONTRIBUTING.md#build-and-test).

For `n2t-source.zip`, [record the snapshot](../CONTRIBUTING.md#record-the-snapshot) first. From the extracted source directory, download and extract libghostty-vt 1.1.0.

```sh
mkdir -p thirdparty/ghostty
curl -fL https://release.files.ghostty.org/libghostty-vt/1.1.0/libghostty-vt-1.1.0.tar.gz \
  | tar -xz --strip-components=1 -C thirdparty/ghostty
```

The CLI uses the `lua` executable for optional configuration. The native picker reuses the SDL3 viewer libraries. Install Neovim to use the `nvim` app. Keep the programs, `n2t_config.lua` and Ghostty shared library in place after building.

```sh
make -j4 programs
build/n2t
build/n2t term --name work
build/n2t list
build/n2t attach work
```

Bare `n2t`, `n2t gui` and `n2t picker` open the local viewer. The standard SDL viewer starts in **All**. Choose an app or session to open it in the same window. Run `n2t APP --help` for launch arguments.

Standard SDL (`n2t` / `n2t-sdl`) defaults to Protocol 1.2 desktop output. The destination runs `n2t-tabs`, `n2t-picker` and `n2t-commands --route`.

- `n2t plugins` lists discovered plugins and diagnostics. With `--host dev`, it shows the destination catalog and local viewers. Use `n2t plugins --viewers` to list just the local viewers and `n2t gui --viewer sdl` to select the SDL viewer.
- Launching an app starts the server as needed. Use `n2t server status`, `n2t server start` or `n2t server stop` to manage it. `n2t shutdown` also stops the server and its apps. For a foreground server, run `n2t server run` locally.
- Use [continuation](#continuation) to return to a session. **Pin or detach before closing** if you need to keep a temporary app’s live work.

With [CEF and a working Chromium sandbox](../plugins/web/README.md), choose **Web browser** in the picker or run `build/n2t web example.org`. Addresses without a scheme use HTTPS. Include `http://` for a plain HTTP server. Add `--no-shm` to send raster tiles over the connection instead of using local shared memory.

### Configuration

Run these commands on the host whose CLI settings you want to configure.

- `n2t config path` prints the path to `cli.lua`, normally `~/.config/n2t/cli.lua`.
- `n2t config default` prints the default Lua configuration without writing a file.
- `n2t config init [--force]` creates the directory and writes the defaults to that path. Use `--force` only to replace an existing file. It overwrites all custom settings.

### Wayland apps and favorites

Run `n2t wl <cmd...>` on the app host to open a persistent tab. Put tab options before the command. Use `--` to separate the app and its arguments from bridge options.

To run Firefox inside and outside n2t at the same time, create a dedicated profile once on the app host. Use it only inside n2t so the two instances never compete for the same profile lock.

```sh
firefox -CreateProfile n2t  # Run once
build/n2t wl -- firefox --no-remote -P n2t
build/n2t wl --width 1280 --height 720 -- chromium --ozone-platform=wayland
```

The [`n2t-wl` plugin](../plugins/wl/wl.n2t.json) gives the child a private `WAYLAND_DISPLAY`, unsets `DISPLAY` to prevent fallback to X11 on `:0`, and sets `LIBGL_ALWAYS_SOFTWARE=1` in software mode. For X11-only apps, use `n2t x11` or set `backend = "x11"` in a favorite.

The bridge handles popup menus, subsurfaces, keyboard and pointer input, resizing and automatic tab titles. A focused writable viewer can exchange UTF-8 text with the session clipboard. Stopping the session terminates the child process group.

To add favorites, merge these fields into the table returned by `~/.config/n2t/cli.lua` on the destination. Use an argument list for a simple shortcut or a full table for a custom label, environment, persistence and initial size.

```lua
return {
  apps = {
    helium = { "helium" },
    zathura = { "zathura" },
    vlc = { cmd = { "vlc" }, background_fps = false },
    xeyes = { backend = "x11", cmd = { "xeyes" }, background_fps = 0 },
    browser = {
      name = "Firefox",
      cmd = { "firefox", "--no-remote", "-P", "n2t" },
      env = { MOZ_ENABLE_WAYLAND = "1" },
      persistent = true,
      width = 1280,
      height = 720,
    },
  },
  discover_desktop_apps = false,
}
```

Wayland and X11 apps default to `background_fps = 2` when unfocused. Set a favorite’s limit to an integer from 1 to 60 fps, use `0` to pause frames while the app keeps running, or use `false` to disable throttling for music or streaming apps. For a single launch, pass `--background-fps N` or `--no-throttle` before the command.

```sh
build/n2t x11 --background-fps 0 -- xeyes
build/n2t wl --no-throttle -- vlc
```

Save to reload the launcher live. Press `<leader>Space` to find favorites in **All**, or run `n2t <app-id>` (for example, `n2t helium` or `n2t browser`). To bypass the matching favorite and run the executable directly, use `n2t wl -- helium`. A local favorite is temporary by default. Set `persistent = true` as in the `browser` example to keep it running after the last viewer closes.

Set `discover_desktop_apps = true` to include installed `.desktop` apps in **All**. Discovery is off by default.

The build detects `wayland-server`, `wayland-protocols`, `xkbcommon` and `pixman-1` and uses `wayland-scanner`. The [integration test](../tests/test_wl.c) also needs `wayland-client`.

### Private installations

For a headless host, run `make core` and keep `n2t`, `n2t-server`, `n2t-bridge` and `n2t_config.lua` together. Check the service with `n2t server start`, `n2t server status` and `n2t server stop`. Install a viewer on the machine displaying the session.

For a relocated desktop, run `make programs`. Copy the core files, sibling `n2t-*` programs, staged `plugins/` directory and `ghostty-vt/lib/libghostty-vt.so*` together, preserving relative symlinks. Export `N2T_PLUGIN_PATH="$prefix/plugins"` with the absolute installation prefix before starting the service. Run `"$prefix/n2t" plugins` to check the selected paths. The verified bundle also works without web and PDF.

The external examples require Python 3. To try the [counter](../examples/external-app/README.md), [picker](../examples/external-picker/README.md) and [viewer](../examples/external-viewer/README.md), install their executables in `${XDG_DATA_HOME:-$HOME/.local/share}/n2t/plugins/` and check for `counter`, `alt-picker` and `alt-viewer` in the listing. Installing `alt-picker` demonstrates discovery. Standard SDL uses the destination’s `n2t-picker`. Installing `alt-viewer` alongside `sdl` makes automatic viewer selection ambiguous, so pass `--viewer sdl` or set `viewer = "sdl"` in `~/.config/n2t/cli.lua`.

### Tabs and picker

The tab workflow puts independent app sessions in one SDL window. When there is room, the window shows a tab strip. A background highlight marks the active tab. Click a tab to switch to it, or drag and drop it along the bar to reorder tabs. Labels stay the same when you switch tabs. The viewer renders one app at a time while the other apps keep running. Tab groups have no pane splits.

With SDL 3.4+, pinch on the touchpad to zoom in apps that support Ctrl+scroll.

By default, **Leader** means **Ctrl+Space**. Press and release it, then press a command key within three seconds. Use `--prefix C-b` to change the prefix.

| Key | Action |
| --- | --- |
| ? | Request Help |
| Space, w | Open All or Running |
| s | Open the text tree session picker |
| o | Open graphical Overview in this window |
| c, Shift+c | Open a terminal tab or a separate terminal window |
| f | Open Folders and choose a terminal directory |
| n, p, 1–9 | Select the next, previous, or numbered tab |
| Shift+p | Toggle persistence for the active app |
| x | Ask to stop the active app in the current window |
| Shift+d | Detach only the active tab and keep it running |
| d | Detach the window and pin its writable apps |

Configure shortcuts on the destination in `$XDG_CONFIG_HOME/n2t/cli.lua` (normally `~/.config/n2t/cli.lua`). This example changes the leader to Ctrl+B, moves new tab to **t** and disables single-tab detach.

```lua
return {
    leader = "C-b",
    mappings = {
        ["desktop.tab.new"] = "t",
        ["desktop.tab.detach"] = false,
    },
}
```

Unspecified commands keep their defaults. Use `false` or `""` to disable a binding. The shortcut examples in this guide assume defaults.

Standard SDL still lacks dynamic desktop window titles and a visible **Leader+?** overlay. Use the table above for default shortcuts.

A **◆** beside a tab name means the session is persistent. The same diamond appears in green on Overview cards. Press the prefix then **Shift+p** to toggle it.

Press **Leader+x** to request confirmation on the destination desktop. Press **y** to stop the active app for all viewers or Esc to cancel.

Server-hosted `n2t-commands` and `n2t-picker` accept a stop confirmation only after the viewer sends `FRAME_ACK` for the prompt on its private desktop UI.

A read-only viewer ignores **Shift+p**, **x**, **Shift+d** and **d** after the prefix. Use the window’s normal close control to leave.

Press **Ctrl+Space**, release both keys, then press **Space** to open **All** alongside the current app. Esc returns to that app. Choosing a result closes the picker and opens or focuses the selected app. A failed launch leaves the picker open.

Type immediately to filter the **All**, **Running** and **Folders** lists. Esc clears the query or closes an empty picker. Files and Session Overview start in navigation mode. Press **/** there to search. While search is open, printable keys such as h, j, k, l and / enter text. Ctrl+U clears the query. Esc exits search in the overview and Files.

**All** searches apps and sessions. **Running** (`n2t picker --running`) lists sessions only. In picker menus, Ctrl+N moves down and Ctrl+P moves up. The arrow keys and Ctrl+J/K also work.

Press **Enter** to launch the selected app with defaults or attach to an existing session. With an empty query, press **Backspace** on an app to set its session name, working directory or other launch options. Move between fields with Tab or Ctrl+N/P. Press Enter to launch or Esc to go back. In search and text fields, Backspace deletes the previous character.

Bundled apps can start without arguments from the CLI or picker. Discovered apps can require arguments, such as the [counter](../examples/external-app/README.md) label. Image and PDF open a prompt for a file path and Web asks for a URL. Enter submits, Ctrl+U clears the field and Esc closes the prompt. File paths refer to the app host. Supply the argument at launch to open the content directly.

Use `<leader>s` for the text tree session picker and `<leader>o` for graphical Overview. Builds that still bind both keys to Overview have the earlier shortcut layout.

**Session Overview** zooms out to show the current window’s tabs, saved groups and other sessions in rows. The current tab starts with a highlighted border. Use ↑/↓ or k/j to move between rows and ←/→ or h/l to move between tabs. Enter opens the focused tab in the same window. You can also click to focus or double-click to open. Esc returns to the previous app. To open a separate viewer from a shell, run `n2t picker --overview`. The CLI also accepts `--tree` as an Overview alias.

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

### Independent desktops

Viewers attached to the same app share its content. Each viewer controls its own tab order, focus, Overview, searches, help and confirmations. Switching tabs leaves other viewers where they are. Restoring a group or reconnecting preserves independent navigation. Any future follow mode would require separate opt-in and presenter consent.

### Persistence and SSH

If you used the retired system monitor, remove its `monitor` entry from the `persistent` table in `cli.lua`. Lua checks ID syntax. The catalog reports stale settings for unavailable apps.

Remote sessions and sessions launched with an explicit name are persistent by default. Locally, the same default applies to Neovim, whiteboard and direct launches with `n2t wl` or `n2t x11`. Other local bundled apps default to temporary. Independent apps can request persistence with `default_persistent: true`. Use `-p` or `--persistent` to keep a session running, `--temporary` to override a default, or `--detach` to launch a persistent session without a viewer.

**Normal close.** Closing a window releases every tab, including hidden tabs. Each app keeps running while another viewer remains. Read-only viewers count. Overview previews do not. On the last normal close a temporary app stops immediately, regardless of `--timeout`. A pinned app (◆) stays running without a countdown while the server and supervisor run.

**Detach.** Use **Leader+d** to pin the window’s writable apps and save their tab order. Read-only siblings close normally. Attach to a saved member to reopen surviving pinned members with that member focused. **Leader+Shift+d** detaches only the active tab after confirming its pin. If confirmation fails, the tab stays attached. Other tabs keep their pin states. During an SSH outage, check that remote pins took effect once connectivity returns.

**Viewer loss.** If the supervisor detects loss of the last viewer through a crash, coordinator failure or managed GUI `SIGTERM`, a temporary app gets 30 seconds of grace by default. Set `--timeout SECONDS` at launch, or use zero for immediate expiry. `n2t list --json` shows remaining seconds in `expires_in`. Reattaching during grace clears the countdown and preserves live work. After expiry or app process exit, that work is gone.

Use `n2t attach ID_OR_NAME [--read-only]`, `n2t pin ID_OR_NAME [--name NAME]`, `n2t unpin ID_OR_NAME` or `n2t toggle ID_OR_NAME`. All-digit names are reserved for IDs. **`n2t stop ID_OR_NAME` ends the app for everyone**, including pinned apps.

#### Continuation

Run `n2t -c` or `n2t --continue` for the last recorded writer exit on this host. Use `n2t --host dev -c` for that SSH destination. History retains the effective prefix and lasts until the runtime directory is cleared. A window close or detach records only the active writable tab. Detaching that tab alone records it even if the window stays open.

- If the original launch is live, continuation rejoins it and restores eligible group members. A pinned close, detach or close with another viewer remaining saves no command to rerun.
- Only a writer closing the last view of an active temporary app saves a relaunch recipe. Continuing runs the command again with its saved options and working directory. It gets a new `launch_id` and fresh process state. Commands can repeat side effects.
- A spectator closing the last view stops a temporary app without recording history or a recipe. Viewer loss and grace expiry also save no recipe. **Explicitly stopped apps stay stopped.** Continuation rejects a replacement even if it reuses the same name or ID.

#### SSH connections and recovery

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

Once SSH reports a lost connection for an active managed tab, the window shows **Reconnecting...** and retries after 250 ms, 500 ms, 1 second and 2 seconds. Each attempt has up to 5 seconds to restore the same running session. Recovery checks the session ID, wire name, program, `launch_id` and any negotiated lease token. An expired token requires a fresh attach, even during grace. Read-only viewers stay read-only. Input typed on the reconnect screen is discarded. Input sent before SSH detects the outage can still reach the app. Check the restored screen before repeating a command.

If a silent network outage leaves the viewer waiting, consider setting `ServerAliveInterval 5` and `ServerAliveCountMax 3` in the relevant SSH host block. These settings apply when the SSH connection is established. Short intervals can disconnect a slow but working link.

In the CLI’s non-desktop fallback, switching remote tabs and opening the overview require a fresh session list. If the manager cannot answer within two seconds, the viewer stays on the current tab. This can happen even when the display connection works. Retry the shortcut when the host responds.

Closing the window or detaching cancels retries. Releasing remote tabs can take up to two seconds per tab. If SSH is still down, the CLI queues failed releases. Run `n2t --host dev list` once connectivity returns to retry cleanup and check which sessions survived. A writer’s queued close or detach can save `--continue` history if its viewer lease still exists and no history for that host was written since the lease opened. Check `launch_id` in `n2t --host dev list --json` before using a reused name or ID. Use `n2t --host dev attach ID` to rejoin a surviving session. Automatic recovery never relaunches an app.

### Fixed-size sessions

Start `build/n2t-server --resize-policy fixed` to keep the session canvas at its original size for everyone. Each viewer fits the canvas into its own window, preserves its aspect ratio and centers it between any unused margins. Clicks and scrolling in the margins do not reach the app.

To fit one viewer without asking the app to resize, run `build/n2t-gui --session NAME --resize-policy fixed` for a session accessible on the direct listener. For managed sessions use `n2t attach NAME` to obtain a scoped connection. Other viewers can still change the canvas size if the server allows it. The server's default `active` policy follows the active viewer. Its `min` policy uses the smallest reported width and height independently.

### Folder terminals

Press **Ctrl+Space**, then **f**, or run `n2t picker --folders`. Type to filter, use ↑/↓ to select, then press Enter. Esc cancels. The picker searches the active host’s home directory, Documents, code, .config, Downloads and uni, including one level of subdirectories. To replace the roots, add `folder_roots = {"~/code", "~/projects", "/srv/work"}` to the table returned by the destination’s `cli.lua`. The SSH host expands `~` for remote sessions.

Selecting a folder reuses a managed terminal launched there without changing its pin state, even if the shell has since changed directory. New folder terminals use the usual `term` settings. By default they are temporary locally and persistent over SSH.

**To keep shell jobs running in a temporary local folder terminal**, pin it (prefix then **Shift+p**) or detach (prefix then **d**) before closing the last viewer.

New folder terminals keep the folder name, including dots. Collisions and numeric names get a suffix such as `-2`. Symlinks to the same directory share a terminal.

### Files

Run `build/n2t files DIR` or `build/n2t --host dev files DIR`. Files reads the directory on the selected host. Move with ↑/↓ to preview the selection. Press → to expand a folder and → again to select its first child. Press ← to collapse the folder or select the parent. Enter makes a folder the new root. Alt+↑ moves the root up one level.

Use h/j/k/l like ←/↓/↑/→. Press / to fuzzy-search filenames in the expanded tree. Search ignores case. Ctrl+U clears the query. Ctrl+R reloads the directory.

### tmux settings

The [tmux profile](../contrib/tmux.lua) maps the prefix and folder roots from `tmux.conf` and `tmux-session-dispensary.sh`. Both already match n2t defaults. To combine it with the [Foot profile](../contrib/foot.lua), put `prefix`, `folder_roots` and `term` in the same returned table.

The managed tab strip appears at the bottom of the window. Tabs are numbered from one and renumber on close. The terminal supports truecolor, mouse and focus events. Hyprland manages desktop shortcuts and Neovim keeps its own mappings.

The profile does not import pane splitting, pane navigation, status formatting, vi copy mode, shell clipboard commands, fzf options or the script’s Neovim directory sync. If you run tmux inside n2t, use a different outer prefix such as `n2t --prefix C-b term` so Ctrl+Space reaches tmux.

### Colors

Add `theme = { base00 = "#141617", base0D = "7daea3", tab_active = "#4b5f9bff" },` to the table returned by `~/.config/n2t/cli.lua`. Colors accept six RGB or eight RGBA hex digits with an optional `#`. Unset palette entries keep their Gogh defaults. The viewer and Connect use the local profile. On the destination, save the `theme` table in `~/.config/n2t/cli.lua` to hot-reload colors in the running desktop. Try changing `tab_active` with two tabs open. If the file fails to load, the desktop keeps the previous configuration.

Change `base00` through `base0f` to update related colors together, including the terminal ANSI palette. Override individual colors with `bg`, `fg`, `cursor`, `border`, `accent`, `selection`, `status_bg`, `status_fg`, `tab_bg`, `tab_active`, `tab_inactive`, `tab_fg` or `tab_pin`. Terminal text selection has its own `term.selection` setting.

### Terminal settings

The native interface uses the `term` profile for text throughout the window, including Neovim, tabs, dialogs, All, Running and Session Overview. The local viewer defaults to a 16 px monospace font. Use `font_path` and `font_size` to change it. The viewer measures the font to determine cell width and height unless you override them with `cell_w` and `cell_h`. The [shared grid](../plugins/imgui/n2t_grid.h) also sizes app controls. Web pages, document pixels, images and drawing canvases keep their own scale.

[This sample profile](../contrib/foot.lua) maps Foot’s Iosevka NFM and Gogh settings to the `term` table in `~/.config/n2t/cli.lua`. Merge the table into an existing config or copy the sample if you have none. The font path is local to the viewer. For a configured `-Regular.ttf` or `-Regular.otf` file, the viewer looks for the same family’s `-Bold` file alongside it and otherwise uses synthetic bold. The sample rounds 22 pt at 96 DPI to 29 pixels. If you change the font or size, adjust `cell_w` and `cell_h` to match its pixel dimensions.

New terminals use the configured grid, scrollback limit (zero disables history) and selection colors (foreground/background). Explicit terminal or Neovim cell flags override the grid for that app. The viewer controls the font and hides the pointer while typing when `hide_mouse` is enabled. New windows read the current profile. Removing a font or pointer setting restores its default in new windows. Running apps keep their cell dimensions on reattach. After a grid change, start new sessions to match the new window.

### Building text controls

For C plugins, [`n2t_ui.h`](../plugins/imgui/n2t_ui.h) exposes immediate-mode widgets linked through `libn2t.a`. Pass zero for both cell dimensions to `n2t_ui_init` to use the launch profile. For custom layouts, read `n2t_grid_env()` once at startup, use the same grid for drawing and hit testing, and emit labels with `n2t_grid_text`. The renderer chooses the font size. [UI tests](../tests/test_ui.c) show the input and drawing sequence.

## Packaging

Both archives contain source and require the [build dependencies](#quick-start).
Review [the input list](../tools/dist.sh)
and [installation check](../tests/test_m7_3_install.sh) before packaging.
Pause edits and generators, then inspect all selected paths for omissions and
private files. Globs can include ignored and untracked files.

- **Source ZIP.** With Info-ZIP installed, `make package` creates or replaces
  `n2t-source.zip` in Make's working directory (after any `-C` option).
  Use `make package BUILD_DIR=build/candidate` to write the ZIP under
  `build/candidate/`. Both commands preserve the frozen beta in `build/`.
  Check with `unzip -tq` and `unzip -Z1`. The ZIP omits
  Ghostty and the paper. Follow the [standalone libghostty-vt setup](../CONTRIBUTING.md#build-and-test).
- **Full tarball.** Use the clean pinned Ghostty checkout. Run `make docs`
  and copy the verified `build/docs/n2t-paper.pdf` to `docs/paper/` and
  `build/docs/n2t-protocol.pdf` to `docs/rfc/`. Run `make dist` with GNU tar and gzip. It writes
  `n2t-snapshot.tar.gz` and its `.sha256` file under `build/dist/` without
  overwriting either. Verify with `(cd build/dist && sha256sum -c n2t-snapshot.tar.gz.sha256)`.
  Extract into a fresh directory and build from `n2t-snapshot/`. For a second
  capture, set a fresh `DIST_DIR` and compare the tarballs with `cmp`.

Keep archives and checksums together outside the build tree. Preserve
`LICENSE`, [vendored notices](../thirdparty/README.md) and applicable
dependency licenses when redistributing. See [private installations](#private-installations)
for the runtime layout.

## Development and verification

The C++17 CLI uses the [client API](../libn2t/n2t_client.h) for destination session management. Independent apps can use the same API to produce surfaces. The executable finds its helpers beside itself. Deploy `n2t_config.lua` alongside it on each host. Optional trusted settings still come from `n2t/cli.lua` under the user's configuration directory.

`make programs` builds the [counter demo](../examples/demo/demo_c.c) and [layout example](../examples/layout/main.c) outside the default catalog. To try either through the CLI, copy its binary (`build/n2t-demo` or `build/n2t-layout`) and matching `.n2t.json` from the example directory into your user plugin directory. Layout takes a specification with surface IDs from the same session.

The [wire schema](../protocol/n2t.json) generates C, Lua and Zig bindings. `make gen` needs Lua 5.3 or later and jq. Use `tools/n2t-gen --lang lua protocol/n2t.json --check` to check a single binding without writing. The [Lua demo](../examples/demo/demo_lua.lua) accepts `--connect unix:///path` or `--connect tcp://host:port` and an optional `--session ID`. Its blocking client requires LuaSocket with Unix socket support. Record codecs use only Lua's standard library. See [the binding tests](../tests/test_bindings.lua) for examples.

| Command | Coverage |
| --- | --- |
| `make test` | Native unit suites, desktop commands and CLI policy tests |
| `make test-clean` | Simulate cleanup and check that the build root and `dist` are excluded |
| `make test-gen` | Generated files, invalid schemas, Lua framing and Zig round trips |
| `protocol/tests/check.sh build` | Protocol interoperability, compatibility and invalid frames |
| `tests/test_m1_3_discovery.sh` | Local and SSH discovery |
| `tests/test_m2_split.sh` | Headless server and separate viewer |
| `tests/test_m6_2_external.sh` | External app, picker and viewer |
| `tests/test_m7_3_install.sh` | Relocated headless and desktop installations |
| `make smoke` | Live plugins and terminal recovery with LuaSocket, Typst and optional Neovim |
| `make smoke-cli smoke-continue` | Process lifetime, persistence, reconnect and history |
| `make smoke-picker smoke-tabs smoke-readonly smoke-terminal` | Interactive viewer behavior under Xvfb |
| `make smoke-multiview` | Two writers and a read-only viewer share a named terminal under Xvfb |
| `make smoke-tabs-wayland smoke-terminal-wayland smoke-viewer-close` | Nested Qt Wayland compositor and viewer loss |
| `make smoke-ssh-cli smoke-bridge` | Local OpenSSH over pipes and bridge replay |
| `make smoke-connect` | SSH connection workflow under Xvfb |
| `make smoke-ssh-loss` | OpenSSH recovery after 100% loopback loss. Needs Linux user, mount and network namespaces, subordinate UID/GID mappings (`unshare --map-auto`), `setpriv`, iproute2 and netem |
| `make smoke-network-loss` | TCP replay with 0% and 1% loopback loss |
| `make smoke-hyprland` | Headless Hyprland |
| `make test-tsnet` | Go tests for the Tailscale sidecar |
| `make smoke-web` | Sandboxed CEF with a loopback page |
| `make benchmarks test-bench-native` | [Native workloads](../tools/bench/README.md) and archived results |

Pass `BUILD_DIR` and `TEST_DIR` on the Make command line for a private build. Use the same overrides for cleanup. `make clean` removes listed outputs, including generated subdirectories, and leaves `build/dist` in place. See [Packaging](#packaging) before creating an archive.

The `smoke-tabs`, `smoke-picker`, `smoke-ssh-cli` and `smoke-viewer-close` fixtures still match legacy window titles and need Protocol 1.2 updates.

The desktop smoke runner needs X11 and Xtst development files and Xvfb. Wayland checks use Qt 6 QML and Qt Wayland Compositor. The SSH fixture uses local OpenSSH client and server binaries with temporary keys. The benchmark build also needs OpenSSL libcrypto and zlib development files. The codec comparison uses pdftoppm and ImageMagick.


## License

GNU General Public License v3.0 — see [LICENSE](../LICENSE).
