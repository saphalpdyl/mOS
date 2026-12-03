#!/usr/bin/env bash
# Runs the bench unikernel with ONLY its vCPU thread on BENCH_CPU.
# kraft and QEMU's other threads stay on OTHER_CPUS so they never preempt the vCPU.
#
#   BENCH_CPU=2 OTHER_CPUS=4-7 RUNS=5 scripts/bench_unikernel_pinned.sh
set -euo pipefail

BENCH_CPU=${BENCH_CPU:-2}
OTHER_CPUS=${OTHER_CPUS:-4-7}
DURATION=${DURATION:-5}
DELAY=${DELAY:-4} # bench spins this long before measuring; we pin during it
RUNS=${RUNS:-1}
MEM=${MEM:-512M}

cd "$(dirname "$0")/../unikraft"

run_once() {
	local log kraft_pid qpid="" tid=""
	log=$(mktemp)

	taskset -c "$OTHER_CPUS" kraft run --no-prompt --rm -M "$MEM" --plat qemu --arch x86_64 \
		. -- - "$DURATION" "$DELAY" >"$log" 2>&1 &
	kraft_pid=$!

	# Wait until the bench is spinning in its delay
	for _ in $(seq 100); do
		grep -q "waiting" "$log" && break
		sleep 0.1
	done
	qpid=$(pgrep -n -x qemu-system-x86 || true)
	if [[ -z $qpid ]]; then
		echo "qemu not found"; cat "$log"
		kill "$kraft_pid" 2>/dev/null || true; rm -f "$log"
		return 1
	fi
	sleep 1

	# vCPU = the busiest QEMU thread (it's spinning at 100%)
	tid=$(ps -T -p "$qpid" -o spid=,pcpu= | sort -k2 -nr | awk 'NR==1 {print $1}')
	taskset -p -c "$BENCH_CPU" "$tid" >/dev/null
	echo "vCPU thread $tid -> cpu $BENCH_CPU (rest on $OTHER_CPUS)"

	wait "$kraft_pid" || true
	grep -E "Mpps" "$log" || true
	tail -4 "$log"
	rm -f "$log"
}

# Ctrl+C: don't leave a VM spinning on BENCH_CPU
trap 'pkill -P $$ kraft 2>/dev/null || true' EXIT

for ((i = 1; i <= RUNS; i++)); do
	echo "== run $i"
	run_once
done
