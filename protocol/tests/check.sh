#!/bin/sh
# From the repository root after building n2t-server in the supplied directory.
set -eu
d=${1:?pass the isolated build directory}
set --
for obj in "$d"/obj/server/*.o; do
    case "$obj" in */main.o) continue ;; esac
    set -- "$@" "$obj"
done
for test in desktop management; do
    cc ${CFLAGS:-} -Wall -Wextra -Iserver -Iprotocol -Ilibn2t "protocol/tests/$test.c" \
        "$@" "$d/libn2t.a" \
        -Wl,--wrap=clock_gettime -o "$d/$test" -llz4 -lzstd -lsodium -pthread -llua -lm
done
"$d/desktop"
mkdir -p -m 700 "$d/history"
"$d/management" "$d/history"
cc ${CFLAGS:-} -Wall -Wextra -Iprotocol -Ilibn2t protocol/tests/interop.c "$d/libn2t.a" \
    -o "$d/interop" -llz4 -lzstd -lsodium -pthread -lm
"$d/interop" > "$d/c.bin"
luac -p protocol/n2t_proto.lua
lua protocol/tests/interop.lua < "$d/c.bin" > "$d/lua.bin"
cp protocol/n2t_proto.zig protocol/tests/interop.zig "$d/"
zig test "$d/interop.zig" --cache-dir "$d/cache" --global-cache-dir "$d/global"
