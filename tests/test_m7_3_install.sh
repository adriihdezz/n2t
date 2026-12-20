#!/usr/bin/env bash
# Linux, program and M6.2 dependencies, Info-ZIP, binutils and Typst.
set -euo pipefail
cd "$(dirname "$0")/.."
umask 077
root=$HOME/.n2t-m73-pkg
ghostty=$PWD/build/ghostty-vt
ghostty_license=$PWD/thirdparty/ghostty/LICENSE
core=$root/reloc-core
desktop=$root/reloc-desktop
mkdir "$root"
cleanup() {
    if [[ -S $root/n2t-manager-$UID/control ]]; then
        timeout 10 "$cli" shutdown || true
    fi
    find "$root" -type l -name '*ghostty*' -delete
    rm -rf -- "$root"
}
trap cleanup EXIT
trap 'echo "Failed at line $LINENO: $BASH_COMMAND" >&2' ERR
export HOME=$root TMPDIR=$root XDG_RUNTIME_DIR=$root
unset XDG_DATA_HOME XDG_CONFIG_HOME XDG_CACHE_HOME LD_LIBRARY_PATH N2T_TAB_FD N2T_TAB_SOCKET N2T_TABS
make -s package BUILD_DIR="$root/pkg"
# Simulate a Termux host with all pkg-config dependencies but no spawn library.
if TERMUX_VERSION=test CC=false PKG_CONFIG=true GHOSTTY="$ghostty" XDG_CACHE_HOME="$root/cache" \
    "$root/pkg/n2t" --headless 2>"$root/missing-spawn"; then exit 1; fi
grep -x 'n2t: missing required packages: libandroid-spawn' "$root/missing-spawn"
grep '^pkg install .*libandroid-spawn' "$root/missing-spawn"
[[ ! -e $root/cache ]]
unzip -q "$root/pkg/n2t-source.zip" -d "$root"
src=$root/n2t-source
for file in LICENSE thirdparty/{README.md,fstr.LICENSE,utf8proc/LICENSE.md} \
    docs/{expected-behavior,guide,product,research}.md examples/{demo,layout}/* \
    gui/n2t_origin.h plugins/x11/README.md tools/bench/README.md tools/{bench,cli}/native/*.c \
    docs/rfc/{LICENSE,*.typ} protocol/n2t* protocol/tests/*.{c,lua,zig,sh} libn2t/*.h \
    examples/external-*/{README.md,n2t-*} plugins/{commands,tabs}/*.[ch] plugins/*/*.n2t.json gui/*.n2t.json; do
    cmp "$file" "$src/$file"
done
[[ ! -e $src/build && ! -e $src/.git && ! -e $src/thirdparty/ghostty && ! -e $src/tests/bin ]]
echo 'PASS source ZIP, developer materials and notices'
make -s docs BUILD_DIR="$root"
for pdf in n2t-paper n2t-protocol; do
    test -s "$root/docs/$pdf.pdf"
done
echo 'PASS paper and protocol PDFs'
cd "$src"
notices=(LICENSE thirdparty/{README.md,conf.h,cum.h,flag.h,fstr.h,fstr.LICENSE,utf8proc/LICENSE.md})
install_notices() {
    mkdir "$1/notices"
    cp --parents "${notices[@]}" "$1/notices/"
    for file in "${notices[@]}"; do
        cmp "$file" "$1/notices/$file"
    done
}
cat >"$root/pkg-config" <<'EOF'
#!/usr/bin/env bash
case "${*,,}" in
    # Make probes optional desktop plugins even for core builds.
    "--exists wayland-server "*|"--exists x11 "*) exit 1 ;;
    *sdl*|*x11*|*xtst*|*wayland*|*cairo*|*poppler*|*libpng*|*fontconfig*|*ghostty*|*cef*)
        echo "$*" >>"$TMPDIR/denied"
        exit 1 ;;
esac
exec pkg-config "$@"
EOF
chmod +x "$root/pkg-config"
build=$root/build
make -sj6 core BUILD_DIR="$build" PKG_CONFIG="$root/pkg-config" CEF_LIB=/absent CEF_INCLUDE=/absent
[[ ! -e $root/denied && ! -e $build/plugins ]]
mkdir "$core"
install_notices "$core"
cp "$build"/{n2t,n2t-server,n2t_config.lua} "$core/"
for bin in "$core"/{n2t,n2t-server}; do
    deps=$(ldd "$bin")
    if grep -Ei 'not found|lib(SDL|X11|Xext|Xtst|xcb|wayland|ghostty|cef|cairo|poppler|png|fontconfig|EGL|GLX|GL\.)' <<<"$deps"; then
        exit 1
    fi
done
cli=$core/n2t
mkdir "$root/empty"
export N2T_PLUGIN_PATH=$root/empty
timeout 10 "$cli" server start | grep -x running
timeout 10 "$cli" server status | grep -x running
timeout 10 "$cli" server stop | grep -x stopped
echo 'PASS relocated headless core, linkage and service lifecycle'

make -sj6 programs BUILD_DIR="$build" GHOSTTY="$ghostty"
stage=$root/stage
mkdir -p "$stage/ghostty-vt/lib"
cp -a "$build"/{n2t,n2t-*,n2t_config.lua,plugins} "$stage/"
install_notices "$stage"
install -Dm644 "$ghostty_license" "$stage/notices/thirdparty/ghostty/LICENSE"
cp -a "$ghostty"/lib/libghostty-vt.so* "$stage/ghostty-vt/lib/"
mv "$stage" "$desktop"
cmp "$ghostty_license" "$desktop/notices/thirdparty/ghostty/LICENSE"
mv "$build" "$root/objects"
cd "$root"
for bin in n2t-term plugins/n2t-term; do
    readelf -d "$desktop/$bin" | grep RUNPATH | grep -F '$ORIGIN'
    deps=$(ldd "$desktop/$bin")
    grep -F "=> $desktop/" <<<"$deps" | grep libghostty-vt
    [[ $(realpath "$(awk '/libghostty-vt/ {print $3}' <<<"$deps")") == "$desktop"/ghostty-vt/lib/* ]]
done
cli=$desktop/n2t
export N2T_PLUGIN_PATH=$desktop/plugins
rows=$(timeout 15 "$cli" plugins)
for manifest in "$desktop"/plugins/*.n2t.json; do
    id=$(basename "$manifest" .n2t.json)
    grep -F "$desktop/plugins/n2t-$id"$'\t'  <<<"$rows" | grep 'selected$'
done
"$cli" shutdown
echo 'PASS relocated standard plugins and Ghostty'
for id in web pdf; do
    rm -f "$desktop/n2t-$id" "$desktop/plugins/"{n2t-$id,$id.n2t.json}
    if timeout 10 "$cli" "$id" >error 2>&1; then exit 1; fi
    grep -F "unavailable plugin $id" error
done
"$cli" shutdown
for bin in "$desktop"/{n2t,n2t-*,plugins/n2t-*}; do
    deps=$(ldd "$bin")
    if grep -Ei 'not found|lib(cef|poppler)' <<<"$deps"; then exit 1; fi
done
echo 'PASS optional apps omitted'
"$src/tests/test_m6_2_external.sh" "$root/objects" "$desktop"
