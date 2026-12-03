.PHONY: clean

build:
	rm -rf .unikraft/build/appmos .unikraft/build/appmos.*
	kraft build --plat qemu --arch x86_64 --log-type=basic --no-configure

run:
	kraft run --rm -M 512M