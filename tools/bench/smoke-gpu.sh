#!/usr/bin/env bash
# Linux, matching EGL devices. Build n2t-server, n2t-wl, n2t-gui and probe-wl.so first.
set -euo pipefail
# Add --keys or --startup before the build path and set N2T_GPU_LINK=0 or 1 for timing.
unset N2T_BENCH_KEYS
probe_flags=()
marker_pkgs=(sdl3)
startup=
if [[ ${1-} == --keys ]]; then
    export N2T_BENCH_KEYS=1
    shift
elif [[ ${1-} == --startup ]]; then
    : "${N2T_BENCH_PLAYBACK:?--startup requires playback.html}"
    startup=1
    shift
else
    export N2T_GPU_LINK=1
    probe_flags=(-DFAULTS -DINTEGRITY)
    marker_pkgs+=(wayland-client)
fi
bin=$(realpath "${1:-build}")
source_file=$(realpath tools/bench/native/gpu-marker.c)
playback=
if [[ $startup || ( -n ${N2T_BENCH_KEYS-} && -n ${N2T_BENCH_PLAYBACK-} ) ]]; then
    playback=$(realpath -e "$N2T_BENCH_PLAYBACK")
    helium=$(command -v helium)
else
    unset N2T_BENCH_PLAYBACK
fi
work=$(mktemp -d)
activations() {
    awk '/GPU link active/ { n++ } END { print n+0 }' n2t/n2t.log
}
cleanup() {
    if [[ -n ${stopped-} ]]; then kill -CONT "$bridge" 2>/dev/null || true; fi
    for pid in $(jobs -pr); do kill "$pid" 2>/dev/null || true; done
    wait || true
    if [[ -f n2t/n2t.log ]]; then echo "GPU activations: $(activations)" >&2; fi
    if [[ -f captured ]]; then echo "Bridge capture calls: $(wc -c <captured)" >&2; fi
    if (( $1 )); then
        if [[ -n ${N2T_BENCH_KEYS-} && -f viewer ]]; then cat viewer; fi
        cat *.err n2t/n2t.log >&2 || true
    elif [[ ${N2T_GPU_TRACE-} == 1 ]]; then
        grep -h '^N2T_GPU_TRACE ' *.err >&2 || true
    fi
    rm -rf "$work"
}
cd "$work"
trap 'cleanup $?' EXIT
if [[ -n $playback ]]; then
    if [[ $startup ]]; then playback+='#startup'; fi
    app=("$helium" --ozone-platform=wayland --user-data-dir="$work/profile" --no-first-run
         --disable-background-networking --app="file://$playback" --start-maximized)
    if [[ $startup ]]; then app+=(--enable-logging=stderr); fi
    keys=22
else
    cc -std=gnu11 "$source_file" "${probe_flags[@]}" $(pkg-config --cflags --libs "${marker_pkgs[@]}") -o marker
    app=("$work/marker")
    keys=26
fi
cc -std=gnu11 "$source_file" $(pkg-config --cflags --libs sdl3) -DPROBE "${probe_flags[@]}" -shared -fPIC -ldl -o probe.so

