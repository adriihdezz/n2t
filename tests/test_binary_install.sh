#!/usr/bin/env bash
# Offline Linux integration test for the self-extracting release launcher.
set -euo pipefail
cd "$(dirname "$0")/.."
umask 077
root=$(mktemp -d "${TMPDIR:-$HOME}/n2t-binary.XXXXXXXX")
trap 'rm -rf -- "$root"' EXIT
trap 'echo "Failed at line $LINENO: $BASH_COMMAND" >&2' ERR
unset N2T_GHOSTTY_BUNDLE TAR_OPTIONS
assets=$root/assets
app=n2t-linux-x86_64-gnu.tar.gz
runtime=n2t-runtime-linux-x86_64-gnu.tar.gz
mkdir -p "$assets" "$root"/{bin,app,runtime/lib}

# No compiler, make, package manager, sudo or network access on the launcher PATH.
for tool in stat id readlink mkdir mktemp rm ln sha256sum tar gzip mv cp chmod; do
    ln -s "$(command -v "$tool")" "$root/bin/$tool"
done
cat > "$root/bin/uname" <<'EOF'
#!/bin/sh
case "$1" in -m) echo x86_64 ;; *) echo Linux ;; esac
EOF
cat > "$root/bin/getconf" <<'EOF'
#!/bin/sh
echo "glibc ${GLIBC:-2.41}"
EOF
cat > "$root/bin/curl" <<'EOF'
#!/bin/sh
set -eu
while [ "$#" -gt 0 ]; do
    case "$1" in
        -o) shift; out=$1 ;;
        https://*) url=$1 ;;
    esac
    shift
done
echo "$url" >> "$HOME/requests"
[ -z "${OFFLINE:-}" ] || exit 7
cp "$HOME/assets/${url##*/}" "$out"
EOF
cat > "$root/app/n2t" <<'EOF'
#!/bin/sh
set -eu
dir=${0%/*}
[ -L "$dir/runtime" ] && [ -f "$dir/runtime/lib/stub" ] || exit 1
[ "$N2T_PLUGIN_PATH" = custom ] && [ -z "${LD_LIBRARY_PATH+x}" ] || exit 1
read -r version < "$dir/version"
echo "$version ${0##*/} $# $*"
EOF
chmod +x "$root"/bin/{curl,uname,getconf} "$root/app/n2t"
cp "$root/app/n2t" "$root/app/n2t-server"
cp "$root/app/n2t" "$root/app/n2t-term"
archive() {
    (cd "$root/$2" && tar --sort=name --mtime=@0 --owner=0 --group=0 -czf "$assets/$1" *)
}
touch "$root/runtime/lib/stub"
archive "$runtime" runtime
launcher=$root/pkg/n2t
host=(env -i HOME="$root" PATH="$root/bin" N2T_PLUGIN_PATH=custom)
url=https://github.com/hugoocoto/n2t/releases/download
cache=$root/.cache/n2t/bin
runtime_sha=$(sha256sum < "$assets/$runtime" | cut -d' ' -f1)
: > "$root/expected"
for tag in "" v2 v3; do
    version=${tag:-nightly}
    echo "$version" > "$root/app/version"
    archive "$app" app
    N2T_BINARY_DIR="$assets" N2T_BINARY_TAG="$tag" tools/dist.sh package "$root/pkg"
    app_sha=$(sha256sum < "$assets/$app" | cut -d' ' -f1)
    if [[ $version == nightly ]]; then
        # A partial next upload must leave the published launcher usable on a cold cache.
        cp "$assets/$app" "$assets/${app%.tar.gz}-$app_sha.tar.gz"
        cp "$assets/$runtime" "$assets/${runtime%.tar.gz}-$runtime_sha.tar.gz"
        echo next > "$assets/$app"
        echo "$url/nightly/${runtime%.tar.gz}-$runtime_sha.tar.gz" >> "$root/expected"
        echo "$url/nightly/${app%.tar.gz}-$app_sha.tar.gz" >> "$root/expected"
    else
        echo "$url/$version/$app" >> "$root/expected"
    fi
    [[ $("${host[@]}" "$launcher" "two words") == "$version n2t 1 two words" ]]
    [[ "$cache/$app_sha-$runtime_sha/runtime" -ef "$cache/$runtime_sha" ]]
    [[ $("${host[@]}" OFFLINE=1 "$launcher" --headless --connect demo) == "$version n2t-term 2 --connect demo" ]]
    [[ $("${host[@]}" N2T_HEADLESS=1 "$launcher") == "$version n2t 1 --help" ]]
    diff -u <(sort "$root/expected") <(sort "$root/requests")
