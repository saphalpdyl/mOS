.PHONY: clean

-include ../local.env

# Unikraft's own make, skipping kraft's ~5 s of overhead. Needs a prior `make configure`.
BUILD_DIR ?= $(CURDIR)/.unikraft/build
build:
	-stty sane
	$(MAKE) -s -C .unikraft/unikraft  \
		A=$(CURDIR)  \
		L=$(CURDIR)/.unikraft/libs/musl:$(CURDIR)/.unikraft/libs/lwip \
		O=$(BUILD_DIR) \
		C=$(CURDIR)/.config.mos-kernel_qemu-x86_64 \
		-j$(shell nproc)
	python3 compdb.py $(BUILD_DIR)/compile_commands.json compile_commands.json

CLAB_OPT ?= -Og
clab-build: export EXTRA_CFLAGS=-DMOS_LOW_RES_IRQ_MODE $(CLAB_OPT)
clab-build: BUILD_DIR=$(CURDIR)/.unikraft/clab-build
clab-build: build

moxy-build: export EXTRA_CFLAGS=-DMOXY_DRIVER
moxy-build: BUILD_DIR=$(CURDIR)/.unikraft/moxy-build
moxy-build: build

# Through kraft: fetches, regenerates .config from the Kraftfile. Run after Kraftfile changes.
configure:
	-stty sane
	kraft build --plat qemu --arch x86_64 --log-type=basic
	python3 compdb.py .unikraft/build/compile_commands.json compile_commands.json

KERNEL_FILE ?= $(CURDIR)/.unikraft/build/mos-kernel_qemu-x86_64
# Host CPUs for QEMU and the dcore vCPU, and the X520 port. Defaults: main PC.
QEMU_CPUS ?= 9,25
DCORE_CPU ?= 10
DCORE2_CPU ?= 11
X520_PCI  ?= 0000:01:00.1
qemu:
	-stty sane
	sudo -v
	sudo rm -f /tmp/mos-qemu.pid
	sudo ../scripts/pin_dcore.sh /tmp/mos-qemu.pid $(DCORE_CPU) & \
	sudo ../scripts/pin_dcore.sh /tmp/mos-qemu.pid $(DCORE2_CPU) 2 & \
	sudo taskset -c $(QEMU_CPUS) qemu-system-x86_64 \
	  -enable-kvm -cpu host -m 2G -nographic\
	  -smp 3 -echr 0x02\
	  -no-reboot -no-shutdown\
	  -name mos,debug-threads=on,process=mos \
	  -pidfile /tmp/mos-qemu.pid \
	  -kernel $(KERNEL_FILE) \
	  -append "mos.mctrl_dcore_ids=[ 1 2 ] --" \
	  -netdev tap,id=n2,ifname=tap2ctrl,script=no,downscript=no,vhost=on \
	  -device virtio-net-pci,netdev=n2,addr=0x3,mac=02:00:00:00:00:01 \
	  -device vfio-pci,host=$(X520_PCI),rombar=0 \
	  -device vfio-pci,host=0000:01:00.0,rombar=0,addr=0x7 \
	  -netdev tap,id=n3,ifname=tap0,script=no,downscript=no,vhost=on \
	  -device virtio-net-pci,netdev=n3,addr=0x5 \
	  -netdev tap,id=n4,ifname=tap1,script=no,downscript=no,vhost=on \
	  -device virtio-net-pci,netdev=n4,addr=0x6

clab-qemu: export KERNEL_FILE=$(CURDIR)/../clab/build/mos-kernel_qemu-x86_64
clab-qemu: qemu

moxy-qemu: export KERNEL_FILE=$(CURDIR)/.unikraft/moxy-build/mos-kernel_qemu-x86_64
moxy-qemu: qemu

ap: moxy-build moxy-qemu

enable-tap:
	sudo ip tuntap add tap0 mode tap user $$USER && sudo ip link set tap0 up
	sudo ip tuntap add tap1 mode tap user $$USER && sudo ip link set tap1 up
	sudo ip tuntap add tap2ctrl mode tap user $$USER && \
	sudo ip addr add 10.99.0.8/24 dev tap2ctrl && \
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
