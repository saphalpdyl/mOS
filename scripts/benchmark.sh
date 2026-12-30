#!/bin/bash
# Runs bench_fwd over every bench pcap and prints a Markdown table.
# Full per-run output goes to cmake-build-release/bench-logs/<pcap>.log.
set -euo pipefail

BIN=./cmake-build-release/bench_fwd
CPU=${BENCH_CPU:-2}
SECONDS_PER_RUN=${BENCH_SECONDS:-3}
LOG_DIR=cmake-build-release/bench-logs
mkdir -p "$LOG_DIR"

# label:pcap-prefix:sizes
RUNS=(
  "IPv6 forward:ipv6:64 1200 1500"
  "SRv6 End.X:srv6_endx:160 1200 1500"
  "SRv6 End:srv6_end:160 1200 1500"
  "SRv6 End.DT6:srv6_dt6:160 1200 1500"
  "SRv6 H.Encaps (3 SIDs):srv6_encap:64 1200 1500"
  "SRv6 H.Encaps.Red (3 SIDs):srv6_encap_red:64 1200 1500"
  "SRv6 H.Encaps (6 SIDs, slow path):srv6_encap_6sid:64 1200 1500"
  "ESP encrypt (AES-128-GCM, tunnel):esp_encrypt:64 1200 1500"
  "ESP decrypt (AES-128-GCM, tunnel):esp_decrypt:64 1200 1500"
)

rows=()
for run in "${RUNS[@]}"; do
  IFS=: read -r label prefix sizes <<<"$run"
  for s in $sizes; do
    name=${prefix}_$s
    echo "running $name ..." >&2
    taskset -c "$CPU" "$BIN" "tests/data/bench/$name.pcap" "$SECONDS_PER_RUN" >"$LOG_DIR/$name.log" 2>&1
    read -r _ mpps ns p50 p99 p9999 max drops < <(grep '^RESULT' "$LOG_DIR/$name.log")
    gbps=$(awk -v m="$mpps" -v s="$s" 'BEGIN { printf "%.1f", m * s * 8 / 1000 }')
    rows+=("| $label | $s | $mpps | $ns | $gbps | $p50 | $p99 | $p9999 | $max | $drops |")
  done
done

cpu_model=$(grep -m1 'model name' /proc/cpuinfo | cut -d: -f2 | sed 's/^ *//')
echo
echo "**$cpu_model**, pinned to CPU $CPU, ${SECONDS_PER_RUN} s per run, commit \`$(git rev-parse --short HEAD)\`, $(date +%F)"
echo
echo "| Traffic | Frame (B) | Mpps | ns/pkt | Gbit/s | p50 (µs) | p99 (µs) | p99.99 (µs) | max (µs) | Drops |"
echo "|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|"
printf '%s\n' "${rows[@]}"
echo
echo "Null backend, no NIC: Gbit/s is Mpps × frame size, not wire rate. Latency is per 256-packet frame (one \`run_once\`). Encap and ESP encrypt frame sizes are before encap; ESP decrypt sizes are the inner frame. ESP has no anti-replay yet, so the same packets decrypt forever."
echo "Logs: \`$LOG_DIR/\`" >&2
