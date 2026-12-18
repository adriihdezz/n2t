#!/usr/bin/env bash
# Only the full snapshot includes the pinned Ghostty source.
set -euo pipefail
export LC_ALL=C
unset TAR_OPTIONS
umask 022
cd "$(dirname "$0")/.."
# Select inputs without recursing into local state.
inputs=(
    .gitignore LICENSE Makefile README.md CONTRIBUTING.md docs/{expected-behavior,guide,product,research}.md
    examples/{demo,layout}/*.[ch] examples/{demo,layout}/*.n2t.json examples/demo/demo_lua.lua
    examples/external-{app,picker,viewer}/README.md
    examples/external-{app/n2t-counter,picker/n2t-alt-picker,viewer/n2t-alt-viewer}
    plugins/picker/picker_ui.inc
    protocol/tests/*.{c,lua,zig,sh} docs/rfc/{LICENSE,*.typ}
    contrib/{foot,tmux}.lua
    {gui,gui/wasm,libn2t,server}/*.{c,h}
    plugins/{board,commands,files,image,imgui,nvim,pdf,picker,tabs,term,web,wl}/*.[ch]
    plugins/connect/*.[ch] plugins/connect/connect.mk
    plugins/x11/*.[ch] plugins/x11/x11.mk
    plugins/*/*.n2t.json gui/*.n2t.json
    gui/wasm/{README.md,index.html} plugins/{web,x11}/README.md
    protocol/n2t.json protocol/n2t_proto.{c,h,lua,zig}
    tests/*.{c,h,lua,qml,sh} tests/native/*.{cpp,hpp,mk,sh}
    tools/{dist.sh,n2t-gen,n2t_bridge.c} tools/gen/*.{in,lua}
    tools/cli/n2t_config.lua tools/bench/*.{c,lua,md,mk,patch,sh}
    tools/{bench,cli}/native/*.{c,cpp,hpp,mk} tools/cli/native/*.h
    thirdparty/utf8proc/{utf8proc.c,utf8proc.h,utf8proc_data.c,LICENSE.md}
    thirdparty/{README.md,conf.h,cum.h,flag.h,fstr.h,fstr.LICENSE}
)
revision=ebb232093749521599599e4f9455b6cad84d7ac8
if [[ ${1:-} == package ]]; then
    name=n2t-source
    out=${2:?Missing build directory}
    if [[ $(realpath -ms -- "$out") != "$(realpath -m -- "$out")" ]]; then
        echo "Refusing linked package directory: $out" >&2
        exit 1
    fi
else
    name=n2t-snapshot
    out=${DIST_DIR:-build/dist}
    inputs+=(
        .gitmodules ROADMAP.md docs/rfc/n2t-protocol.pdf
        docs/paper/{*.typ,refs.bib,n2t-paper.pdf}
        docs/paper/bench-results/{*.json,*.typ,p7.2-benchmark.pdf,p7.2-ssh-benchmark.pdf}
    )
    ghostty=thirdparty/ghostty
    if [[ ! -e "$ghostty/.git" ]] ||
        ! head=$(git -C "$ghostty" rev-parse --verify HEAD) ||
        [[ "$head" != "$revision" ]] ||
        ! changes=$(git --no-optional-locks -C "$ghostty" status --porcelain -unormal) ||
        [[ -n "$changes" ]]; then
        printf 'Packaging requires a clean Ghostty checkout at %s in %s.\n' \
            "$revision" "$ghostty" >&2
        exit 1
    fi
    for target in "$out/$name.tar.gz"{,.sha256}; do
        if [[ -e "$target" || -L "$target" ]]; then
            echo "Snapshot archive or checksum already exists. Set DIST_DIR to a fresh directory." >&2
            exit 1
        fi
    done
fi
for file in "${inputs[@]}"; do
    if [[ ! -f "$file" || "$file" == *$'\n'* || $(realpath --relative-to=. "$file") != "$file" ]]; then
        printf 'Missing or linked snapshot input: %s\n' "$file" >&2
        exit 1
    fi
done
mkdir -p -- "$out"
tmp=$(mktemp -d -- "$out/.stage.XXXXXXXX")
trap 'rm -rf -- "$tmp"' EXIT
root="$tmp/$name"
mkdir -- "$root"
tar --no-recursion --hard-dereference -cf - "${inputs[@]}" | tar -xf - -C "$root"
revision=ebb232093749521599599e4f9455b6cad84d7ac8
if [[ ${1:-} == package ]]; then
    (
        cd -- "$tmp"
        export TZ=UTC
        unset ZIP ZIPOPT
        chmod -R u=rwX,go=rX "$name"
        find "$name" -exec touch -t 198001010000 {} +
        find "$name" -print | sort | zip -qX -MM -@ "$name.zip"
        sha256sum "$name.zip" > "$name.zip.sha256"
        sha256sum -c "$name.zip.sha256"
        hash=$(cut -d' ' -f1 "$name.zip.sha256")
        cat > n2t <<EOF
#!/bin/sh
set -eu
HASH="$hash"
GHOSTTY_REV="$revision"
GHOSTTY_URL="https://github.com/ghostty-org/ghostty.git"
CACHE_ROOT="\${XDG_CACHE_HOME:-\$HOME/.cache}/n2t"
CACHE="\$CACHE_ROOT/\$HASH"
if [ -x "\$CACHE/build/n2t" ] && [ -f "\$CACHE/.built" ]; then
    exec "\$CACHE/build/n2t" "\$@"
fi
case "\$0" in
    /*) SELF="\$0" ;;
    */*) SELF="\$(cd "\$(dirname "\$0")" && pwd)/\$(basename "\$0")" ;;
    *) SELF="\$(command -v "\$0")" ;;
