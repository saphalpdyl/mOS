#!/bin/bash
# Stress test through virtio: the "fib" scenario (tools/fibgen routes.txt, embedded at build time)
# fed with a fibgen pcap at full speed. tap0 -> mOS -> tap1, counted with the host's tap counters.
#
#   tools/uktest/stress.sh                   ipv6_64 and mixed_64, 10 s each
#   tools/uktest/stress.sh mixed_64.pcap 30  one pcap, 30 s
#   QEMU_CPUS=2-3 BLAST_CPU=8 ...            pinning (defaults shown)
#
# Data comes from tools/fibgen (e.g. GEN_ARGS="--routes 260000 --sids 21000 --pkts 1000000").
# Numbers include the host tap/vhost path, not only mOS.
set -euo pipefail
cd "$(dirname "$0")/../.."

IMAGE=unikraft/.unikraft/build/mos-kernel_qemu-x86_64
DATA=tests/data/bench/fib
OUT=/tmp/mos-uktest
PCAPS=${1:-ipv6_64.pcap mixed_64.pcap}
SECONDS_PER_RUN=${2:-10}
QEMU_CPUS=${QEMU_CPUS:-2-3}
BLAST_CPU=${BLAST_CPU:-8}

[[ -f $DATA/routes.txt ]] || { echo "no $DATA/routes.txt; run tools/fibgen first"; exit 2; }
mkdir -p "$OUT"

# .incbin'd routes aren't tracked by make: force the embed to rebuild
touch tests/uktest/fib_embed.S
make -C unikraft build >/dev/null
gcc -O2 -o "$OUT/blast" tools/uktest/blast.c

QEMU_PID=""
stop_qemu() {
  if [[ -n $QEMU_PID ]]; then
    kill "$QEMU_PID" 2>/dev/null || true
    wait "$QEMU_PID" 2>/dev/null || true
    QEMU_PID=""
  fi
}
trap stop_qemu EXIT

sudo -v
for t in tap0 tap1; do
  ip link show dev "$t" &>/dev/null || sudo ip tuntap add "$t" mode tap user "$USER"
  sudo ip link set "$t" up
  sudo sysctl -qw "net.ipv6.conf.$t.disable_ipv6=1"
done

counter() { cat "/sys/class/net/$1/statistics/$2"; }

rows=()
for pcap in $PCAPS; do
  [[ -f $DATA/$pcap ]] || { echo "no $DATA/$pcap"; exit 2; }
  log=$OUT/stress_${pcap%.pcap}.log
  rm -f "$log"

  echo "[$pcap] booting"
  taskset -c "$QEMU_CPUS" qemu-system-x86_64 -enable-kvm -cpu host -m 2G -display none \
    -monitor none -serial "file:$log" -kernel "$IMAGE" -append fib \
    -netdev tap,id=n0,ifname=tap0,script=no,downscript=no,vhost=on \
    -device virtio-net-pci,netdev=n0,mac=02:00:00:00:00:02 \
    -netdev tap,id=n1,ifname=tap1,script=no,downscript=no,vhost=on \
    -device virtio-net-pci,netdev=n1,mac=02:00:00:00:00:03 </dev/null &
  QEMU_PID=$!

  for _ in $(seq 600); do
    grep -q '^READY' "$log" 2>/dev/null && break
    kill -0 "$QEMU_PID" 2>/dev/null || break
    sleep 0.1
  done
  if ! grep -q '^READY' "$log" 2>/dev/null; then
    echo "[$pcap] no READY:"; tail -20 "$log"; stop_qemu; exit 1
  fi
  grep '^fib:' "$log" || true
  sleep 1

  tx0=$(counter tap0 tx_packets) drop0=$(counter tap0 tx_dropped) rx0=$(counter tap1 rx_packets)
  echo "[$pcap] blasting tap0 for ${SECONDS_PER_RUN}s"
  read -r _ sent dt < <(sudo taskset -c "$BLAST_CPU" "$OUT/blast" tap0 "$DATA/$pcap" \
    "$SECONDS_PER_RUN" | grep '^SENT')
  sleep 0.5
  tx1=$(counter tap0 tx_packets) drop1=$(counter tap0 tx_dropped) rx1=$(counter tap1 rx_packets)
  stop_qemu

  rows+=("$(awk -v p="$pcap" -v s="$sent" -v dt="$dt" -v tx=$((tx1 - tx0)) \
    -v dr=$((drop1 - drop0)) -v fw=$((rx1 - rx0)) 'BEGIN {
      off = tx + dr
      printf "| %s | %.2f | %.2f | %.2f | %d | %.2f%% |", p, off / dt / 1e6, tx / dt / 1e6,
        fw / dt / 1e6, dr, off ? 100 * (off - fw) / off : 0 }')")
done

echo
echo "**$(grep -m1 'model name' /proc/cpuinfo | cut -d: -f2 | sed 's/^ *//')**, QEMU on CPUs $QEMU_CPUS, blaster on $BLAST_CPU, ${SECONDS_PER_RUN} s per run, $(grep -c '^r ' "$DATA/routes.txt") routes, commit \`$(git rev-parse --short HEAD)\`"
echo
echo "| Traffic | Offered (Mpps) | Into guest (Mpps) | Forwarded (Mpps) | Dropped at tap0 | Loss |"
echo "|---|---:|---:|---:|---:|---:|"
printf '%s\n' "${rows[@]}"
echo
echo "Offered: tap0 tx + tap0 dropped. Into guest: tap0 tx. Dropped at tap0: tap queue full (guest/vhost not keeping up). Forwarded: tap1 rx, i.e. frames mOS sent."
