#!/usr/bin/env bash
set -euo pipefail

usage() {
    cat <<'EOF'
Usage: tools/record-demo.sh [--mode hyprland|xvfb|encode] [INPUT.mp4]
                            [--trim START:END] [--out-dir DIR]

  hyprland   Select a 16:9 region with slurp, then record 25s with wf-recorder
             (default, needs Wayland and GNU timeout).
  encode     Process an existing recording, e.g. --mode encode take.mp4
  xvfb       Run a 25s scripted two-terminal demo in a private Xvfb.
             Needs a local n2t build, xauth, mcookie, cc, X11/XTest headers
             and FFmpeg with x11grab and libx264rgb.

All modes use FFmpeg to replace demo.mp4 (1080p60 H.264) and demo.webp
(896x504, 25 fps, looping) in DIR (default: site/assets). Video only.
Trim times are seconds from the start of the take, e.g. --trim 1.5:24.
Use --out-dir /tmp/n2t-preview to review a take before publishing.
EOF
}

die() { echo "record-demo: $*" >&2; exit 1; }
need() {
    for cmd in "$@"; do
        command -v "$cmd" >/dev/null || die "missing prerequisite: $cmd"
    done
}

root=$(cd -- "$(dirname -- "$0")/.." && pwd)
mode=hyprland
out=$root/site/assets
input=
trim=()
while (($#)); do
    case $1 in
        -h|--help) usage; exit 0 ;;
        --mode) mode=${2:?--mode requires hyprland, encode or xvfb}; shift 2 ;;
        --out-dir) out=${2:?--out-dir requires a directory}; shift 2 ;;
        --trim)
            [[ ${2-} =~ ^[0-9]+([.][0-9]+)?:[0-9]+([.][0-9]+)?$ ]] ||
                die "expected --trim START:END in seconds"
            start=${2%:*} end=${2#*:}
            LC_ALL=C awk -v a="$start" -v b="$end" 'BEGIN {exit !(b > a)}' ||
                die "trim end must be after start"
            trim=(-ss "$start" -to "$end")
            shift 2 ;;
        -*) die "unknown option: $1 (see --help)" ;;
        *) [[ -z $input ]] || die "unexpected argument: $1"
           input=$1; shift ;;
    esac
done

need ffmpeg
encoders=$(ffmpeg -hide_banner -encoders)
for codec in libx264 libwebp_anim; do
    [[ $encoders == *" $codec "* ]] || die "FFmpeg needs the $codec encoder"
done
[[ $mode == encode || -z $input ]] || die "INPUT requires --mode encode"
case $mode in
    encode) [[ -f $input && -r $input ]] || die "provide a readable recording after --mode encode" ;;
    hyprland)
        need slurp wf-recorder timeout
        [[ -n ${WAYLAND_DISPLAY-} ]] || die "run in a Wayland session or use --mode xvfb" ;;
    xvfb)
        need Xvfb xauth mcookie cc
        [[ -x $root/build/n2t ]] || die "build n2t first (make)"
        [[ $encoders == *" libx264rgb "* ]] || die "FFmpeg needs libx264rgb for Xvfb capture" ;;
    *) die "unknown mode: $mode (see --help)" ;;
esac

mkdir -p -- "$out"
for file in "$out"/demo.{mp4,webp}; do
    [[ ! -d $file && ! $input -ef $file ]] || die "cannot replace $file"
done
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT

record_hyprland() {
    cat <<'EOF'
Select a 1920x1080 region. Recording starts on release and stops after 25s.
  0-7s    Show a live log in a large-font terminal. Switch to a Wayland tab.
  7-14s   Ctrl+Space o  Overview — move between live previews, Enter on log.
 14-25s   Ctrl+Space d  Detach & Reconnect — run n2t attach NAME in another
          terminal inside the region. Show the still-running log.
EOF
    local region
    region=$(slurp -d -a 16:9)
    [[ -n $region ]] || die "no region selected"
    timeout --foreground --preserve-status -s INT 25s wf-recorder -D -r 60 \
        -g "$region" -F scale=1920:1080:flags=lanczos -c libx264 \
        -p preset=ultrafast -p crf=12 -f "$input"
}

