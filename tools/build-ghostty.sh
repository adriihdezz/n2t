#!/usr/bin/env bash
# Stage libghostty-vt shared libraries and headers for the release launcher.
set -euo pipefail
shopt -s nullglob

if (( $# < 2 )); then
    echo "usage: $0 OUTPUT_DIR TARGET [TARGET ...]" >&2
    exit 2
fi
mkdir -p -- "$1"
out=$(cd -- "$1" && pwd)
shift
cd "$(dirname "$0")/../thirdparty/ghostty"
tmp=$(mktemp -d "$out/.ghostty.XXXXXXXX")
trap 'rm -rf "$tmp"' EXIT

for id in "$@"; do
    case "$id" in
        linux-x86_64-gnu)   target=x86_64-linux-gnu.2.28 ;;
        linux-aarch64-gnu)  target=aarch64-linux-gnu.2.28 ;;
        linux-x86_64-musl)  target=x86_64-linux-musl ;;
        linux-aarch64-musl) target=aarch64-linux-musl ;;
        darwin-aarch64)     target=aarch64-macos ;;
        darwin-x86_64)      target=x86_64-macos ;;
        freebsd-x86_64)     target=x86_64-freebsd ;;
        *) echo "Unsupported Ghostty target: $id" >&2; exit 2 ;;
    esac

    echo "Building libghostty-vt for $target" >&2
    prefix=$tmp/$id
    # Keep Zig's C++ runtime out of non-glibc cross builds.
    simd=false
    [[ $id != *-gnu ]] || simd=true
    zig build -j3 -Demit-lib-vt -Doptimize=ReleaseFast -Dstrip=true \
        -Dcpu=baseline -Dsimd="$simd" -Dtarget="$target" --prefix "$prefix"
    mkdir "$out/$id" "$out/$id/lib"
    mv "$prefix/include" "$out/$id/"
    mv "$prefix"/lib/libghostty-vt{.so*,*.dylib} "$out/$id/lib/"
    [[ -s "$out/$id/include/ghostty/vt.h" ]]
    [[ -s "$out/$id/lib/libghostty-vt.so" || -s "$out/$id/lib/libghostty-vt.dylib" ]]
done
