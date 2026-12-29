#!/usr/bin/env bash
# From the repo root, pass a native build directory. Requires labwc (xdg-shell 6),
# Hyprland 0.57, bubblewrap, wtype, grim, jq and ImageMagick.
set -euo pipefail
build=$(realpath "${1:-build}")
gpu=/dev/dri/renderD128
# Only a render node, no KMS, input devices, host sockets or inherited session.
exec env -i GPU="$gpu" PATH=/usr/bin LANG=C.UTF-8 HOME=/home/test XDG_RUNTIME_DIR=/run/test \
    HYPRLAND_NO_SD_VARS=1 SDL_VIDEO_DRIVER=wayland LD_LIBRARY_PATH=/app/ghostty-vt/lib \
    timeout 30 bwrap --unshare-all --die-with-parent --ro-bind /usr /usr \
    --symlink usr/bin /bin --symlink usr/lib /lib --symlink usr/lib /lib64 \
    --ro-bind /etc /etc --ro-bind /sys /sys --dev /dev --dev-bind "$gpu" "$gpu" \
    --proc /proc --tmpfs /tmp --perms 0700 --dir /run/test --dir /home/test \
    --ro-bind "$build" /app --ro-bind contrib/foot.lua /foot.lua --chdir /home/test \
    bash -eu -o pipefail <<'TEST'
ulimit -c 0
mkdir -p .config/n2t
cp /foot.lua .config/n2t/cli.lua
export SHELL=$HOME/shell
cat > shell <<'SH'
#!/bin/sh
printf '\033[41m \033[42m \033[0m\r\n'
exec bash --norc
SH
chmod +x shell
cat > test.lua <<'LUA'
hl.monitor({output="",mode="preferred",position="auto",scale=1})
hl.config({animations={enabled=false},xwayland={enabled=false}})
LUA
WLR_BACKENDS=headless WLR_RENDERER=gles2 WLR_RENDER_DRM_DEVICE="$GPU" \
    labwc -C "$HOME" -s "Hyprland -c $HOME/test.lua" > compositor.log 2>&1 &
wait_for() {
    for ((i=0; i<150; i++)); do
        if "$@" 2>/dev/null; then return; fi
        sleep .08
    done
    echo "Timed out waiting for $*" >&2
    tail compositor.log trace >&2
    exit 1
}
export WAYLAND_DISPLAY=wayland-1
wait_for test -S "$XDG_RUNTIME_DIR/$WAYLAND_DISPLAY"
HYPRLAND_INSTANCE_SIGNATURE=$(basename "$XDG_RUNTIME_DIR"/hypr/*)
export HYPRLAND_INSTANCE_SIGNATURE
ready() { hyprctl -j monitors | jq -e '.[0].focused and .[0].scale == 1' >/dev/null; }
wait_for ready
WAYLAND_DEBUG=client /app/n2t term --name work >trace 2>&1 &
focused() { hyprctl -j activewindow | jq -e --arg title "$1" '.class=="n2t" and .initialClass=="n2t" and .title==$title' >/dev/null; }
wait_for focused 'n2t  1 work ◆'
read -r x y < <(hyprctl -j activewindow | jq -r '.at | @tsv')
magick -size 15x37 xc:"#ea6962" xc:"#a9b665" +append expected.png
cells() {
    grim frame.png &&
        magick frame.png -crop "30x37+$x+$y" +repage actual.png &&
        magick compare -metric AE expected.png actual.png null:
}
wait_for cells
leader() { wtype -s 400 -M ctrl -k space -m ctrl -s 120 -k "$1" -s 500; }
sessions() {
    /app/n2t list --json | jq -e --argjson names "$1" '(.sessions | map(.name) | sort) == $names' >/dev/null
}
red_pixels() {
    grim frame.png &&
        magick frame.png -gravity center -crop 600x400+0+0 +repage -fill black +opaque '#ea6962' -fill white -opaque '#ea6962' \
            -format '%[fx:round(mean*w*h)]' info: | jq -e "$1" >/dev/null
}
tabs='n2t  1 work ◆ | 2 test'
leader c
wait_for focused "$tabs"
# Count the prompt border in the center, away from the terminal swatches.
leader x
wait_for red_pixels '. > 2000'
wtype -s 400 -k Return -s 500
wait_for red_pixels '. == 0'
wait_for focused "$tabs"
wait_for sessions '["test","work"]'
leader x
wait_for red_pixels '. > 2000'
wtype -s 400 -k y -s 500
wait_for focused 'n2t  1 work ◆'
wait_for sessions '["work"]'
wait_for cells
grep -q 'wl_keyboard.*\.enter(' trace
if grep 'wl_keyboard.*\.leave(' trace; then exit 1; fi
echo 'PASS Hyprland scale 1, Foot 15x37 red/green cells, focused tab creation, cancel and confirm stop'
TEST
