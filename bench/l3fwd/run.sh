#!/usr/bin/env bash
# DPDK l3fwd baseline for the mOS hardware benchmark: 01:00.1 only, rx queue 0 on core 10,
# 281K routes out port 0 (hairpin to TRex), rings matched to moxy (rx 1024, tx 4096).
#
#   python3 bench/l3fwd/gen_rules.py
#   sudo bench/l3fwd/run.sh lpm      # or: fib
set -euo pipefail

MODE=${1:-lpm}
DPDK=/home/saphal/tools/dpdk/src/dpdk-25.11
FIB=$(cd "$(dirname "$0")/../.." && pwd)/tests/data/bench/fib
LOG=/tmp/l3fwd-$MODE.log

echo "l3fwd ($MODE) loading routes, log: $LOG"
exec "$DPDK/build/examples/dpdk-l3fwd" \
	-l 9,10 --main-lcore 9 -a 0000:01:00.1 --file-prefix l3fwd -- \
	-p 0x1 -P --config="(0,0,10)" --lookup="$MODE" \
	--rule_ipv4="$DPDK/examples/l3fwd/lpm_default_v4.cfg" \
	--rule_ipv6="$FIB/l3fwd_v6.cfg" \
	--eth-dest=0,90:e2:ba:eb:01:88 \
	--rx-queue-size 1024 --tx-queue-size 4096 >"$LOG" 2>&1
