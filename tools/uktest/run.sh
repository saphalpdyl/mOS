#!/bin/bash
# End-to-end test of the unikernel through virtio-net:
#   input pcap --> tap0 --> mOS --> tap1 --> captured (xfer.py), compared with the control pcap.
#
#   tools/uktest/run.sh <scenario>              one scenario from the table below
#   tools/uktest/run.sh all                     every scenario in the table
#   tools/uktest/run.sh <scenario> <in> <ctl>   any scenario name with your own pcaps (paths under tests/data)
#
# The unikernel gets the scenario name as argv[1] (QEMU -append) and must print a line
# "READY" once its worker is initialized, then forward forever.
# Needs sudo (taps, raw sockets). Logs and captures: /tmp/mos-uktest/
set -euo pipefail
cd "$(dirname "$0")/../.."

IMAGE=unikraft/.unikraft/build/mos-kernel_qemu-x86_64
DATA=tests/data
OUT=/tmp/mos-uktest
TOOLS=tools/uktest

# scenario: input pcap : expected output on tap1 (same captures as tests/net/test_srv6_*.c)
declare -A SCENARIOS=(
  [end]="srv6_end.pcap:control/srv6_end.pcap"
  [endx]="srv6_endx.pcap:control/srv6_endx.pcap"
  [dt6]="srv6_dt6.pcap:control/srv6_dt6.pcap"
  [encap]="srv6_encap.pcap:control/srv6_encap_h.pcap"
  [encap_red]="srv6_encap.pcap:control/srv6_encap_red.pcap"
)

CAPTURE_SECONDS=2

QEMU_PID=""
stop_qemu() {
  if [[ -n $QEMU_PID ]]; then
    kill "$QEMU_PID" 2>/dev/null || true
    wait "$QEMU_PID" 2>/dev/null || true
    QEMU_PID=""
  fi
}
trap stop_qemu EXIT

setup_taps() {
  for t in tap0 tap1; do
    if ! ip link show dev "$t" &>/dev/null; then
      sudo ip tuntap add "$t" mode tap user "$USER"
    fi
    sudo ip link set "$t" up
    # Keep the host's own IPv6 chatter (RS, MLD, DAD) off the wire
    sudo sysctl -qw "net.ipv6.conf.$t.disable_ipv6=1"
  done
}

run_one() {
  local name=$1 in=$2 ctl=$3
  local log=$OUT/$name.log cap=$OUT/$name.pcap
  rm -f "$log" "$cap"

  echo "[$name] booting"
  qemu-system-x86_64 -enable-kvm -cpu host -m 512M -display none -monitor none \
    -serial "file:$log" -kernel "$IMAGE" -append "$name" \
    -netdev tap,id=n0,ifname=tap0,script=no,downscript=no,vhost=on \
    -device virtio-net-pci,netdev=n0,mac=02:00:00:00:00:02 \
    -netdev tap,id=n1,ifname=tap1,script=no,downscript=no,vhost=on \
    -device virtio-net-pci,netdev=n1,mac=02:00:00:00:00:03 </dev/null &
  QEMU_PID=$!

  for _ in $(seq 100); do
    grep -q '^READY' "$log" 2>/dev/null && break
    if ! kill -0 "$QEMU_PID" 2>/dev/null; then
      echo "[$name] QEMU exited before READY:"; tail -20 "$log"; return 1
    fi
    sleep 0.1
  done
  if ! grep -q '^READY' "$log"; then
    echo "[$name] no READY within 10 s:"; tail -20 "$log"; stop_qemu; return 1
  fi

  # -Q in: only frames the guest sent (host receives them on tap1)
  echo "[$name] READY, sending $in into tap0, capturing tap1 for ${CAPTURE_SECONDS}s"
  sudo python3 "$TOOLS/xfer.py" tap0 "$DATA/$in" tap1 "$cap" "$CAPTURE_SECONDS"
  stop_qemu

  echo "[$name] $in -> tap1, expected $ctl"
  if python3 "$TOOLS/compare.py" "$DATA/$ctl" "$cap"; then
    echo "[$name] PASS"
  else
    echo "[$name] FAIL (guest log: $log, capture: $cap)"
    return 1
  fi
}

[[ $# -ge 1 ]] || { echo "usage: $0 <scenario>|all [input control]"; exit 2; }
[[ -f $IMAGE ]] || { echo "no image at $IMAGE; run make -C unikraft build"; exit 2; }

mkdir -p "$OUT"
sudo -v
setup_taps

failed=0
if [[ $1 == all ]]; then
  for name in "${!SCENARIOS[@]}"; do
    IFS=: read -r in ctl <<<"${SCENARIOS[$name]}"
    run_one "$name" "$in" "$ctl" || failed=$((failed + 1))
  done
elif [[ $# -eq 3 ]]; then
  run_one "$1" "$2" "$3" || failed=1
else
  [[ -n ${SCENARIOS[$1]:-} ]] || { echo "unknown scenario '$1': ${!SCENARIOS[*]}"; exit 2; }
  IFS=: read -r in ctl <<<"${SCENARIOS[$1]}"
  run_one "$1" "$in" "$ctl" || failed=1
fi

echo
[[ $failed -eq 0 ]] && echo "all passed" || echo "$failed scenario(s) failed"
exit "$failed"
