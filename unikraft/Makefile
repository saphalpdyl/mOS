.PHONY: clean

# Unikraft's own make, skipping kraft's ~5 s of overhead. Needs a prior `make configure`.
build:
	-stty sane
	$(MAKE) -s -C .unikraft/unikraft A=$(CURDIR)  \
		L=$(CURDIR)/.unikraft/libs/musl:$(CURDIR)/.unikraft/libs/lwip \
		O=$(CURDIR)/.unikraft/build C=$(CURDIR)/.config.mos-kernel_qemu-x86_64 -j$(shell nproc)
	python3 compdb.py .unikraft/build/compile_commands.json compile_commands.json

# Through kraft: fetches, regenerates .config from the Kraftfile. Run after Kraftfile changes.
configure:
	-stty sane
	kraft build --plat qemu --arch x86_64 --log-type=basic
	python3 compdb.py .unikraft/build/compile_commands.json compile_commands.json

qemu:
	-stty sane
	sudo -v
	sudo rm -f /tmp/mos-qemu.pid
	sudo ../scripts/pin_dcore.sh /tmp/mos-qemu.pid 10 & \
	sudo taskset -c 9,25 qemu-system-x86_64 \
	  -enable-kvm -cpu host -m 2G -nographic\
	  -smp 2 -echr 0x02\
	  -no-reboot -no-shutdown\
	  -name mos,debug-threads=on,process=mos \
	  -pidfile /tmp/mos-qemu.pid \
	  -kernel .unikraft/build/mos-kernel_qemu-x86_64 \
	  -append "mos.mctrl_dcore_ids=[ 1 ] --" \
	  -netdev tap,id=n2,ifname=tap2ctrl,script=no,downscript=no,vhost=on \
	  -device virtio-net-pci,netdev=n2,mac=02:00:00:00:00:01 \
	  -device vfio-pci,host=0000:01:00.1,rombar=0

ap: build qemu

enable-tap:
	sudo ip tuntap add tap0 mode tap user $$USER && sudo ip link set tap0 up
	sudo ip tuntap add tap1 mode tap user $$USER && sudo ip link set tap1 up
	sudo ip tuntap add tap2ctrl mode tap user $$USER && \
	sudo ip addr add 10.0.0.8/24 dev tap2ctrl && \
	sudo ip link set tap2ctrl up

clean:
	-sudo ip link set tap0 down
	-sudo ip link set tap1 down
	-sudo ip link set tap2ctrl down
	sudo ip link delete tap0
	sudo ip link delete tap1
	sudo ip link delete tap2ctrl

kill-qemu:
	sudo pkill -f qemu-system-x86_64

# End-to-end virtio tests (tools/uktest): make test, or make test S=end
test:
	../tools/uktest/run.sh $(or $(S),all)

stress:
	../tools/uktest/stress.sh
