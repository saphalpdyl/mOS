#!/usr/bin/env python3
"""
Sends a pcap out of one interface and captures what arrives on another (raw sockets; root).
Usage: xfer.py <tx_iface> <in.pcap> <rx_iface> <out.pcap> <seconds>
Only frames received by the host on rx_iface are kept (sent by the guest), not outgoing ones.
"""

import socket
import struct
import sys
import time

from pcapio import read_frames

ETH_P_ALL = 0x0003
PACKET_OUTGOING = 4

tx_iface, in_path, rx_iface, out_path, seconds = sys.argv[1:6]
frames = read_frames(in_path)

rx = socket.socket(socket.AF_PACKET, socket.SOCK_RAW, socket.htons(ETH_P_ALL))
rx.bind((rx_iface, 0))
rx.settimeout(0.1)

with socket.socket(socket.AF_PACKET, socket.SOCK_RAW) as tx:
    tx.bind((tx_iface, 0))
    for fr in frames:
        tx.send(fr)
        time.sleep(0.001)

got = []
deadline = time.monotonic() + float(seconds)
while time.monotonic() < deadline:
    try:
        data, addr = rx.recvfrom(65535)
    except socket.timeout:
        continue
    if addr[2] != PACKET_OUTGOING:
        got.append(data)
rx.close()

with open(out_path, "wb") as f:
    f.write(struct.pack("<IHHiIII", 0xA1B2C3D4, 2, 4, 0, 0, 65535, 1))
    for fr in got:
        f.write(struct.pack("<IIII", 0, 0, len(fr), len(fr)))
        f.write(fr)

print(f"sent {len(frames)} on {tx_iface}, captured {len(got)} on {rx_iface}")
