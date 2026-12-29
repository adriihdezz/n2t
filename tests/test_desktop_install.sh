#!/usr/bin/env bash
# Run from the repository root with a desktop build, Xvfb, xprop, qml6 and Python 3.
set -euo pipefail
build=$(realpath "${1:-build}")
root=$(mktemp -d)
trap 'rm -rf -- "$root"' EXIT
export HOME=$root XDG_DATA_HOME="$root/user data" XDG_RUNTIME_DIR=$root XDG_CONFIG_HOME=$root
export XDG_CACHE_HOME=$root/cache XDG_STATE_HOME=$root/state
unset DISPLAY WAYLAND_DISPLAY DBUS_SESSION_BUS_ADDRESS
entry=$XDG_DATA_HOME/applications/n2t.desktop
icon=$XDG_DATA_HOME/icons/hicolor/scalable/apps/n2t.svg
"$build/n2t" install desktop
cmp site/assets/app-icon.svg "$icon"
for field in Type=Application Name=n2t "Exec=\"$build/n2t\"" Icon=n2t Terminal=false StartupWMClass=n2t; do
    grep -Fxq "$field" "$entry"
done
if command -v desktop-file-validate >/dev/null; then desktop-file-validate "$entry"; fi

# Reinstall for a launcher outside PATH. Replacing the icon must not follow symlinks.
launcher="$root/nightly 100%/n2t"
mkdir -p "${launcher%/*}/bin"
ln -s /bin/false "$launcher"
mv "$icon" "$root/old"
ln -s "$root/old" "$icon"
"$build/n2t" _install_desktop "$launcher"
[[ ! -L $icon ]]
cmp site/assets/app-icon.svg "$icon"
grep -Fxq "Exec=env \"$root/nightly 100%%/n2t\"" "$entry"

# A relative launcher can traverse a directory symlink before walking up a level.
ln -s "nightly 100%/bin" "$root/link"
(cd "$root" && "$build/n2t" _install_desktop link/../n2t)
grep -Fxq "Exec=\"$root/link/../n2t\"" "$entry"
if command -v gio >/dev/null; then
    printf '%s\n' '#!/bin/sh' 'touch "$HOME/launched"' > "$root/v2"
    chmod +x "$root/v2"
    ln -sfn "$root/v2" "$launcher"
    gio launch "$entry"
    for _ in {1..100}; do [[ -e $root/launched ]] && break; sleep .05; done
    [[ -e $root/launched ]]
fi

XDG_DATA_HOME=relative "$build/n2t" install desktop
cmp "$HOME/.local/share/icons/hicolor/scalable/apps/n2t.svg" "$icon"
grep -Fxq "Exec=\"$build/n2t\"" "$HOME/.local/share/applications/n2t.desktop"
echo 'PASS desktop install, launcher path and XDG fallback'

export QT_QPA_PLATFORM=xcb WAYLAND_DISPLAY=wayland-test SDL_RENDER_DRIVER=software
xvfb-run -a python3 - "$build" <<'PY'
import os, socket, subprocess, sys, time
from pathlib import Path

build, root = Path(sys.argv[1]), Path(os.environ["XDG_RUNTIME_DIR"])
def wait_for(check, process):
    for _ in range(100):
        if check():
            return
        if process.poll() is not None:
            break
        time.sleep(.05)
    raise RuntimeError(f"Missing desktop metadata or display for {process.args}")

# Hold the viewer at its handshake while inspecting its first window.
listener = socket.socket(socket.AF_UNIX)
listener.bind(str(root / "server"))
listener.listen()
compositor = subprocess.Popen(["qml6", "tests/terminal_compositor.qml"])
try:
    wait_for((root / "wayland-test").is_socket, compositor)
    for args, title in [(["n2t-gui", "--read-only", "--connect", "unix://" + listener.getsockname()], "n2t"),
                        (["n2t-connect", "--login"], "n2t  ·  Connect")]:
        for driver in ("x11", "wayland"):
            env = dict(os.environ, SDL_VIDEO_DRIVER=driver, WAYLAND_DEBUG="client")
            trace = root / "trace"
            with trace.open("w") as log:
                app = subprocess.Popen([build / args[0], *args[1:]], env=env, stderr=log)
                try:
                    if driver == "x11":
                        def matches():
                            prop = subprocess.run(["xprop", "-name", title, "WM_CLASS"], capture_output=True)
                            return prop.stdout.strip().endswith(b', "n2t"')
                        wait_for(matches, app)
                    else:
                        wait_for(lambda: '.set_app_id("n2t")' in trace.read_text(), app)
                finally:
                    app.kill()
                    app.wait()
finally:
    compositor.terminate()
    compositor.wait()
print("PASS viewer and connect picker X11 WM_CLASS and Wayland app_id")
PY
