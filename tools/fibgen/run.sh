#!/bin/bash
# Large-FIB benchmark: generates the data (if missing) and runs bench_fwd on it.
#   tools/fibgen/run.sh                    25K routes + 500 SIDs (default)
#   GEN_ARGS="--routes 100000 --sids 2000" tools/fibgen/run.sh   regenerate at another scale
#   PERF=1 tools/fibgen/run.sh             also perf stat cache/branch counters per run
# Logs: cmake-build-release/bench-logs/fib_<pcap>.log
set -euo pipefail
cd "$(dirname "$0")/../.."

BIN=./cmake-build-release/bench_fwd
CPU=${BENCH_CPU:-2}
SECONDS_PER_RUN=${BENCH_SECONDS:-3}
DATA=tests/data/bench/fib
LOG_DIR=cmake-build-release/bench-logs
mkdir -p "$LOG_DIR"

cmake --build cmake-build-release --target bench_fwd >/dev/null

if [[ -n ${GEN_ARGS:-} || ! -f $DATA/routes.txt ]]; then
  # shellcheck disable=SC2086
  python3 tools/fibgen/gen.py ${GEN_ARGS:-}
fi

n_routes=$(grep -c '^r ' "$DATA/routes.txt")
rows=()
for name in ipv6_64 mixed_64; do
  log=$LOG_DIR/fib_$name.log
  echo "running $name ..." >&2
  rc=0
  if [[ ${PERF:-0} == 1 ]]; then
    perf stat -e cycles,instructions,cache-references,cache-misses,L1-dcache-load-misses,branch-misses \
      -o "$log.perf" -- taskset -c "$CPU" "$BIN" "$DATA/$name.pcap" "$SECONDS_PER_RUN" 0 "$DATA/routes.txt" >"$log" 2>&1 || rc=$?
  else
    taskset -c "$CPU" "$BIN" "$DATA/$name.pcap" "$SECONDS_PER_RUN" 0 "$DATA/routes.txt" >"$log" 2>&1 || rc=$?
  fi
  if [[ $rc != 0 ]] || ! grep -q '^RESULT' "$log"; then
    echo "$name failed (exit $rc), see $log:" >&2
    grep -m3 -E 'error|failed' "$log" >&2 || tail -5 "$log" >&2
    exit 1
  fi
  read -r _ mpps ns p50 p99 p9999 max drops < <(grep '^RESULT' "$log")
  rows+=("| $name | $mpps | $ns | $p50 | $p99 | $p9999 | $max | $drops |")
done

echo
echo "**$(grep -m1 'model name' /proc/cpuinfo | cut -d: -f2 | sed 's/^ *//')**, CPU $CPU, ${SECONDS_PER_RUN} s per run, $n_routes routes, commit \`$(git rev-parse --short HEAD)\`"
echo
echo "| Traffic | Mpps | ns/pkt | p50 (µs) | p99 (µs) | p99.99 (µs) | max (µs) | Drops |"
echo "|---|---:|---:|---:|---:|---:|---:|---:|"
printf '%s\n' "${rows[@]}"

if [[ ${PERF:-0} == 1 ]]; then
  for name in ipv6_64 mixed_64; do
    echo
    echo "perf stat, $name:"
    grep -E 'cycles|instructions|misses|references' "$LOG_DIR/fib_$name.log.perf" | sed 's/^ */  /'
  done
fi
