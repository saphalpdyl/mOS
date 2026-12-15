FROM debian:bookworm-slim

ARG KERNEL=build/
ARG MOSCTL=build/

RUN apt update && apt -y --no-install-recommends install iproute2 iptables qemu-system-x86 procps htop && rm -rf /var/lib/apt/lists/*

RUN mkdir -p /opt/mos

COPY $KERNEL/mos-kernel_qemu-x86_64 /mos/kernel
COPY $MOSCTL/mosctl /usr/local/bin/mosctl
COPY launch.sh mosconf/launch.sh

ENTRYPOINT ["mosconf/launch.sh"]