#!/usr/bin/env bash
# Linux offscreen, matching EGL devices. Stage the managed plugins first:
# make -j2 build/n2t build/n2t-server n2t-tabs build/plugins/{n2t-wl,wl.n2t.json,n2t-sdl,sdl.n2t.json,n2t-commands,commands.n2t.json,n2t-default-picker,default-picker.n2t.json}
set -euo pipefail
bin=$(realpath -e "${1:-build}/n2t")
src=$(realpath tools/bench/native/managed-recovery.c)
unset ${!N2T_@} FIRST_RETURN DISPLAY WAYLAND_DISPLAY WAYLAND_SOCKET DBUS_SESSION_BUS_ADDRESS SDL_RENDER_DRIVER
work=$(mktemp -d)
plugins=
cd "$work"
export HOME=$work XDG_RUNTIME_DIR=$work XDG_STATE_HOME=$work XDG_CONFIG_HOME=$work
export XDG_DATA_HOME=$work XDG_CACHE_HOME=$work EGL_PLATFORM=surfaceless SDL_VIDEO_DRIVER=offscreen
cleanup() {
    if [[ -n ${stopped-} ]]; then kill -CONT "$peer" || true; fi
    "$bin" shutdown >/dev/null 2>&1 || true
    wait || true
    if (( $1 )); then tail -n 30 events writer reader *.err n2t/n2t.log >&2 || true; fi
    rm -rf "$work" "$plugins"
}
trap 'cleanup $?' EXIT
trap 'exit 130' INT TERM
# Delay the tab manager beyond the managed waiting screen.
plugins=$(mktemp -d "${bin%/*}/managed.XXXXXX")
export N2T_PLUGIN_PATH=$plugins
mkdir -m 700 n2t
for plugin in tabs wl sdl commands default-picker; do
    cp "${bin%/*}/plugins/"{"n2t-$plugin","$plugin.n2t.json"} "$plugins/"
done
mv "$plugins/n2t-tabs" tabs-real
printf '%s\n' '#!/bin/sh' 'sleep 2.40' 'exec "$HOME/tabs-real" "$@"' >"$plugins/n2t-tabs"
chmod +x "$plugins/n2t-tabs"
echo 'return { window = { width = 1920, height = 1152 } }' >n2t/cli.lua
cc "$src" $(pkg-config --cflags --libs sdl3) -o draft
cc "$src" $(pkg-config --cflags --libs sdl3) -DPROBE -shared -fPIC -ldl -o probe.so

await() {
    local i
    for i in {1..150}; do
        if "$@"; then return; fi
        sleep .03
    done
    echo "Timed out waiting for $*" >&2
    exit 1
}
frames() {
    awk -v lines="$2" -v start="${3:-0}" 'NR > start && $1 == "frame" && $4 == lines { n++ } END { exit !(n >= 3) }' "$1"
}
state() {
    await frames writer "$1" "$(wc -l <writer)"
    kill -0 "$app"
    [[ $(tail -1 events) == "$app $1" ]]
}
attach() {
    : >writer
    FIRST_RETURN=1 LD_PRELOAD="$work/probe.so" "$bin" attach draft >writer 2>>writer.err & writer_job=$!
    await grep -q '^viewer ' writer
    writer=$(awk '/^viewer / {print $2; exit}' writer)
}
close_viewer() {
    kill "$1"
    wait "$2" || true
}
active() {
    (( $(grep -c 'GPU link active' n2t/n2t.log) > $1 ))
}
recover() {
    local before
    before=$(grep -c 'GPU link active' n2t/n2t.log)
    touch "$1"
    await grep -q "$2" n2t/n2t.log
    [[ ! -e $1 ]]
    state "$lines"
    (( $(grep -c 'GPU link active' n2t/n2t.log) == before ))
    await active "$before"

    # A second viewer revokes GPU delivery. Stall it across a fresh writer attach.
    : >reader
    LD_PRELOAD="$work/probe.so" "$bin" attach draft --read-only >reader 2>>reader.err & reader_job=$!
    await frames reader "$lines"
    peer=$(awk '/^viewer / {print $2; exit}' reader)
    stopped=1
    kill -STOP "$peer"
    await grep -q '^State:.*T (stopped)' "/proc/$peer/status"
    close_viewer "$writer" "$writer_job"
    attach
    ((++lines))
    state "$lines"
    if grep -q "^frame .* $lines$" reader; then exit 1; fi
    kill -CONT "$peer"
    unset stopped
    await frames reader "$lines"
    state "$lines"
    before=$(grep -c 'GPU link active' n2t/n2t.log)
    close_viewer "$peer" "$reader_job"
    await active "$before"
    state "$lines"
    echo "PASS $1, app $app, first Return $lines, spectator catch-up"
}
"$bin" wl --detach --name draft --width 1920 --height 1080 -- "$work/draft"
attach
await test -s events
read -r app _ <events
lines=1
state 1
await active 0
recover fail-import 'GPU frame rejected'
recover drop-release 'GPU release timed out'
