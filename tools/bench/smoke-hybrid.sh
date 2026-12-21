#!/usr/bin/env bash
# Linux GLVND, Intel Mesa viewer and NVIDIA bridge. Same build as smoke-gpu.sh.
set -euo pipefail
bin=$(realpath "${1:-build}")
src=$(realpath tools/bench/native/gpu-marker.c)
work=$(mktemp -d)
cd "$work"
cleanup() {
    for pid in $(jobs -pr); do kill "$pid" 2>/dev/null || true; done
    wait || true
    if (( $1 )); then cat *.err n2t/n2t.log >&2 || true; fi
    rm -rf "$work"
}
trap 'cleanup $?' EXIT
cc -std=gnu11 "$src" $(pkg-config --cflags --libs sdl3) -o marker
cc -std=gnu11 "$src" $(pkg-config --cflags --libs sdl3) -DPROBE -DFAULTS -shared -fPIC -ldl -o probe.so

unset ${!N2T_@} DISPLAY WAYLAND_DISPLAY WAYLAND_SOCKET DBUS_SESSION_BUS_ADDRESS __NV_PRIME_RENDER_OFFLOAD
export HOME="$work" XDG_RUNTIME_DIR="$work" XDG_STATE_HOME="$work" XDG_CONFIG_HOME="$work"
export XDG_DATA_HOME="$work" XDG_CACHE_HOME="$work" N2T_GPU_LINK=1
export EGL_PLATFORM=surfaceless SDL_VIDEO_DRIVER=offscreen SDL_RENDER_DRIVER=opengles2
vendors=/usr/share/glvnd/egl_vendor.d
uri="unix://$work/sock"
"$bin/n2t-server" --socket "$work/sock" 2>server.err &
for i in {1..100}; do test -S sock && break; sleep .03; done
__EGL_VENDOR_LIBRARY_FILENAMES="$vendors/10_nvidia.json" LD_PRELOAD="$bin/probe-wl.so" N2T_TEST_COUNTER=3 \
    "$bin/n2t-wl" --connect "$uri" --width 1920 --height 1080 -- ./marker 3>captured 2>bridge.err & bridge=$!
for i in {1..100}; do test -S "n2t-wl-$bridge" && break; sleep .03; done
touch fail-import
__EGL_VENDOR_LIBRARY_FILENAMES="$vendors/50_mesa.json" LD_PRELOAD="$work/probe.so" \
    "$bin/n2t-gui" --connect "$uri" --session Wayland --width 1920 --height 1080 >viewer 2>viewer.err & viewer=$!

# Require fresh changing pixels and bridge readbacks between consecutive failures.
for attempt in 1 2 3; do
    for i in {1..100}; do
        kill -0 "$viewer" "$bridge"
        [[ -e fail-import ]] || break
        sleep .05
    done
    [[ ! -e fail-import ]]
    touch fail-import
    frames=$(wc -l <viewer)
    reads=$(wc -c <captured)
    for i in {1..100}; do
        (( $(wc -l <viewer) >= frames + 3 && $(wc -c <captured) >= reads + 3 )) && break
        sleep .05
    done
    [[ -e fail-import ]]
    (( $(wc -l <viewer) >= frames + 3 && $(wc -c <captured) >= reads + 3 ))
    (( $(grep -c 'GPU frame rejected' n2t/n2t.log) == attempt ))
done
echo "PASS three failed NVIDIA to Mesa imports with raster motion after each"