done
echo 'PASS binary updates, shared runtime, warm cache and headless dispatch'

: > "$root/requests"
fallback() {
    if "${host[@]}" PKG_CONFIG=false "$@" "$launcher" 2>"$root/error"; then exit 1; fi
    grep -q '^n2t: missing required tools: .*make .*cc' "$root/error"
    grep -q '^n2t: missing required packages: .*sdl3' "$root/error"
}
[[ $("${host[@]}" GLIBC=2.39 "$launcher" --help) == "v3 n2t 1 --help" ]]
fallback GLIBC=2.38
fallback N2T_FROM_SOURCE=1
fallback GHOSTTY="$root/custom"
[[ ! -s $root/requests ]]
fallback XDG_CACHE_HOME="$root/offline" OFFLINE=1
[[ -s $root/requests ]]
echo 'PASS source fallback on incompatible ABI, overrides and unavailable downloads'

for file in "$app" "$runtime"; do
    cp "$assets/$file" "$root/good"
    echo corrupt >> "$assets/$file"
    bad=$root/bad-$file
    if "${host[@]}" XDG_CACHE_HOME="$bad" "$launcher" 2>"$root/error"; then exit 1; fi
    grep -Fq "SHA-256 mismatch for $file. Refresh the launcher and any adjacent archives from the same release." "$root/error"
    if grep -q 'missing required tools' "$root/error"; then exit 1; fi
    [[ ! -e "$bad/n2t/bin/$app_sha-$runtime_sha" ]]
    mv "$root/good" "$assets/$file"
done
echo 'PASS corrupt app and runtime fail closed'