unset DISPLAY WAYLAND_DISPLAY WAYLAND_SOCKET DBUS_SESSION_BUS_ADDRESS
export XDG_RUNTIME_DIR="$work" XDG_STATE_HOME="$work" HOME="$work" XDG_CONFIG_HOME="$work"
export EGL_PLATFORM=surfaceless SDL_VIDEO_DRIVER=offscreen SDL_RENDER_DRIVER=opengles2 N2T_GPU_LINK=${N2T_GPU_LINK:-1}
uri="unix://$work/sock"
"$bin/n2t-server" --socket "$work/sock" 2>server.err &
for i in {1..100}; do test -S sock && break; sleep .03; done
probe_env=()
if (( ${#probe_flags[@]} )); then
    probe_env=(WAYLAND_DEBUG=server N2T_TEST_CONTEXT_LOST="$work/context-lost"
               N2T_TEST_FAIL_READ="$work/fail-read" N2T_TEST_FAIL_TEXTURE="$work/fail-texture")
fi
env "${probe_env[@]}" LD_PRELOAD="$bin/probe-wl.so" N2T_TEST_COUNTER=3 "$bin/n2t-wl" --connect "$uri" \
    --width 1920 --height 1080 -- "${app[@]}" 3>captured 2>bridge.err & bridge=$!
if [[ -n $playback ]]; then
    sleep .35
else
    for i in {1..100}; do test -S "n2t-wl-$bridge" && break; sleep .03; done
fi
gui=("$bin/n2t-gui" --connect "$uri" --session Wayland --width 1920)
LD_PRELOAD="$work/probe.so" "${gui[@]}" --height 1080 >viewer 2>viewer.err & viewer=$!

if [[ $startup ]]; then
    for i in {1..300}; do
        kill -0 "$viewer"
        if awk '$1 == "frame" { if (!n++) first = $2; last = $2 }
                END { exit !(last - first >= 12000000000) }' viewer; then
            sed -nE 's/.*"(callback [0-9. ]+)".*/\1/p' bridge.err >callbacks
            if awk 'NR == 1 { start = ($2 == 0) } END { exit !(start && $2 >= 12000) }' callbacks; then
                if [[ $N2T_GPU_LINK == 1 ]]; then grep -q 'GPU link active' n2t/n2t.log; fi
                cat viewer callbacks
                exit 0
            fi
        fi
        sleep .1
    done
    echo "Missing 12 seconds of viewer or video callbacks" >&2
    exit 1
fi

if [[ -n ${N2T_BENCH_KEYS-} ]]; then
    polls=200
    if [[ -n $playback ]]; then polls=400; fi
    for ((i=0; i<polls; i++)); do
        kill -0 "$viewer"
        if awk -v keys="$keys" -v playback="${playback:+1}" '
            $1 == "key" { responses++ }
            $1 == "schedule" { end = $2 + keys * $3 }
            $1 == "frame" { sample = $2 }
            END { exit !(responses == keys && (!playback || (end && sample >= end))) }
        ' viewer; then
            if [[ $N2T_GPU_LINK == 1 ]]; then
                grep -q 'GPU link active' n2t/n2t.log
            fi
            cat viewer
            exit 0
        fi
        sleep .05
    done
    echo "Missing key responses or incomplete playback window" >&2
    exit 1
fi

# Observe changing pixels with no full-frame readbacks in the bridge.
gpu_frames() {
    local reads=-1 count=0
    for i in {1..150}; do
        kill -0 "$viewer"
        if (( $(activations) <= $1 || reads != $(wc -c <captured) )); then
            reads=$(wc -c <captured)
            count=$(wc -l <viewer)
        elif (( $(wc -l <viewer) >= count + 12 )); then
            return
        fi
        sleep .05
    done
    echo "Missing GPU frames" >&2
    exit 1
}
# One non-null buffer attachment per marker, including the queued frame on resume.
expect_paused() {
    expected=$(awk 'match($0, /wl_surface[#@][0-9]+\.attach\(wl_buffer/) {
        surface = substr($0, RSTART, RLENGTH)
        if (!root) root = surface
        if (surface == root) count++
    } END { print count+0 }' bridge.err)
    echo "$expected $red" >expected.tmp
    mv expected.tmp expected
}
red=0
gpu_frames 0
touch pause-request hold
for i in {1..100}; do
    kill -0 "$viewer" "$bridge"
    still=$(tail -1 viewer | cut -d" " -f3-)
    if grep -Fxq "Paused marker $still" bridge.err; then break; fi
    sleep .05
done
grep -Fxq "Paused marker $still" bridge.err
# No fresh app buffer can hide a lost repair after this one-shot readback error.
touch fail-read
stopped=1
kill -STOP "$bridge"
expect_paused
LD_PRELOAD="$work/probe.so" "${gui[@]}" --height 1084 --read-only >peer 2>peer.err & peer=$!
# A stalled producer must not expose the old snapshot after the former 500 ms timeout.
for i in {1..100}; do
    kill -0 "$peer" "$viewer"
    if grep -qx 'GPU socket revoked' viewer.err; then break; fi
    sleep .05
done
grep -qx 'GPU socket revoked' viewer.err
sleep 1
if grep -q '^frame ' peer; then echo "Stale image before repair" >&2; exit 1; fi
kill -CONT "$bridge"
unset stopped
for i in {1..100}; do
    kill -0 "$peer"
    kill -0 "$viewer"
    if grep -q '^frame ' peer && grep -qx "Checked full frame $expected" peer.err &&
       grep -qx "Checked full frame $expected" viewer.err; then break; fi
    sleep .05
done
grep -qx "Checked full frame $expected" viewer.err
grep -qx "Checked full frame $expected" peer.err
first=$(awk '$1 == "frame" { print $3, $4; exit }' peer)
[[ ! -e fail-read ]] && grep -q 'DMA-BUF read failed' n2t/n2t.log || exit 1
if [[ -z $first || $first != "$still" ]]; then
    echo "Expected paused marker '$still' on join, got '$first'" >&2
    exit 1
fi
# Both viewers must preserve the repaired frame outside each narrow update.
touch fail-upload
for patch in 1 2 3; do
    touch patch
    check="Checked patch $patch on frame $expected"
    for i in {1..100}; do
        kill -0 "$viewer" "$peer"
        if grep -qx "$check" viewer.err && grep -qx "$check" peer.err; then break; fi
        sleep .05
    done
    grep -qx "$check" viewer.err
    grep -qx "$check" peer.err
done
grep -qx 'Rejected partial upload' viewer.err peer.err
reads=$(wc -c <captured)
rm expected hold
for i in {1..100}; do (( $(wc -l <peer) >= 12 )) && break; sleep .05; done
(( $(wc -l <peer) >= 12 && $(wc -c <captured) > reads ))
fallback() {
    local before reads logged count=-1
    red=$((255 - red))
    before=$(activations)
    logged=$(wc -l <n2t/n2t.log)
    touch "$1"
    if [[ $1 == fail-texture ]]; then
        # The next export allocation follows spectator departure.
        kill "$peer"
        wait "$peer" || true
    fi
    for i in {1..150}; do
        kill -0 "$viewer"
        if (( count < 0 )) && [[ ! -e $1 ]] &&
           awk -v start="$logged" -v msg="$2" 'NR > start && index($0, msg) { found=1 }
               END { exit !found }' n2t/n2t.log; then
            reads=$(wc -c <captured)
            count=$(wc -l <viewer)
            touch toggle
        elif (( count >= 0 && $(wc -c <captured) >= reads + 3 )) &&
             awk -v start="$count" -v red="$red" 'NR > start && $1 == "frame" && $4 == red { n++ }
                 END { exit !(n >= 3) }' viewer; then
            (( $(activations) == before )) || break
            gpu_frames "$before"
            [[ $(tail -1 viewer | cut -d" " -f4) == "$red" ]]
            return
        fi
        sleep .03
    done
    echo "Expected '$2' and raster motion with red=$red before GPU recovery after $1" >&2
    exit 1
}
fallback fail-texture 'GPU transfer unavailable'
# Keep this link healthy long enough to reset the consecutive failure count.
sleep 1
fallback fail-import 'GPU frame rejected'
fallback fail-release 'GPU frame release failed'
sleep 1
fallback context-lost 'GPU transfer unavailable'
fallback drop-release 'GPU release timed out'
# Queue a frame behind an outstanding GPU release, then hide the only viewer.
reads=$(wc -c <captured)
touch drop-release
for i in {1..100}; do [[ ! -e drop-release ]] && break; sleep .005; done
[[ ! -e drop-release ]]
sleep .08
touch hold
# Queue visibility before the bridge can act on the GPU socket hangup.
stopped=1
kill -STOP "$bridge"
kill "$viewer"
wait "$viewer" || true
sleep .1
kill -CONT "$bridge"
unset stopped
for i in {1..100}; do (( $(wc -c <captured) > reads )) && break; sleep .03; done
(( $(wc -c <captured) > reads ))
sleep .1
resume=$(wc -l <bridge.err)
expect_paused
LD_PRELOAD="$work/probe.so" "${gui[@]}" --height 1080 >resumed 2>resumed.err & viewer=$!
# Match the last committed frame request by ID, excluding display sync callbacks.
resumed_callback() {
    awk -v resume="$resume" '
    NR <= resume && /wl_surface[#@][0-9]+\.frame\(/ {
        pending = $NF
        sub(/\)$/, "", pending)
    }
    NR <= resume && /wl_surface[#@][0-9]+\.commit\(/ && pending {
        id = pending
        pending = ""
        early = done = 0
    }
    id && index($0, id ".done(") {
        if (NR <= resume) early++
        done++
    }
    END { exit !(id && !early && done == 1) }
' bridge.err
}
for i in {1..100}; do
    kill -0 "$viewer"
    if grep -q '^frame ' resumed && grep -qx "Checked full frame $expected" resumed.err &&
       resumed_callback; then break; fi
    sleep .05
done
[[ $(awk '$1 == "frame" { print $4; exit }' resumed) == "$red" ]]
echo "Resumed frame $expected with red=$red"
grep -qx "Checked full frame $expected" resumed.err
resumed_callback || { echo "Expected one frame callback only after resume" >&2; exit 1; }
echo "PASS offscreen GPU playback, full-image paused repair and resume, partial raster updates and retry, stalled join, failed read, texture exhaustion, failed import, failed and lost releases, simulated context loss, raster input, GPU recovery and suspended callbacks"
