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
EOF
        cat >> n2t <<'EOF'
GHOSTTY_URL="https://github.com/ghostty-org/ghostty.git"
CACHE_ROOT="${XDG_CACHE_HOME:-$HOME/.cache}/n2t"
CACHE="$CACHE_ROOT/$HASH"
target=programs
app=n2t
os=$(uname -s 2>/dev/null || :)
case "${PREFIX:-${prefix:-}}" in
    /data/data/com.termux/*) os=Android ;;
esac
if [ -n "${TERMUX_VERSION:-}" ] || [ "$(uname -o 2>/dev/null || :)" = Android ]; then
    os=Android
fi
if [ "${1:-}" = --headless ]; then
    target=term
    shift
fi
if [ "${N2T_HEADLESS:-}" = 1 ] || [ "$os" = Android ]; then
    target=term
fi
if [ "$target" = term ]; then
    CACHE=$CACHE-term
    [ "$#" -eq 0 ] && set -- --help
    case "$1" in
        --connect|--connect=*) app=n2t-term ;;
    esac
fi
if [ -x "$CACHE/build/$app" ] && [ -f "$CACHE/.built" ]; then
    exec "$CACHE/build/$app" "$@"
fi
case "$os" in
    Darwin|FreeBSD|OpenBSD) make_bin=gmake ;;
    *) make_bin=make ;;
esac
CC_BIN="${CC:-cc}"
CXX_BIN="${CXX:-c++}"
PC_BIN="${PKG_CONFIG:-pkg-config}"
HAVE_GHOSTTY=0
ext=so
[ "$os" = Darwin ] && ext=dylib
if [ -n "${GHOSTTY:-}" ] && [ -f "$GHOSTTY/lib/libghostty-vt.$ext" ]; then
    HAVE_GHOSTTY=1
fi
missing_tools=""
for t in unzip "$make_bin" "$CC_BIN" "$CXX_BIN" "$PC_BIN"; do
    command -v "$t" >/dev/null 2>&1 || missing_tools="$missing_tools $t"
done
if [ "$HAVE_GHOSTTY" -eq 0 ]; then
    for t in zig git; do
        command -v "$t" >/dev/null 2>&1 || missing_tools="$missing_tools $t"
    done
fi
missing_pkgs=""
if command -v "$PC_BIN" >/dev/null 2>&1; then
    check_lua() {
        if [ -n "${LUA_PKG:-}" ]; then
            "$PC_BIN" --exists "$LUA_PKG"
            return
        fi
        for p in lua lua5.4 lua-5.4 lua5.3 luajit; do
            "$PC_BIN" --exists "$p" && return 0
        done
        return 1
    }
    check_lua 2>/dev/null || missing_pkgs="$missing_pkgs lua"
    check_packages() {
        for p in "$@"; do
            "$PC_BIN" --exists "$p" 2>/dev/null || missing_pkgs="$missing_pkgs $p"
        done
    }
    check_packages liblz4 libzstd libsodium jsoncpp libpng
    if [ "$target" = programs ]; then
        check_packages sdl3 sdl3-ttf poppler-glib cairo
    fi
fi
if [ "$os" = Android ] && command -v "$CC_BIN" >/dev/null 2>&1; then
    printf '%s\n' '#include <spawn.h>' \
        'int main(void) { posix_spawn_file_actions_t a; return posix_spawn_file_actions_init(&a); }' |
        "$CC_BIN" -x c - -landroid-spawn -o /dev/null 2>/dev/null || missing_pkgs="$missing_pkgs libandroid-spawn"
fi
if [ -n "$missing_tools$missing_pkgs" ]; then
    [ -n "$missing_tools" ] && printf 'n2t: missing required tools:%s\n' "$missing_tools" >&2
    [ -n "$missing_pkgs" ] && printf 'n2t: missing required packages:%s\n' "$missing_pkgs" >&2
    case "$os" in
        Android) manager=termux ;;
        Darwin) manager=brew ;;
        FreeBSD) manager=pkg ;;
        OpenBSD) manager=pkg_add ;;
        *)
            manager=
            for m in pacman apt-get dnf zypper apk brew pkg_add; do
                if command -v "$m" >/dev/null 2>&1; then
                    manager=$m
                    break
                fi
            done ;;
    esac
    extra=
    [ "$HAVE_GHOSTTY" -eq 1 ] || extra=" git zig"
    desktop=
    case "$manager" in
        termux)
            install="pkg install unzip make clang pkg-config lua54 liblz4 zstd libsodium jsoncpp libpng libandroid-spawn" ;;
        pacman)
            install="sudo pacman -S base-devel unzip pkgconf lua lz4 zstd libsodium jsoncpp libpng"
            desktop=" sdl3 sdl3_ttf poppler-glib cairo fontconfig" ;;
        apt-get)
            install="sudo apt-get update && sudo apt-get install -y unzip build-essential pkg-config liblua5.4-dev liblz4-dev libzstd-dev libsodium-dev libjsoncpp-dev libpng-dev"
            desktop=" libsdl3-dev libsdl3-ttf-dev libpoppler-glib-dev libcairo2-dev libfontconfig-dev"
            if [ "$HAVE_GHOSTTY" -eq 0 ] && ! apt-cache show zig >/dev/null 2>&1; then
                extra=" git"
                command -v zig >/dev/null 2>&1 || echo "n2t: install Zig separately or set GHOSTTY to a libghostty-vt prefix." >&2
            fi ;;
        dnf)
            install="sudo dnf install unzip make gcc gcc-c++ pkgconf-pkg-config lua-devel lz4-devel libzstd-devel libsodium-devel jsoncpp-devel libpng-devel"
            desktop=" SDL3-devel SDL3_ttf-devel poppler-glib-devel cairo-devel fontconfig-devel" ;;
        zypper)
            install="sudo zypper install unzip make gcc gcc-c++ pkg-config lua54-devel liblz4-devel libzstd-devel libsodium-devel jsoncpp-devel libpng16-devel"
            desktop=" SDL3-devel SDL3_ttf-devel libpoppler-glib-devel cairo-devel fontconfig-devel" ;;
        apk)
            install="sudo apk add unzip build-base pkgconf lua5.4-dev lz4-dev zstd-dev libsodium-dev jsoncpp-dev libpng-dev"
            desktop=" sdl3-dev sdl3_ttf-dev poppler-dev cairo-dev fontconfig-dev" ;;
        brew)
            install="brew install unzip make pkgconf lua lz4 zstd libsodium jsoncpp libpng"
            desktop=" sdl3 sdl3_ttf poppler cairo fontconfig" ;;
        pkg)
            install="sudo pkg install unzip gmake pkgconf lua54 liblz4 zstd libsodium jsoncpp png"
            desktop=" sdl3 sdl3_ttf poppler-glib cairo fontconfig" ;;
        pkg_add)
            install="doas pkg_add unzip gmake lua%5.4 lz4 zstd libsodium jsoncpp png"
            desktop=" sdl3 poppler cairo"
            if [ "$target" = programs ]; then
                echo "n2t: install SDL3_ttf separately if missing, or use --headless." >&2
            fi ;;
        *) install= ;;
    esac
    [ "$target" = programs ] || desktop=
    if [ -n "$install" ]; then
        printf 'n2t: install build dependencies with:\n%s%s%s\n' "$install" "$extra" "$desktop" >&2
    else
        printf 'n2t: install build dependencies first (or run "unzip %s" to inspect the source).\n' "$0" >&2
    fi
    exit 1
fi
rm -rf "$CACHE"
mkdir -p "$CACHE"
trap 'rm -rf "$CACHE"' EXIT HUP INT TERM
printf 'n2t: first run: extracting and building in %s...\n' "$CACHE" >&2
unzip -q "$0" -d "$CACHE"
SRC="$CACHE/n2t-source"
if [ "$HAVE_GHOSTTY" -eq 0 ]; then
    mkdir -p "$SRC/thirdparty/ghostty"
    git -C "$SRC/thirdparty/ghostty" init -q
    git -C "$SRC/thirdparty/ghostty" fetch --depth 1 "$GHOSTTY_URL" "$GHOSTTY_REV"
    git -C "$SRC/thirdparty/ghostty" checkout -q FETCH_HEAD
else
    mkdir -p "$CACHE/build"
    ln -s "$(cd "$GHOSTTY" && pwd)" "$CACHE/build/ghostty-vt"
fi
JOBS=$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 4)
(cd "$SRC" && "$make_bin" -j"$JOBS" "$target" BUILD_DIR=../build GHOSTTY=../build/ghostty-vt) >&2
touch "$CACHE/.built"
trap - EXIT HUP INT TERM
exec "$CACHE/build/$app" "$@"
exit $?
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
