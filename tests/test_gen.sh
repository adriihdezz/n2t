#!/bin/sh
set -eu
gen=${1:-tools/n2t-gen}
dir=$(mktemp -d)
trap 'rm -rf -- "$dir"' EXIT
for lang in c lua zig; do
    "$gen" --lang "$lang" protocol/n2t.json --check
    "$gen" --lang "$lang" protocol/n2t.json --out "$dir"
    "$gen" --lang "$lang" protocol/n2t.json --check --out "$dir"
done
printf 'stale\n' >> "$dir/n2t_proto.h"
if "$gen" --check protocol/n2t.json --out "$dir" 2>"$dir/error"; then exit 1; fi
grep -q 'missing or stale' "$dir/error"
for change in '.header[0][1]="u8"' '.groups.control[0].opcode="0x0002"' \
    '.records.header=[]' '.enums.client_role.PLUGIN=256' '.records.cell[0][2]="missing"' \
    '.records.cell[0][0]="row"' '.max_payload_len=12' '.magic="bad"'; do
    jq "$change" protocol/n2t.json > "$dir/bad.json"
    if "$gen" "$dir/bad.json" 2>"$dir/error"; then
        echo "accepted invalid schema with $change" >&2
        exit 1
    fi
done
jq '.records.test_item=[["item_id","u32"]]' protocol/n2t.json > "$dir/custom.json"
"$gen" "$dir/custom.json"
grep -q n2t_encode_test_item "$dir/n2t_proto.c"
echo 'Generator output, schema changes and invalid schemas passed'