: > "$root/requests"
cp "$assets"/*.tar.gz "$root/pkg/"
pids=()
for i in 1 2 3; do
    "${host[@]}" XDG_CACHE_HOME="$root/cold" "$launcher" --help > "$root/out$i" &
    pids+=("$!")
done
for pid in "${pids[@]}"; do wait "$pid"; done
for i in 1 2 3; do grep -qx 'v3 n2t 1 --help' "$root/out$i"; done
[[ ! -s $root/requests ]]
echo 'PASS concurrent cold launches with adjacent archives'

mkdir -m 1777 "$root/shared"
shared=$root/shared/private
[[ $("${host[@]}" XDG_CACHE_HOME="$shared" "$launcher" --help 2>"$root/error") == "v3 n2t 1 --help" ]]
grep -Fq "bundled plugins reject writable ancestor $root/shared. Set XDG_CACHE_HOME" "$root/error"
chmod -t "$root/shared"
if "${host[@]}" XDG_CACHE_HOME="$shared" "$launcher" --help 2>"$root/error"; then exit 1; fi
grep -Fq "writable cache directory: $root/shared" "$root/error"
echo 'PASS sticky cache warning and unsafe cache rejection'

mkdir "$root/private"
chmod g+s "$root/private"
[[ $("${host[@]}" XDG_CACHE_HOME="$root/private" "$launcher" --help) == "v3 n2t 1 --help" ]]
echo 'PASS install under a private setgid cache directory'

ln -s "$(command -v unzip)" "$root/bin/unzip"
for timestamp in 200101010000 202001010000; do
    touch -t "$timestamp" "$assets/$app" "$assets/$runtime"
    before=$(stat -c %y "$assets/$app" "$assets/$runtime")
    N2T_EMBED_BINARIES=1 N2T_BINARY_DIR="$assets" tools/dist.sh package "$root/$timestamp"
    [[ $(stat -c %y "$assets/$app" "$assets/$runtime") == "$before" ]]
done
(cd "$root/202001010000" && sha256sum -c ../200101010000/{n2t,n2t-source.zip}.sha256)
for file in game-scene.h game-source.h remote-game.py test-production.py video-pairs.py debian-video.sh calibrate-video.py; do
    unzip -p "$root/202001010000/n2t-source.zip" "n2t-source/tools/bench/$file" | cmp - "tools/bench/$file"
done
echo 'PASS reproducible embedded package and unchanged archive timestamps'
: > "$root/requests"
[[ $("${host[@]}" XDG_CACHE_HOME="$root/embedded" OFFLINE=1 "$root/202001010000/n2t" --help) == "v3 n2t 1 --help" ]]
[[ ! -s $root/requests ]]
echo 'PASS embedded app and runtime on a cold offline cache'

# Plain GNU packages also inherit newer requirements from bundled libraries.
for floor in 2.35 2.43; do
    echo "$floor" > "$root/app/min-glibc"
    cp "$root/app/min-glibc" "$root/runtime/"
    archive "$app" app
    archive "$runtime" runtime
    N2T_EMBED_BINARIES=1 N2T_BINARY_DIR="$assets" tools/dist.sh package "$root/$floor"
    launcher=$root/$floor/n2t
    if [[ $floor == 2.35 ]]; then
        fallback GLIBC=2.38
        floor=2.39
    else
        fallback GLIBC=2.42
    fi
    [[ $("${host[@]}" GLIBC="$floor" "$launcher" --help) == "v3 n2t 1 --help" ]]
done
echo 'PASS plain glibc selection and target baseline'

# A private video build can require newer glibc even on the same target.
reject_video() {
    archive "$app" app
    archive "$runtime" runtime
    if N2T_BINARY_DIR="$assets" tools/dist.sh package "$root/crossed" 2>"$root/error"; then exit 1; fi
    grep -q "$1" "$root/error"
}
mkdir "$root/app/plugins" "$root/runtime/video"
for lib in libavcodec libavutil libswscale; do
    echo stub > "$root/runtime/video/$lib.so.1"
done
reject_video 'Incomplete video helpers'
cp "$root/app/n2t" "$root/app/plugins/n2t-video"
reject_video 'Incomplete video helpers'
mv "$root/app/plugins/n2t-video" "$root/app/n2t-video"
reject_video 'Incomplete video helpers'
ln -s ../n2t-video "$root/app/plugins/n2t-video"
reject_video 'Invalid video helper'
unlink "$root/app/plugins/n2t-video"
cp "$root/app/n2t" "$root/app/plugins/n2t-video"
chmod -x "$root/app/n2t-video"
reject_video 'Invalid video helper'
chmod +x "$root/app/n2t-video"
mv "$root/runtime/video" "$root/libs"
reject_video 'Missing video library'
mkdir "$root/runtime/video"
reject_video 'Missing video library'
for lib in libavcodec libavutil libswscale; do
    reject_video "Missing video library $lib"
    mv "$root/libs/$lib.so.1" "$root/runtime/video/"
done
echo 2.44 > "$root/app/min-glibc"
cp "$root/app/min-glibc" "$root/runtime/"
archive "$app" app
archive "$runtime" runtime
N2T_BINARY_TAG=v4 N2T_BINARY_DIR="$assets" tools/dist.sh package "$root/video"
launcher=$root/video/n2t
fallback GLIBC=2.39
fallback GLIBC=2.43
[[ ! -s $root/requests ]]
[[ $("${host[@]}" GLIBC=2.44 "$launcher" --help) == "v3 n2t 1 --help" ]]
echo 2.39 > "$root/runtime/min-glibc"
archive "$runtime" runtime
if N2T_BINARY_DIR="$assets" tools/dist.sh package "$root/mixed" 2>"$root/error"; then exit 1; fi
grep -q 'Invalid glibc ABI metadata' "$root/error"
echo 'PASS video ABI selection and mismatched archive rejection'
