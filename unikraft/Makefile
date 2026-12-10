.PHONY: clean

# Unikraft's own make, skipping kraft's ~5 s of overhead. Needs a prior `make configure`.
build:
	$(MAKE) -s -C .unikraft/unikraft A=$(CURDIR)  \
		L=$(CURDIR)/.unikraft/libs/musl:$(CURDIR)/.unikraft/libs/lwip \
		O=$(CURDIR)/.unikraft/build C=$(CURDIR)/.config.mos-kernel_qemu-x86_64 -j$(shell nproc)
	python3 compdb.py .unikraft/build/compile_commands.json compile_commands.json

# Through kraft: fetches, regenerates .config from the Kraftfile. Run after Kraftfile changes.
configure:
	kraft build --plat qemu --arch x86_64 --log-type=basic
	python3 compdb.py .unikraft/build/compile_commands.json compile_commands.json

qemu:
	sudo qemu-system-x86_64 \
	  -enable-kvm -cpu host -m 512M -nographic \
	  -kernel .unikraft/build/mos-kernel_qemu-x86_64 \
	  -netdev tap,id=n0,ifname=tap0,script=no,downscript=no,vhost=on \
	  -device virtio-net-pci,netdev=n0,mac=02:00:00:00:00:02 \
	  -netdev tap,id=n1,ifname=tap1,script=no,downscript=no,vhost=on \
	  -device virtio-net-pci,netdev=n1,mac=02:00:00:00:00:03 \
	  -netdev tap,id=n2,ifname=tap2ctrl,script=no,downscript=no,vhost=on \
	  -device virtio-net-pci,netdev=n2,mac=03:00:00:00:00:01 \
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