esac
CC_BIN="\${CC:-cc}"
CXX_BIN="\${CXX:-c++}"
PC_BIN="\${PKG_CONFIG:-pkg-config}"
HAVE_GHOSTTY=0
if [ -n "\${GHOSTTY:-}" ] && { [ -f "\$GHOSTTY/lib/libghostty-vt.so" ] || [ -f "\$GHOSTTY/lib/libghostty-vt.dylib" ]; }; then
    HAVE_GHOSTTY=1
fi
missing_tools=""
for t in unzip make "\$CC_BIN" "\$CXX_BIN" "\$PC_BIN"; do
    command -v "\$t" >/dev/null 2>&1 || missing_tools="\$missing_tools \$t"
done
if [ "\$HAVE_GHOSTTY" -eq 0 ]; then
    for t in zig git; do
        command -v "\$t" >/dev/null 2>&1 || missing_tools="\$missing_tools \$t"
    done
fi
missing_pkgs=""
if command -v "\$PC_BIN" >/dev/null 2>&1; then
    lua_ok=0
    for p in \${LUA_PKG:-lua lua5.4 lua5.3 luajit}; do
        if "\$PC_BIN" --exists "\$p" 2>/dev/null; then
            lua_ok=1
            break
        fi
    done
    [ "\$lua_ok" -eq 1 ] || missing_pkgs="\$missing_pkgs lua"
    for p in liblz4 libzstd libsodium jsoncpp sdl3 sdl3-ttf libpng poppler-glib cairo; do
        "\$PC_BIN" --exists "\$p" 2>/dev/null || missing_pkgs="\$missing_pkgs \$p"
    done
fi
if [ -n "\$missing_tools\$missing_pkgs" ]; then
    [ -n "\$missing_tools" ] && printf 'n2t: missing required tools:%s\n' "\$missing_tools" >&2
    [ -n "\$missing_pkgs" ] && printf 'n2t: missing required pkg-config packages:%s\n' "\$missing_pkgs" >&2
    printf 'n2t: install build dependencies first (or run "unzip %s" to inspect the source).\n' "\$0" >&2
    exit 1
fi
rm -rf "\$CACHE"
mkdir -p "\$CACHE"
trap 'rm -rf "\$CACHE"' EXIT HUP INT TERM
printf 'n2t: first run: extracting and building in %s...\n' "\$CACHE" >&2
unzip -q "\$SELF" -d "\$CACHE"
SRC="\$CACHE/n2t-source"
if [ "\$HAVE_GHOSTTY" -eq 0 ]; then
    mkdir -p "\$SRC/thirdparty/ghostty"
    git -C "\$SRC/thirdparty/ghostty" init -q
    git -C "\$SRC/thirdparty/ghostty" fetch --depth 1 "\$GHOSTTY_URL" "\$GHOSTTY_REV"
    git -C "\$SRC/thirdparty/ghostty" checkout -q FETCH_HEAD
fi
JOBS=\$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 4)
if [ "\$HAVE_GHOSTTY" -eq 1 ]; then
    make -C "\$SRC" -j"\$JOBS" programs BUILD_DIR="\$CACHE/build" GHOSTTY="\$GHOSTTY"
else
    make -C "\$SRC" -j"\$JOBS" programs BUILD_DIR="\$CACHE/build"
fi
touch "\$CACHE/.built"
trap - EXIT HUP INT TERM
exec "\$CACHE/build/n2t" "\$@"
exit \$?
EOF
        cat "$name.zip" >> n2t
        zip -qA n2t
        chmod 755 n2t
        sha256sum n2t > n2t.sha256
        sha256sum -c n2t.sha256
    )
    mv -fT -- "$tmp/$name.zip" "$out/$name.zip"
    mv -fT -- "$tmp/$name.zip.sha256" "$out/$name.zip.sha256"
    mv -fT -- "$tmp/n2t" "$out/n2t"
    mv -fT -- "$tmp/n2t.sha256" "$out/n2t.sha256"
    exit 0
fi
mkdir -p "$root/$ghostty"
git -C "$ghostty" archive "$revision" | tar -xf - -C "$root/$ghostty"
tar --format=gnu --sort=name --mtime=@0 --owner=0 --group=0 --numeric-owner \
    --mode='u+rw,go+r,go-w,a+X' \
    -C "$tmp" -cf - "$name" | gzip -n > "$tmp/$name.tar.gz"
(
    cd "$tmp"
    sha256sum "$name.tar.gz" > "$name.tar.gz.sha256"
    sha256sum -c "$name.tar.gz.sha256"
)
ln -T "$tmp/$name.tar.gz" "$out/$name.tar.gz"
ln -T "$tmp/$name.tar.gz.sha256" "$out/$name.tar.gz.sha256"
