#!/usr/bin/env bash
# Benchmarks the checked-out commit on the X520: build, boot, start the dcores, send a TRex
# profile, print the TX Mpps.
#
#   scripts/bench_hw.sh
#   EXTRA_DEFS=-DBENCH_PROBES scripts/bench_hw.sh      # with per-node probes
#   MIN_MPPS=6.0 git bisect run scripts/bench_hw.sh    # 0 good, 1 bad, 125 skip
#
set -uo pipefail

PROFILE=${PROFILE:-$HOME/tools/trex/ipv6_fib_mixed.py}
DURATION=${DURATION:-30}  # seconds of traffic
SKIP=${SKIP:-5}           # first per-second lines to ignore (ramp-up)
MULT=${MULT:-100%}        # TRex rate
EXTRA_DEFS=${EXTRA_DEFS:-}
MIN_MPPS=${MIN_MPPS:-}
SKIP_BUILD=${SKIP_BUILD:-0}
QEMU_CPUS=${QEMU_CPUS:-9,25}       # host CPUs for QEMU
DCORE_CPU=${DCORE_CPU:-10}         # host CPU for the dcore vCPU
X520_PCI=${X520_PCI:-0000:01:00.1}

TREX_API=$HOME/tools/trex/v3.08/automation/trex_control_plane/interactive
TREX_SERVER=${TREX_SERVER:127.0.0.1}
MOS_ADDR=10.0.0.2:7600

ROOT=$(cd "$(dirname "$0")/.." && pwd)
UK=$ROOT/unikraft
REV=$(git -C "$ROOT" rev-parse --short HEAD)
LOG=$(mktemp /tmp/mos-bench.XXXXXX.log)
PIDFILE=/tmp/mos-bench-qemu.pid

# Its own build dir, so your moxy-82599-build is never touched. One per EXTRA_DEFS, because make
# doesn't rebuild when only the flags change.
BUILD_DIR=$UK/.unikraft/bench-build
[[ -n $EXTRA_DEFS ]] && BUILD_DIR+=-$(tr -c 'A-Za-z0-9' '_' <<<"$EXTRA_DEFS")

# Exit 125 tells git bisect "can't test this commit, skip it"
give_up() {
	echo "bench_hw: $REV: $*" >&2
	exit 125
}

stop_qemu() {
	[[ -f $PIDFILE ]] && kill "$(cat "$PIDFILE")" 2>/dev/null
	rm -f "$PIDFILE"
}

# Same as `make moxy-82599-build`, called directly because older commits don't have that target.
# Both flags: older commits use MOXY_DRIVER
build() {
	EXTRA_CFLAGS="-DMOXY_DRIVER -DMOXY_82599_DRIVER $EXTRA_DEFS" make -s -C "$UK/.unikraft/unikraft" \
		A="$UK" \
		L="$UK/.unikraft/libs/musl:$UK/.unikraft/libs/lwip" \
		O="$BUILD_DIR" \
		C="$UK/.config.mos-kernel_qemu-x86_64" \
		-j"$(nproc)" >/dev/null || give_up "kernel build failed"

	make -s -C "$ROOT/go" mosctl >/dev/null || give_up "mosctl build failed"
}

# Same arguments as `make moxy-82599-qemu`, but serial goes to $LOG
boot() {
	rm -f "$PIDFILE"
	taskset -c "$QEMU_CPUS" qemu-system-x86_64 \
		-enable-kvm -cpu host -m 2G -smp 2 \
		-display none -monitor none -serial "file:$LOG" \
		-no-reboot -no-shutdown \
		-name mos,debug-threads=on,process=mos \
		-pidfile "$PIDFILE" -daemonize \
		-kernel "$BUILD_DIR/mos-kernel_qemu-x86_64" \
		-append "mos.mctrl_dcore_ids=[ 1 ] --" \
		-netdev tap,id=n2,ifname=tap2ctrl,script=no,downscript=no,vhost=on \
		-device virtio-net-pci,netdev=n2,addr=0x3,mac=02:00:00:00:00:01 \
		-device vfio-pci,host=$X520_PCI,rombar=0 \
		-netdev tap,id=n3,ifname=tap0,script=no,downscript=no,vhost=on \
		-device virtio-net-pci,netdev=n3,addr=0x5 \
		-netdev tap,id=n4,ifname=tap1,script=no,downscript=no,vhost=on \
		-device virtio-net-pci,netdev=n4,addr=0x6 || give_up "qemu failed to start"

	"$ROOT/scripts/pin_dcore.sh" "$PIDFILE" "$DCORE_CPU" >/dev/null || give_up "couldn't pin the dcore"
}

# Retries for up to 2 minutes: mctrl only listens once the FIB is loaded
start_dcores() {
	for _ in $(seq 120); do
		"$ROOT/go/bin/mosctl" --addr "$MOS_ADDR" lc start >/dev/null 2>&1 && return
		sleep 1
	done
	tail -20 "$LOG" >&2
	give_up "lc start never succeeded"
}

send_traffic() {
	python3 "$ROOT/scripts/bench_trex.py" "$TREX_API" "$TREX_SERVER" "$PROFILE" "$MULT" \
		"$DURATION" 2>/dev/null || give_up "trex run failed"
	sleep 1 # let mOS print the last bench line
}

# Prints the tx=... value of every bench line after line $1, minus ramp-up and the last line
# (which only covers part of a second)
tx_values() {
	tail -n +"$1" "$LOG" | grep -ao 'tx=[0-9]* pps' | grep -o '[0-9]*' |
		tail -n +"$((SKIP + 1))" | head -n -1
}

trap stop_qemu EXIT

[[ $SKIP_BUILD == 1 ]] || build
boot
start_dcores

first_line=$(($(wc -l <"$LOG") + 1)) # bench lines before this are idle
send_traffic

read -r n mean min max < <(tx_values "$first_line" | awk '
	{ sum += $1; if (NR == 1 || $1 < lo) lo = $1; if ($1 > hi) hi = $1 }
	END { printf "%d %.3f %.3f %.3f\n", NR, sum / (NR ? NR : 1) / 1e6, lo / 1e6, hi / 1e6 }')

if ((n < 5)); then
	tail -20 "$LOG" >&2
	give_up "only $n bench lines while traffic ran"
fi

echo "$REV  mean=$mean  min=$min  max=$max  Mpps  (n=$n, $(basename "$PROFILE"), log $LOG)"

# For git bisect run: 0 good, 1 bad
if [[ -n $MIN_MPPS ]]; then
	awk -v mean="$mean" -v min="$MIN_MPPS" 'BEGIN { exit !(mean >= min) }'
fi
