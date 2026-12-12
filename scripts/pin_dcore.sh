#!/bin/sh
# Pins the dcore vCPU thread (CPU 1/KVM) of the mOS QEMU to one host CPU.
# Usage: pin_dcore.sh <qemu pidfile> <host cpu>
pidfile=$1
cpu=$2

# Wait up to 10 s for QEMU to write its pidfile and create the vCPU thread
for _ in $(seq 100); do
	if [ -f "$pidfile" ]; then
		tid=$(ps -T -p "$(cat "$pidfile")" -o spid=,comm= |
			awk '$2 == "CPU" && $3 == "1/KVM" {print $1}')
		if [ -n "$tid" ]; then
			taskset -p -c "$cpu" "$tid" >/dev/null
			echo "pin_dcore: CPU 1/KVM (tid $tid) -> host cpu $cpu"
			exit 0
		fi
	fi
	sleep 0.1
done

echo "pin_dcore: CPU 1/KVM not found" >&2
exit 1
