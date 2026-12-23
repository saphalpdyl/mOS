#!/bin/bash
# mOS containerlab node: wires clab's links to QEMU, then boots mOS.
#
#   eth0 (clab mgmt) -> tap0 -> virtio slot 0x3   -> netdev 0 -> mctrl 10.0.0.2:7600
#   ethN (clab link) -> tapN -> virtio slot 0x3+N -> netdev N -> Ethernet/N
#
# Overrides (env):
#   MOS_KERNEL  kernel image             (default /mos/kernel)
#   MOS_CONFIG  .moscfg loaded at boot   (default /config/startup.moscfg)
#   MOS_SMP     vCPUs                    (default 2: boot core + dcore 1)
#   MOS_MEM     guest memory             (default 512M)
#   MOS_GDB     1: gdb server on :1234; wait: same, paused until gdb continues (default off)

set -eu

KERNEL=${MOS_KERNEL:-/mos/kernel}
CONFIG=${MOS_CONFIG:-/config/startup.moscfg}
SMP=${MOS_SMP:-2}
MEM=${MOS_MEM:-512M}
GDB=${MOS_GDB:-}
N=${CLAB_INTFS:-0}

# clab attaches links after the container starts
for i in $(seq 300); do
	[ "$(ls /sys/class/net | grep -c '^eth[1-9]' || true)" -ge "$N" ] && break
	sleep 0.1
done

# Control: tap0 is mOS's gateway, eth0:7600 forwards to mctrl
ip tuntap add tap0 mode tap
ip addr add 10.99.0.8/24 dev tap0
ip link set tap0 up
sysctl -qw net.ipv4.ip_forward=1
iptables -t nat -A PREROUTING -i eth0 -p tcp --dport 7600 -j DNAT --to-destination 10.99.0.2:7600

NICS="-netdev tap,id=n0,ifname=tap0,script=no,downscript=no"
NICS="$NICS -device virtio-net-pci,netdev=n0,addr=0x3,mac=02:00:00:00:00:01"

# Data: ethN <-> tapN both ways; the guest NIC takes ethN's MAC
# https://netdevops.me/2021/transparently-redirecting-packetsframes-between-interfaces/
# https://gist.github.com/mcastelino/7d85f4164ffdaf48242f9281bb1d0f9b
for n in $(seq 1 "$N"); do
	ip tuntap add "tap$n" mode tap
	ip link set "tap$n" mtu "$(cat /sys/class/net/eth$n/mtu)"
	sysctl net.ipv6.conf.eth$n.disable_ipv6=1
	sysctl net.ipv6.conf.tap$n.disable_ipv6=1
	ip link set "eth$n" up
	ip link set "tap$n" up

	tc qdisc add dev "eth$n" ingress
	tc filter add dev "eth$n" parent ffff: matchall action mirred egress redirect dev "tap$n"
	tc qdisc add dev "tap$n" ingress
	tc filter add dev "tap$n" parent ffff: matchall action mirred egress redirect dev "eth$n"

	mac=$(cat "/sys/class/net/eth$n/address")
	slot=$(printf '0x%x' $((3 + n)))
	NICS="$NICS -netdev tap,id=n$n,ifname=tap$n,script=no,downscript=no"
	NICS="$NICS -device virtio-net-pci,netdev=n$n,addr=$slot,mac=$mac"
done

# gdb server on all addresses, so the host can reach it through the published port
DEBUG=""
case "$GDB" in
1) DEBUG="-gdb tcp:0.0.0.0:1234" ;;
wait) DEBUG="-gdb tcp:0.0.0.0:1234 -S" ;;
esac

# Load the startup config once mctrl answers
if [ -f "$CONFIG" ]; then
	(
		for i in $(seq 120); do
			if mosctl iface list >/dev/null 2>&1; then
				mosctl load-config "$CONFIG"
				exit
			fi
			sleep 0.5
		done
		echo "launch: mctrl never answered, $CONFIG not loaded" >&2
	) &
fi

# $NICS and $DEBUG unquoted on purpose: split back into separate arguments
# TODO: make mos.mctrl_dcore_ids overrideable
exec qemu-system-x86_64 \
	-enable-kvm -cpu host -smp "$SMP" -m "$MEM" \
	-display none -serial stdio -monitor none -no-reboot \
	-kernel "$KERNEL" \
	-append "mos.mctrl_dcore_ids=[ 1 ] --" \
	$NICS $DEBUG
