#!/usr/bin/env bash
# Exercise the standard managed viewer and bridge with no GPU or SDL renderer override.
set -euo pipefail
bin=$(realpath -e "${1:-build}/n2t")
src=$(realpath tools/bench/native/gpu-marker.c)
unset ${!N2T_@} DISPLAY WAYLAND_DISPLAY WAYLAND_SOCKET DBUS_SESSION_BUS_ADDRESS SDL_RENDER_DRIVER
export EGL_PLATFORM=surfaceless SDL_VIDEO_DRIVER=offscreen
for mode in default disabled software; do (
    work=$(mktemp -d)
    cd "$work"
    export HOME=$work XDG_RUNTIME_DIR=$work XDG_STATE_HOME=$work XDG_CONFIG_HOME=$work
    export XDG_DATA_HOME=$work XDG_CACHE_HOME=$work
    cleanup() {
        "$bin" shutdown >/dev/null 2>&1 || true
        wait || true
        if (( $1 )); then cat viewer.err n2t/n2t.log >&2 || true; fi
        rm -rf "$work"
    }
    trap 'cleanup $?' EXIT
    mkdir -m 700 n2t
    echo 'return { window = { width = 1920, height = 1152 } }' >n2t/cli.lua
    cc "$src" $(pkg-config --cflags --libs sdl3) -o marker
    if [[ $mode == disabled ]]; then export N2T_GPU_LINK=0; fi
    if [[ $mode == software ]]; then export SDL_RENDER_DRIVER=software; fi
    "$bin" wl --width 1920 --height 1080 -- "$work/marker" 2>viewer.err & pid=$!
    for i in {1..100}; do
        kill -0 "$pid"
        if grep -qs 'GPU link active' n2t/n2t.log; then break; fi
        sleep .05
    done
    "$bin" list | grep -q marker
    if [[ $mode == default ]]; then
        grep -q 'GPU link active' n2t/n2t.log
    else
        if grep -qE 'GPU transfer|GPU link active' n2t/n2t.log; then exit 1; fi
        if [[ $mode == software ]]; then grep -q 'GPU link unavailable on software' n2t/n2t.log; fi
    fi
    echo "PASS managed GPU delivery ($mode)"
); done
