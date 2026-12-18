#!/bin/bash
set -eu

# Each run gets fresh TCP counters. Never run ip or tc outside unshare.
for loss in 0 1; do
    unshare -Urn bash -eu -s -- "$1" "$loss" <<'RUN'
# Give netem individual segments instead of whole GSO batches.
ip link set lo mtu 1500 gso_max_segs 1 up
tc qdisc add dev lo root netem loss "$2%" seed 42
echo "Loopback TCP, netem loss $2%"
runtime=$(mktemp -d)
trap 'rmdir "$runtime"' EXIT
env -i HOME="$runtime" XDG_RUNTIME_DIR="$runtime" PATH="$PATH" \
    timeout 60 "$1/bench/zstd_replay" "$1/n2t-server" --rounds 3 --check-wire --latency

stats=$(tc -s qdisc show dev lo)
echo "$stats"
drops=$(sed -n 's/.*(dropped \([0-9]*\),.*/\1/p' <<<"$stats")
retrans=$(awk '/^Tcp:/ {if (col) {print $col; exit}
    for (i=2; i<=NF; i++) if ($i=="RetransSegs") col=i}' /proc/net/snmp)
echo "TCP RetransSegs=$retrans"
if (( $2 )); then
    test "$drops" -gt 0
    test "$retrans" -gt 0
else
    test "$drops" -eq 0
fi
RUN
done
