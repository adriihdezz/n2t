#!/usr/bin/env bash
# Exercise managed GPU delivery and raster fallback with or without device nodes.
# Keep the plugin path trusted inside the user namespace (Linux, merged /usr).
# env -u __EGL_VENDOR_LIBRARY_FILENAMES TMPDIR=/tmp bwrap --unshare-user --uid 0 --gid 0 \
#   --ro-bind /usr /usr --symlink usr/lib /lib --symlink usr/lib /lib64 --symlink usr/bin /bin \
#   --ro-bind /etc /etc --proc /proc --dev /dev --tmpfs /tmp --ro-bind "$PWD" "$PWD" \
#   bash tools/bench/smoke-gpu-default.sh build --no-gpu
set -euo pipefail
bin=$(realpath -e "${1:-build}/n2t")
src=$(realpath tools/bench/native/gpu-marker.c)
unset ${!N2T_@} DISPLAY WAYLAND_DISPLAY WAYLAND_SOCKET DBUS_SESSION_BUS_ADDRESS SDL_RENDER_DRIVER
export EGL_PLATFORM=surfaceless SDL_VIDEO_DRIVER=offscreen
modes=(default disabled software)
if [[ ${2-} == --no-gpu ]]; then
    if [[ -e /dev/dri || -e /dev/nvidiactl ]]; then
        echo "--no-gpu requires hidden GPU devices (see script header)" >&2
        exit 1
    fi
    modes=(no-gpu disabled)
fi
for mode in "${modes[@]}"; do (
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
    cc "$src" $(pkg-config --cflags --libs sdl3) -DPROBE -shared -fPIC -ldl -o probe.so
    if [[ $mode == disabled ]]; then export N2T_GPU_LINK=0; fi
    if [[ $mode == software ]]; then export SDL_RENDER_DRIVER=software; fi
    # Start the manager before preloading the viewer probe so the marker stays uninstrumented.
    "$bin" list >/dev/null
    LD_PRELOAD="$work/probe.so" "$bin" wl --width 1920 --height 1080 -- "$work/marker" >viewer 2>viewer.err & pid=$!
    for i in {1..100}; do
        kill -0 "$pid"
        if grep -qs 'GPU link active' n2t/n2t.log && (( $(grep -c '^frame ' viewer) >= 5 )); then break; fi
        sleep .05
    done
    frames=$(grep -c '^frame ' viewer || true)
    echo "$mode: $frames changing viewer frames"
    (( frames >= 5 ))
    "$bin" list | grep -q marker
    [[ -r n2t/n2t.log ]]
    if [[ $mode == default ]]; then
        grep -q 'GPU link active' n2t/n2t.log
    else
        if grep -qE 'GPU transfer|GPU link active' n2t/n2t.log; then exit 1; fi
        if [[ $mode == software ]]; then grep -q 'GPU link unavailable on software' n2t/n2t.log; fi
    fi
    echo "PASS managed GPU delivery ($mode)"
); done
