from pathlib import Path
from scapy.layers.inet import IP, UDP
from scapy.layers.inet6 import IPv6
from scapy.layers.l2 import Ether, ARP
from scapy.packet import Raw
from scapy.utils import wrpcap

DATA_DIR = Path(__file__).resolve().parents[2] / "tests" / "data"

SRC_MAC = "02:00:00:00:00:01"
DST_MAC = "02:00:00:00:00:02"
DST_MAC_2 = "02:ff:ff:ff:ff:ff"
ALL_NODES_MAC = "33:33:00:00:00:01"
SOLICITED_NODE_MAC = "33:33:ff:00:00:02"
BROADCAST_MAC = "ff:ff:ff:ff:ff:ff"
SRC_IP = "2001:db8::1"
DST_IP = "2001:db8::2"
SRC_IP4 = "10.0.0.3"
DST_IP4 = "10.1.0.3"
FIXED_TIME = 1700000000

# Forwarded frames: mOS (if0 = DST_MAC) sends back to the neighbor (SRC_MAC) via
# the static adj in tests/test_pcap_common.h; ip6-rewrite decrements the hop limit.
HOP_LIMIT_DECREMENT = 1


def ipv6_udp(payload):
    pkt = Ether(src=SRC_MAC, dst=DST_MAC) / IPv6(src=SRC_IP, dst=DST_IP) / UDP(sport=1234, dport=5678) / Raw(payload)
    pkt.time = FIXED_TIME
    return pkt


def ipv6_udp_with_dst_mac(payload, DST_MAC):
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


def rewritten(pkt):
    """Expected frame after ip6-lookup -> ip6-rewrite."""
    out = pkt.copy()
    out[Ether].dst = SRC_MAC
    out[Ether].src = DST_MAC
    out[IPv6].hlim -= HOP_LIMIT_DECREMENT
    out.time = FIXED_TIME
    return out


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
    for i in range(4):
        packets.append(arp())
    for i in range(4):
        packets.append(ipv6_udp("\xdd" * 16))
    write("ip4_ip6_mix.pcap", packets)


def control_gen_ip4_ip6_mix():
    packets = []
    for i in range(4):
        packets.append(rewritten(ipv6_udp("\xdd" * 16)))
    write("control/ip4_ip6_mix.pcap", packets)


def gen_ip4_mac_mix():
    packets = []
    for i in range(4):
        packets.append(ipv6_udp_with_dst_mac("\xdd" * 20, DST_MAC_2))
    for i in range(4):
        packets.append(ipv6_udp_with_dst_mac("\xaa" * 20, DST_MAC))

    write("ip6_with_diff_da_mac.pcap", packets)
    write("control/ip6_with_diff_da_mac.pcap", [rewritten(p) for p in packets[4:]])
    return packets


def gen_ip6_l2_cast_mix():
    dsts = [DST_MAC, ALL_NODES_MAC, BROADCAST_MAC, DST_MAC_2, SOLICITED_NODE_MAC, DST_MAC_2]
    packets = []
    for i in range(12):
        packets.append(ipv6_udp_with_dst_mac(bytes([i]) * 20, dsts[i % len(dsts)]))

    write("ip6_l2_cast_mix.pcap", packets)
    write("control/ip6_l2_cast_mix.pcap", [rewritten(p) for p in packets if p.dst != DST_MAC_2])


def gen_ipv6_hlim_mix():
    packets = []
    for hlim in (0, 1, 2, 64):
        pkt = ipv6_udp(bytes([hlim]) * 16)
        pkt[IPv6].hlim = hlim
        packets.append(pkt)
    write("ipv6_hlim_mix.pcap", packets)


# Second test port (pcap1); frames must be addressed to its MAC or ethernet-input drops them
PORT1_MAC = "02:00:00:00:00:03"


def gen_ipv6_port1():
    packets = [ipv6_udp_with_dst_mac(bytes([0x10 + i]) * 16, PORT1_MAC) for i in range(8)]
    write("ipv6_port1.pcap", packets)


# Ethernet + IPv6 + UDP headers, no FCS
IPV6_UDP_HDRS = 14 + 40 + 8
BENCH_FRAME_SIZES = (64, 1200, 1500)


def gen_bench():
    """Fixed-size frames for bench_fwd; size is the frame without FCS."""
    (DATA_DIR / "bench").mkdir(exist_ok=True)
    for size in BENCH_FRAME_SIZES:
        packets = [ipv6_udp(bytes([i]) * (size - IPV6_UDP_HDRS)) for i in range(4)]
        assert all(len(pkt) == size for pkt in packets)
        write(f"bench/ipv6_{size}.pcap", packets)


def main():
    DATA_DIR.mkdir(parents=True, exist_ok=True)
    gen_empty()
    gen_ipv6_basic()
    gen_ipv6_300()
    gen_oversize()
    gen_ip4_ip6_mix()
    control_gen_ip4_ip6_mix()
    gen_ip4_mac_mix()
    gen_ip6_l2_cast_mix()
    gen_ipv6_hlim_mix()
    gen_ipv6_port1()
    gen_bench()


if __name__ == "__main__":
    main()
