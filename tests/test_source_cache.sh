#!/usr/bin/env bash
# Offline launcher regression with a stub build and real cache directories.
set -euo pipefail
cd "$(dirname "$0")/.."
root=$(mktemp -d "${TMPDIR:-$HOME}/n2t-source.XXXXXXXX")
trap 'rm -rf -- "$root"' EXIT
trap 'echo "Failed at line $LINENO: $BASH_COMMAND" >&2' ERR
unset N2T_BINARY_DIR N2T_GHOSTTY_BUNDLE
tools/dist.sh package "$root/pkg"
mkdir -p "$root"/{a,b}/vt/lib "$root/bin"
touch "$root"/{a,b}/vt/lib/libghostty-vt.so
cat > "$root/bin/make" <<'EOF'
#!/bin/sh
set -eu
[ -z "${FAIL:-}" ] || exit 42
if [ -n "${RACE:-}" ]; then
    touch "$HOME/$RACE.ready"
    for i in $(seq 100); do
        [ -f "$HOME/1.ready" ] && [ -f "$HOME/2.ready" ] && break
        sleep .05
    done
    [ -f "$HOME/1.ready" ] && [ -f "$HOME/2.ready" ] || exit 1
fi
# Source builds use adjacent plugins when the canonical and compiled paths match.
(cd ../build && pwd -P) > ../build/compiled-path
printf '#!/bin/sh\ncd "${0%%/*}/ghostty-vt" && pwd -P\n' > ../build/n2t
chmod +x ../build/n2t
EOF
chmod +x "$root/bin/make"
export HOME=$root PATH="$root/bin:$PATH" PKG_CONFIG=true XDG_CACHE_HOME="$root/cache"
launcher=$root/pkg/n2t
cd "$root/a"
export GHOSTTY=vt
[[ $("$launcher") == "$root/a/vt" ]]
GHOSTTY=../b/vt FAIL=1 "$launcher" && exit 1
[[ $? == 42 ]]
[[ $(FAIL=1 "$launcher") == "$root/a/vt" ]]
cd "$root/b"
[[ $("$launcher") == "$root/b/vt" ]]
[[ $(FAIL=1 GHOSTTY="$root/b/vt" "$launcher") == "$root/b/vt" ]]
echo 'PASS failed replacement and relative Ghostty prefixes'

export XDG_CACHE_HOME=$root/cold
RACE=1 "$launcher" > "$root/out1" &
first=$!
RACE=2 "$launcher" > "$root/out2" &
second=$!
wait "$first"
wait "$second"
[[ $(<"$root/out1") == "$root/b/vt" && $(<"$root/out2") == "$root/b/vt" ]]
[[ $(find "$root/cold" -name .built | wc -l) == 1 ]]
echo 'PASS concurrent source builds'

builds=("$root"/cold/n2t/*/build)
build=${builds[0]}
[[ $(<"$build/compiled-path") == "$(cd "$build" && pwd -P)" ]]
echo 'PASS published CLI retains its compiled plugin root'

rm "$build/n2t"
[[ $("$launcher") == "$root/b/vt" ]]
[[ $(FAIL=1 "$launcher") == "$root/b/vt" ]]
echo 'PASS repair of missing cached executable'

unset GHOSTTY
mkdir -p "$root"/{a,b}/vt/include/ghostty
touch "$root"/{a,b}/vt/include/ghostty/vt.h
cat > "$root/bin/cc" <<'EOF'
#!/bin/sh
while [ "$1" != -o ]; do shift; done
printf '#!/bin/sh\necho 1.1.1\n' > "$2"
chmod +x "$2"
EOF
chmod +x "$root/bin/cc"
export CC=cc
[[ $(PREFIX="$root/a/vt" "$launcher") == "$root/a/vt" ]]
rm "$root/a/vt/lib/libghostty-vt.so"
[[ $(PREFIX="$root/b/vt" "$launcher") == "$root/b/vt" ]]
echo 'PASS replacement of missing auto-detected Ghostty library'
