.PHONY: clab kernel-build-and-run build-kernel mos-image-build stop-example run-example

run-example: stop-example
	sudo clab deploy -t example.clab.yml --reconfigure

stop-example:
	sudo clab destroy -t example.clab.yml

mos-image-build:
	sudo docker build -t mos-qemu .
	sudo docker build -t mos-host ./hosts

build-kernel:
	sudo $(MAKE) -C ../ kernel-clab

kernel-build-and-run: build-kernel run-example