record_xvfb() (
    cd "$work"
    unset ${!N2T_@} WAYLAND_DISPLAY WAYLAND_SOCKET DBUS_SESSION_BUS_ADDRESS
    export HOME=$PWD XDG_RUNTIME_DIR=$PWD XDG_CONFIG_HOME=$PWD/.config
    export XDG_STATE_HOME=$PWD XDG_DATA_HOME=$PWD XDG_CACHE_HOME=$PWD
    export SDL_VIDEO_DRIVER=x11 SDL_RENDER_DRIVER=software LIBGL_ALWAYS_SOFTWARE=1
    export SHELL=$PWD/stream XAUTHORITY=$PWD/auth
    cli=$root/build/n2t

    # Drive real shortcuts on the private display, as in the native tab tests.
    cc -x c - -o key -lXtst -lX11 <<'C'
#include <X11/Xlib.h>
#include <X11/extensions/XTest.h>
#include <stdlib.h>
static Display *d;
static void key(const char *name, int down) {
    KeyCode code = XKeysymToKeycode(d, XStringToKeysym(name));
    if (!code || !XTestFakeKeyEvent(d, code, down, 35)) exit(1);
}
int main(int argc, char **argv) {
    d = XOpenDisplay(NULL);
    if (!d) return 1;
    if (argc == 3) {
        key("Control_L", 1); key("space", 1);
        key("space", 0); key("Control_L", 0);
    }
    key(argv[argc-1], 1); key(argv[argc-1], 0);
    XSync(d, False);
    XCloseDisplay(d);
}
C
    # Start above desktop displays so Xvfb never probes a live Xwayland socket.
    unset DISPLAY
    for n in {100..999}; do
        [[ -e /tmp/.X$n-lock || -e /tmp/.X11-unix/X$n ]] && continue
        export DISPLAY=:$n
        break
    done
    [[ -n ${DISPLAY-} ]] || die "no free X display"
    touch "$XAUTHORITY"
    cookie=$(mcookie)
    xauth source - <<<"add $DISPLAY . $cookie"
    Xvfb "$DISPLAY" -auth "$XAUTHORITY" -nolisten tcp -screen 0 1920x1080x24 -displayfd 3 3>ready &
    server=$!
    viewer= grab=
    cleanup() {
        if [[ -n $viewer ]]; then "$cli" shutdown || true; fi
        if [[ -n $grab ]]; then kill "$grab" 2>/dev/null || true; fi
        kill "$server" 2>/dev/null || true
        wait || true
    }
    trap cleanup EXIT
    trap 'exit 130' INT TERM
    for _ in {1..100}; do
        [[ -s ready ]] && break
        kill -0 "$server" 2>/dev/null || die "Xvfb failed to start"
        sleep .05
    done
    [[ -s ready ]] || die "Xvfb timed out"

    mkdir -p "$XDG_CONFIG_HOME/n2t"
    echo 'return {window={width=1920,height=1080}, term={font_size=34}}' >.config/n2t/cli.lua
    cat >stream <<'SH'
#!/usr/bin/env bash
printf '\033[?25l'
if [[ -f $HOME/live ]]; then
    touch "$HOME/second"
    printf '\n  \033[1;36mn2t   /   workspace\033[0m\n\n'
    printf '  Ctrl+Space  o     Session Overview\n  Ctrl+Space  d     Detach tabs\n\n'
    printf '  Reconnect with    n2t attach build\n'
    exec sleep 60
fi
touch "$HOME/live"
for ((i=1; ; i++)); do
    if [[ -f $HOME/detached ]]; then
        printf '\n  \033[1;33mViewer detached   /   build still running\033[0m\n\n'
        rm "$HOME/detached"
    fi
    printf '  \033[36m[%03d/240]\033[0m   test   render_frame_%03d    \033[32mPASS\033[0m\n' "$i" "$i"
    sleep .18
done
SH
    chmod +x stream
    "$cli" term --name build &
    viewer=$!
    for _ in {1..100}; do [[ -f live ]] && break; sleep .1; done
    [[ -f live ]] || die "terminal failed to start"
    sleep 1
    ffmpeg -nostdin -loglevel error -f x11grab -framerate 60 -video_size 1920x1080 \
        -draw_mouse 0 -i "$DISPLAY" -t 25 -c:v libx264rgb -preset ultrafast -crf 0 "$input" &
    grab=$!
    sleep 3
    kill -0 "$grab" || die "X11 capture failed"
    ./key leader c
    sleep 3.5
    [[ -f second ]] || die "second tab failed to open"
    ./key leader o
    sleep 2.5
    ./key Left
    sleep 2.5
    ./key Return
    sleep 1.5
    ./key leader d
    for _ in {1..50}; do kill -0 "$viewer" 2>/dev/null || break; sleep .1; done
    if kill -0 "$viewer" 2>/dev/null; then die "detach timed out"; fi
    wait "$viewer"
    touch detached
    "$cli" attach build &
    viewer=$!
    wait "$grab"
    grab=
    kill -0 "$viewer" || die "reconnect failed"
    [[ ! -e detached ]] || die "log stopped after detach"
)

if [[ $mode != encode ]]; then
    input=$work/take.mkv
    "record_$mode"
fi

echo "Encoding demo.mp4 and demo.webp..."
fit='flags=lanczos:force_original_aspect_ratio=decrease:force_divisible_by=2'
ffmpeg -nostdin -hide_banner -loglevel error -xerror -abort_on empty_output_stream \
    "${trim[@]}" -i "$input" \
    -map 0:v:0 -vf "fps=60,scale=1920:1080:$fit,pad=1920:1080:(ow-iw)/2:(oh-ih)/2,setsar=1" \
    -c:v libx264 -pix_fmt yuv420p -crf 20 -movflags +faststart "$work/demo.mp4" \
    -map 0:v:0 -vf "fps=25,scale=896:504:$fit,pad=896:504:(ow-iw)/2:(oh-ih)/2,setsar=1" \
    -c:v libwebp_anim -quality 80 -loop 0 "$work/demo.webp"
mv -- "$work"/demo.{mp4,webp} "$out/"
echo "Wrote $out/demo.mp4 and $out/demo.webp"
