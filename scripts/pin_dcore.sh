#!/bin/sh
# Pins a dcore vCPU thread (CPU <vcpu>/KVM) of the mOS QEMU to one host CPU.
# Usage: pin_dcore.sh <qemu pidfile> <host cpu> [vcpu, default 1]
pidfile=$1
cpu=$2
vcpu=${3:-1}

# Wait up to 10 s for QEMU to write its pidfile and create the vCPU thread
for _ in $(seq 100); do
	if [ -f "$pidfile" ]; then
		tid=$(ps -T -p "$(cat "$pidfile")" -o spid=,comm= |
			awk -v v="$vcpu/KVM" '$2 == "CPU" && $3 == v {print $1}')
		if [ -n "$tid" ]; then
			taskset -p -c "$cpu" "$tid" >/dev/null
			echo "pin_dcore: CPU $vcpu/KVM (tid $tid) -> host cpu $cpu"
			exit 0
		fi
	fi
	sleep 0.1
done

echo "pin_dcore: CPU $vcpu/KVM not found" >&2
exit 1
