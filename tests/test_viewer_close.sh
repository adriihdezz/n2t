#!/usr/bin/env bash
# Run with tests/test_viewer_close.sh build (requires qml6, Xvfb and jq).
set -euo pipefail
build=$(realpath "${1:-build}")
readelf -h "$build/n2t" >/dev/null
root=$(mktemp -d "$HOME/.n2t-close-test.XXXXXXXX")
trap 'find "$root" -depth -delete' EXIT
cp "$build"/{n2t,n2t_config.lua,n2t-server} "$root/"
cp -R "$build/plugins" "$root/"
ln -s "$build/ghostty-vt" "$root/ghostty-vt"
cd "$root"
# Record only the viewer launched by this fixture.
cat > plugins/n2t-sdl <<'GUI'
#!/bin/sh
echo "$$" > "$HOME/gui"
exec "$VIEWER" "$@"
GUI
cat > shell <<'SHELL'
#!/bin/sh
while read -r line; do : > "$HOME/ready-$$"; done
SHELL
chmod +x plugins/n2t-sdl shell
cat > close.qml <<'QML'
import QtQuick
import QtWayland.Compositor
import QtWayland.Compositor.XdgShell

WaylandCompositor {
    id: compositor
    socketName: "wayland-test"
    WaylandOutput {
        sizeFollowsWindow: true
        window: Window {
            width: 1024
            height: 768
            visible: true
            ShellSurfaceItem {
                id: item
                focus: true
                onSurfaceDestroyed: shellSurface = null
            }
        }
    }
    property var viewer
    XdgShell {
        onToplevelCreated: (top, surface) => {
            item.shellSurface = surface
            item.takeFocus()
            compositor.viewer = top
        }
    }
    Timer {
        interval: 50
        repeat: true
        running: true
        property string last: ""
        onTriggered: {
            if (!compositor.viewer || !item.surface || !item.surface.hasContent) return
            const request = new XMLHttpRequest()
            request.open("GET", Qt.resolvedUrl("command"), false)
            request.send()
            const command = request.responseText
            const seat = compositor.defaultSeat
            if (command === "enter") {
                seat.sendKeyEvent(Qt.Key_Return, true)
                seat.sendKeyEvent(Qt.Key_Return, false)
                return
            }
            if (!command || command === last) return
            last = command
            if (command === "close") {
                compositor.viewer.sendClose()
                return
            }
            // Qt sends key events without modifier updates, so use Space as the leader.
            seat.sendKeyEvent(Qt.Key_Space, true)
            seat.sendKeyEvent(Qt.Key_Space, false)
            seat.sendKeyEvent(Qt.Key_C, true)
            seat.sendKeyEvent(Qt.Key_C, false)
        }
    }
}
QML
env -i PATH="$PATH" HOME="$root" TMPDIR="$root" XDG_RUNTIME_DIR="$root" \
    N2T_PLUGIN_PATH="$root/plugins" XDG_CONFIG_HOME="$root/config" QT_QPA_PLATFORM=xcb VIEWER="$build/n2t-gui" \
    SDL_VIDEO_DRIVER=wayland SDL_RENDER_DRIVER=software WAYLAND_DISPLAY=wayland-test \
    SHELL="$root/shell" QML_XHR_ALLOW_FILE_READ=1 xvfb-run -n 100 -a bash -euo pipefail <<'TEST'
cleanup() {
    ./n2t shutdown >/dev/null
    kill "$compositor" 2>/dev/null || true
    wait "$compositor" || true
}
: > command
qml6 close.qml &
compositor=$!
trap cleanup EXIT
until_ok() {
    for ((i=0;i<150;i++)); do
        if "$@"; then return 0; fi
        sleep .05
    done
    echo "Timed out waiting for $*" >&2
    ./n2t list >&2
    exit 1
}
counts() {
    ./n2t list --json | jq -e --argjson expected "$1" \
        '(.sessions | map([.program, .viewers]) | sort) == $expected and
         all(.sessions[]; .persistent == false and (.launch_id | length) > 0 and
             (if .viewers == 0 then .expires_in > 0 else has("expires_in") | not end))' >/dev/null
}
# The session appears in list before the new tab can receive desktop input.
ready() {
    local markers=(ready-*)
    [[ -e ${markers[0]} && ${#markers[@]} == "$1" ]]
}
gone() { ! kill -0 "$1" 2>/dev/null; }
until_ok test -S wayland-test
for mode in close gui coordinator; do
    rm -f gui ready-*
    # Leave Files hidden. A normal close must stop it before its grace period expires.
    grace=3
    if [[ $mode == close ]]; then grace=30; fi
    ./n2t files . --prefix Space --temporary --timeout "$grace" &
    owner=$!
    until_ok test -s gui
    gui=$(cat gui)
    until_ok counts '[["files",1]]'
    printf %s "$mode-tab" > command
    until_ok counts '[["files",1],["term",1]]'
    printf %s enter > command
    until_ok ready 1
    : > command
    if [[ $mode == close ]]; then
        printf %s third-tab > command
        until_ok counts '[["files",1],["term",1],["term",1]]'
        printf %s enter > command
        until_ok ready 2
        printf %s close > command
        until_ok gone "$owner"
        wait "$owner"
        until_ok counts '[]'
    else
        launches=$(./n2t list --json | jq -ce '.sessions | map(.launch_id) | sort')
        if [[ $mode == gui ]]; then
            kill -KILL "$gui"
        else
            kill -KILL "$owner"
        fi
        until_ok gone "$owner"
        wait "$owner" 2>/dev/null || test $? = 137
        until_ok counts '[["files",0],["term",0]]'
        ./n2t list --json | jq -e --argjson before "$launches" \
            '(.sessions | map(.launch_id) | sort) == $before' >/dev/null
        until_ok counts '[["term",0]]'
        ./n2t stop "$(./n2t list --json | jq -er '.sessions[0].id')"
        until_ok counts '[]'
    fi
    until_ok gone "$gui"
done
echo 'viewer close and tab owner loss: OK'
TEST
