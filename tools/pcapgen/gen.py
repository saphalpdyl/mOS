from pathlib import Path

from scapy.layers.l2 import Ether, ARP
from scapy.layers.inet import IP, UDP
from scapy.layers.inet6 import IPv6
from scapy.packet import Raw
from scapy.utils import wrpcap

DATA_DIR = Path(__file__).resolve().parents[2] / "tests" / "data"

SRC_MAC = "02:00:00:00:00:01"
DST_MAC = "02:00:00:00:00:02"
SRC_IP = "2001:db8::1"
DST_IP = "2001:db8::2"
SRC_IP4 = "10.0.0.3"
DST_IP4 = "10.1.0.3"
FIXED_TIME = 1700000000


def ipv6_udp(payload):
    pkt = Ether(src=SRC_MAC, dst=DST_MAC) / IPv6(src=SRC_IP, dst=DST_IP) / UDP(sport=1234, dport=5678) / Raw(payload)
    pkt.time = FIXED_TIME
    return pkt

def ipv4_udp(payload):
    pkt = Ether(src=SRC_MAC, dst=DST_MAC) / IP(src=SRC_IP4, dst=DST_IP4) / UDP(sport=1234, dport=5678) / Raw(payload)
    pkt.time = FIXED_TIME
    return pkt

def arp():
    pkt = Ether(src=SRC_MAC, dst=DST_MAC) / ARP(op=1, hwsrc=SRC_MAC, hwdst=DST_MAC, psrc=SRC_IP4, pdst=DST_IP4)
    pkt.time = FIXED_TIME
    return pkt

def write(name, packets):
    path = DATA_DIR / name
    wrpcap(str(path), packets, linktype=1)
    print(f"{path.relative_to(DATA_DIR.parents[1])}: {len(packets)} packets")


def gen_empty():
    write("empty.pcap", [])


def gen_ipv6_basic():
    packets = []
    for i in range(4):
        packets.append(ipv6_udp(bytes([i]) * 16))
    write("ipv6_basic.pcap", packets)


def gen_ipv6_300():
    packets = []
    for i in range(300):
        packets.append(ipv6_udp(i.to_bytes(2, "big") * 8))
    write("ipv6_300.pcap", packets)


def gen_oversize():
    packets = []
    packets.append(ipv6_udp(b"\xaa" * 16))
    packets.append(ipv6_udp(b"\xbb" * 3000))
    packets.append(ipv6_udp(b"\xcc" * 16))
    write("oversize.pcap", packets)


def gen_ip4_ip6_mix():
    packets = []
    for i in range(4):
        packets.append(ipv4_udp("\xcc" * 16))
    for i in range (4):
        packets.append(arp())
    for i in range(4):
        packets.append(ipv6_udp("\xdd" * 16))
    write("ip4_ip6_mix.pcap", packets)

def control_gen_ip4_ip6_mix():
    packets = []
    for i in range(4):
        packets.append(ipv6_udp("\xdd" * 16))
    write("control/ip4_ip6_mix.pcap", packets)

def main():
    DATA_DIR.mkdir(parents=True, exist_ok=True)
    gen_empty()
    gen_ipv6_basic()
    gen_ipv6_300()
    gen_oversize()
    gen_ip4_ip6_mix()
    control_gen_ip4_ip6_mix()


if __name__ == "__main__":
    main()
