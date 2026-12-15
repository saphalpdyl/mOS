.PHONY: clab

run-example: stop-example
	sudo clab deploy -t example.clab.yml --reconfigure

stop-example:
	sudo clab destroy -t example.clab.yml

mos-image-build:
	sudo docker build -t mos-qemu .