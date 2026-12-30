from pathlib import Path
from scapy.layers.inet import IP, UDP
from scapy.layers.inet6 import ICMPv6DestUnreach, ICMPv6EchoRequest, IPv6, IPv6ExtHdrSegmentRouting
from scapy.layers.l2 import Ether, ARP
from scapy.packet import Raw
from scapy.utils import wrpcap
from cryptography.hazmat.primitives.ciphers.aead import AESGCM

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


# SRv6 End.X (RFC 8986 4.2). ENDX_SID is local on mOS and cross-connects to a neighbor on
# pcap1. The next segment has no route, so End.X must not look it up.
ENDX_SID = "fc00:1::1"
SRV6_NEXT = "fc00:2::1"
SRV6_ROUTED_NEXT = "2001:db8::9"
ENDX_NEIGH_MAC = "02:00:00:00:00:bb"


def srv6(dst, segments, segleft, hlim=64, **srh):
    """segments are in header order: segments[0] is the last segment."""
    pkt = (
        Ether(src=SRC_MAC, dst=DST_MAC)
        / IPv6(src=SRC_IP, dst=dst, hlim=hlim)
        / IPv6ExtHdrSegmentRouting(addresses=segments, segleft=segleft, **srh)
        / UDP(sport=1234, dport=5678)
        / Raw(b"\x5a" * 16)
    )
    pkt.time = FIXED_TIME
    return pkt


def endx_out(pkt):
    """Expected after End.X: SL-1, DA = Segment List[SL], hlim-1, out pcap1 to the neighbor."""
    out = Ether(bytes(pkt))  # parsed back, so lengths and checksums stay as sent
    srh = out[IPv6ExtHdrSegmentRouting]
    srh.segleft -= 1
    out[IPv6].dst = srh.addresses[srh.segleft]
    out[IPv6].hlim -= HOP_LIMIT_DECREMENT
    out[Ether].src = PORT1_MAC
    out[Ether].dst = ENDX_NEIGH_MAC
    out.time = FIXED_TIME
    return out


def transit_out(pkt):
    """Expected for SRv6 transit (DA not a local SID): plain IPv6 forwarding, SRH untouched."""
    out = Ether(bytes(pkt))
    out[Ether].src = DST_MAC
    out[Ether].dst = SRC_MAC
    out[IPv6].hlim -= HOP_LIMIT_DECREMENT
    out.time = FIXED_TIME
    return out


def gen_srv6_endx():
    seglist = [DST_IP, SRV6_NEXT, ENDX_SID]
    packets = [srv6(ENDX_SID, seglist, 2) for _ in range(4)]
    write("srv6_endx.pcap", packets)
    write("control/srv6_endx.pcap", [endx_out(p) for p in packets])

    routed = [srv6(ENDX_SID, [DST_IP, SRV6_ROUTED_NEXT, ENDX_SID], 2) for _ in range(4)]
    write("srv6_endx_routed_next.pcap", routed)
    write("control/srv6_endx_routed_next.pcap", [endx_out(p) for p in routed])

    # Each must be discarded
    write("srv6_endx_sl0.pcap", [srv6(ENDX_SID, [ENDX_SID, SRV6_NEXT], 0)])
    write("srv6_endx_bad_sl.pcap", [srv6(ENDX_SID, seglist, 4)])  # SL > Last Entry + 1
    write("srv6_endx_bad_le.pcap", [srv6(ENDX_SID, seglist, 2, lastentry=5)])  # LE > max_LE
    write("srv6_endx_hlim1.pcap", [srv6(ENDX_SID, seglist, 2, hlim=1)])
    no_srh = Ether(src=SRC_MAC, dst=DST_MAC) / IPv6(src=SRC_IP, dst=ENDX_SID) / UDP() / Raw(b"\x5a" * 16)
    no_srh.time = FIXED_TIME
    write("srv6_endx_no_srh.pcap", [no_srh])


# SRv6 End (RFC 8986 4.1): SL-1, DA = Segment List[SL], then a normal FIB lookup on the new DA.
# On mOS fc00:2::/32 is routed out pcap1 to ENDX_NEIGH_MAC; 2001:db8::/32 back out pcap0.
END_SID = "fc00:1::2"
SRV6_UNROUTED = "fc00:9::1"


def end_out(pkt, src_mac, dst_mac):
    """Expected after End: SL-1, DA = Segment List[SL], hlim-1, out wherever the new DA routes."""
    out = Ether(bytes(pkt))
    srh = out[IPv6ExtHdrSegmentRouting]
    srh.segleft -= 1
    out[IPv6].dst = srh.addresses[srh.segleft]
    out[IPv6].hlim -= HOP_LIMIT_DECREMENT
    out[Ether].src = src_mac
    out[Ether].dst = dst_mac
    out.time = FIXED_TIME
    return out


def gen_srv6_end():
    seglist = [DST_IP, SRV6_NEXT, END_SID]
    packets = [srv6(END_SID, seglist, 2) for _ in range(4)]
    write("srv6_end.pcap", packets)
    write("control/srv6_end.pcap", [end_out(p, PORT1_MAC, ENDX_NEIGH_MAC) for p in packets])

    # Next segment falls under the default route, back out pcap0
    routed = [srv6(END_SID, [DST_IP, SRV6_ROUTED_NEXT, END_SID], 2) for _ in range(4)]
    write("srv6_end_default_route.pcap", routed)
    write("control/srv6_end_default_route.pcap", [end_out(p, DST_MAC, SRC_MAC) for p in routed])

    # SL 1 -> 0: DA becomes the final segment
    last = [srv6(END_SID, [DST_IP, END_SID], 1) for _ in range(4)]
    write("srv6_end_last_segment.pcap", last)
    write("control/srv6_end_last_segment.pcap", [end_out(p, DST_MAC, SRC_MAC) for p in last])

    # Each must be discarded
    write("srv6_end_unrouted_next.pcap", [srv6(END_SID, [DST_IP, SRV6_UNROUTED, END_SID], 2)])
    write("srv6_end_sl0.pcap", [srv6(END_SID, [END_SID, SRV6_NEXT], 0)])
    write("srv6_end_bad_sl.pcap", [srv6(END_SID, seglist, 4)])
    write("srv6_end_bad_le.pcap", [srv6(END_SID, seglist, 2, lastentry=5)])
    write("srv6_end_hlim1.pcap", [srv6(END_SID, seglist, 2, hlim=1)])
    no_srh = Ether(src=SRC_MAC, dst=DST_MAC) / IPv6(src=SRC_IP, dst=END_SID) / UDP() / Raw(b"\x5a" * 16)
    no_srh.time = FIXED_TIME
    write("srv6_end_no_srh.pcap", [no_srh])


# SRv6 End.DT6 (RFC 8986 4.6): decapsulate, then look up the inner DA in the SID's table.
# On mOS table 1 routes 2001:db8:1::/48 out pcap1; 2001:db8::2 is only in table 0.
DT6_SID = "fc00:1::3"
DT6_INNER_DST = "2001:db8:1::2"


def dt6(inner_dst=DT6_INNER_DST, segments=(DT6_SID,), segleft=0, srh=True, inner_hlim=64):
    inner = IPv6(src=SRC_IP, dst=inner_dst, hlim=inner_hlim) / UDP(sport=1234, dport=5678) / Raw(b"\x5a" * 16)
    pkt = Ether(src=SRC_MAC, dst=DST_MAC) / IPv6(src=SRC_IP, dst=DT6_SID)
    if srh:
        pkt /= IPv6ExtHdrSegmentRouting(addresses=list(segments), segleft=segleft)
    pkt /= inner
    pkt.time = FIXED_TIME
    return pkt


def dt6_out(pkt):
    """Expected after End.DT6: outer IPv6 + SRH gone, inner hlim-1, out pcap1 to the neighbor."""
    inner = Ether(bytes(pkt))[IPv6].payload
    while not isinstance(inner, IPv6):
        inner = inner.payload
    out = Ether(src=PORT1_MAC, dst=ENDX_NEIGH_MAC) / IPv6(bytes(inner))
    out[IPv6].hlim -= HOP_LIMIT_DECREMENT
    out.time = FIXED_TIME
    return out


def gen_srv6_end_dt6():
    packets = [dt6() for _ in range(4)]
    write("srv6_dt6.pcap", packets)
    write("control/srv6_dt6.pcap", [dt6_out(p) for p in packets])

    # No SRH at all, next header 41 straight after the outer header
    no_srh = [dt6(srh=False) for _ in range(4)]
    write("srv6_dt6_no_srh.pcap", no_srh)
    write("control/srv6_dt6_no_srh.pcap", [dt6_out(p) for p in no_srh])

    # Each must be discarded
    write("srv6_dt6_main_table_only.pcap", [dt6(inner_dst=DST_IP)])  # routed in table 0 only
    write("srv6_dt6_sl1.pcap", [dt6(segments=(DT6_SID, SRV6_NEXT), segleft=1)])
    write("srv6_dt6_not_ip6.pcap", [srv6(DT6_SID, [DT6_SID], 0)])  # UDP inside, not IPv6
    write("srv6_dt6_inner_hlim1.pcap", [dt6(inner_hlim=1)])


def gen_srv6_transit():
    # DA is not a local SID: 2001:db8::5 is covered by the default 2001:db8::/32 route
    packets = [srv6("2001:db8::5", [DST_IP, "2001:db8::5"], 1) for _ in range(4)]
    write("srv6_transit.pcap", packets)
    write("control/srv6_transit.pcap", [transit_out(p) for p in packets])


# SRv6 H.Encaps / H.Encaps.Red (RFC 8986 5.1, 5.2). On mOS 2001:db8:2::/48 steers into an SR
# policy; the first SID fc00:2::1 routes out pcap1 to ENDX_NEIGH_MAC. ENCAP_SIDS is in travel
# order (first segment first); the SRH stores them reversed.
ENCAP_DST = "2001:db8:2::2"
ENCAP_SA = "2001:db8::ff"
ENCAP_SIDS = ["fc00:2::1", "fc00:3::1", "fc00:4::1"]
ENCAP_SIDS_6 = [f"fc00:2::{i}" for i in range(1, 7)]
# Outer hop limit from the precomputed header, then ip6-rewrite decrements it
ENCAP_OUTER_HLIM = 255 - HOP_LIMIT_DECREMENT


def encap_in(hlim=64):
    inner = IPv6(src=SRC_IP, dst=ENCAP_DST, hlim=hlim) / UDP(sport=1234, dport=5678) / Raw(b"\x5a" * 16)
    pkt = Ether(src=SRC_MAC, dst=DST_MAC) / inner
    pkt.time = FIXED_TIME
    return pkt


def encap_out(pkt, sids, reduced=False):
    """Expected after encap: new outer IPv6 (+SRH) around the untouched inner packet, out pcap1."""
    inner = IPv6(bytes(Ether(bytes(pkt))[IPv6]))
    seglist = list(reversed(sids))  # SRH order: Segment List[0] is the last segment
    if reduced:
        seglist = seglist[:-1]  # first SID only lives in the DA
    outer = IPv6(src=ENCAP_SA, dst=sids[0], hlim=ENCAP_OUTER_HLIM, tc=0, fl=0)
    if seglist:
        outer /= IPv6ExtHdrSegmentRouting(addresses=seglist, segleft=len(sids) - 1, lastentry=len(seglist) - 1)
    out = Ether(src=PORT1_MAC, dst=ENDX_NEIGH_MAC) / outer / inner
    out = Ether(bytes(out))  # freeze lengths and next headers
    out.time = FIXED_TIME
    return out


def gen_srv6_encap():
    packets = [encap_in() for _ in range(4)]
    write("srv6_encap.pcap", packets)
    write("control/srv6_encap_h.pcap", [encap_out(p, ENCAP_SIDS) for p in packets])
    write("control/srv6_encap_h_1sid.pcap", [encap_out(p, ENCAP_SIDS[:1]) for p in packets])
    write("control/srv6_encap_h_6sid.pcap", [encap_out(p, ENCAP_SIDS_6) for p in packets])
    write("control/srv6_encap_red.pcap", [encap_out(p, ENCAP_SIDS, reduced=True) for p in packets])
    write("control/srv6_encap_red_1sid.pcap", [encap_out(p, ENCAP_SIDS[:1], reduced=True) for p in packets])
    write("control/srv6_encap_red_6sid.pcap", [encap_out(p, ENCAP_SIDS_6, reduced=True) for p in packets])

    # Must be discarded before encap: inner hop limit would expire
    write("srv6_encap_hlim1.pcap", [encap_in(hlim=1)])


# Ethernet + IPv6 + UDP headers, no FCS
IPV6_UDP_HDRS = 14 + 40 + 8
BENCH_FRAME_SIZES = (64, 1200, 1500)
BENCH_SRV6_FRAME_SIZES = (160, 1200, 1500)


def gen_bench():
    """Fixed-size frames for bench_fwd; size is the frame without FCS."""
    (DATA_DIR / "bench").mkdir(exist_ok=True)
    for size in BENCH_FRAME_SIZES:
        packets = [ipv6_udp(bytes([i]) * (size - IPV6_UDP_HDRS)) for i in range(4)]
        assert all(len(pkt) == size for pkt in packets)
        write(f"bench/ipv6_{size}.pcap", packets)

    # SRv6, one pcap per behavior; bench_fwd installs all three SIDs.
    # Smallest is 160: End/End.X headers alone are 134 B.
    bench_srv6 = {
        "end": lambda: srv6(END_SID, [DST_IP, SRV6_NEXT, END_SID], 2),
        "endx": lambda: srv6(ENDX_SID, [DST_IP, SRV6_NEXT, ENDX_SID], 2),
        "dt6": lambda: dt6(),
    }
    for size in BENCH_SRV6_FRAME_SIZES:
        for name, build in bench_srv6.items():
            packets = [pad_to(build(), size, i) for i in range(4)]
            write(f"bench/srv6_{name}_{size}.pcap", packets)

    # Encap: plain IPv6 steered into a policy by DA; sizes are before encap.
    # bench_fwd: :2::/48 H.Encaps 3 SIDs, :3::/48 H.Encaps.Red 3 SIDs, :4::/48 H.Encaps 6 SIDs (slow path)
    bench_encap = {"encap": "2001:db8:2::2", "encap_red": "2001:db8:3::2", "encap_6sid": "2001:db8:4::2"}
    for size in BENCH_FRAME_SIZES:
        for name, dst in bench_encap.items():
            packets = []
            for i in range(4):
                pkt = ipv6_udp(bytes([i]) * (size - IPV6_UDP_HDRS))
                pkt[IPv6].dst = dst
                assert len(pkt) == size
                packets.append(pkt)
            write(f"bench/srv6_{name}_{size}.pcap", packets)

    # ESP (bench_fwd: 2001:db8:5::/48 into tun1, SPI 258 out; SPI 257 in, bound to tun1).
    # Sizes are the plain frame: before encrypt, and the inner frame for decrypt.
    for size in BENCH_FRAME_SIZES:
        packets = []
        for i in range(4):
            pkt = ipv6_udp(bytes([i]) * (size - IPV6_UDP_HDRS))
            pkt[IPv6].dst = "2001:db8:5::2"
            assert len(pkt) == size
            packets.append(pkt)
        write(f"bench/esp_encrypt_{size}.pcap", packets)

        packets = []
        for i in range(4):
            inner = bytes(ipv6_udp(bytes([i]) * (size - IPV6_UDP_HDRS))[IPv6])
            pkt = Ether(src=SRC_MAC, dst=DST_MAC) / IPv6(src=SRC_IP, dst=MOS_IP, nh=50) / Raw(
                esp_tunnel(inner, seq=i + 1, iv=(i + 1).to_bytes(8, "big"))
            )
            pkt.time = FIXED_TIME
            packets.append(pkt)
        write(f"bench/esp_decrypt_{size}.pcap", packets)


# mOS's own global address on if0 (tests/test_pcap_common.h)
MOS_IP = "2001:db8::ff"
ICMP6_ECHO_ID = 0x1234
ICMP6_ECHO_SEQ = 7
ICMP6_ECHO_DATA = b"mos-echo-request"


def gen_icmp6():
    echo = Ether(src=SRC_MAC, dst=DST_MAC) / IPv6(src=SRC_IP, dst=MOS_IP) / ICMPv6EchoRequest(
        id=ICMP6_ECHO_ID, seq=ICMP6_ECHO_SEQ, data=ICMP6_ECHO_DATA
    )
    echo.time = FIXED_TIME
    write("icmp6_echo.pcap", [echo])

    # An ICMPv6 error toward an unrouted address: mOS must not answer an error with an error
    err = Ether(src=SRC_MAC, dst=DST_MAC) / IPv6(src=SRC_IP, dst=DST_IP) / ICMPv6DestUnreach(code=0) / Raw(
        b"\x5a" * 48
    )
    err.time = FIXED_TIME
    write("icmp6_error_unrouted.pcap", [err])


# Static SA in tests/net/test_esp_decrypt.c: key/salt from draft-mcgrew-gcm-test-01 (2nd
# AES-128 case); SPI = MNET_IPSEC_SA_SPI_BASE (256) + slot 1
ESP_SPI = 257
ESP_KEY = bytes.fromhex("feffe9928665731c6d6a8f9467308308")
ESP_SALT = bytes.fromhex("cafebabe")
ESP_INNER_DATA = b"mos-esp-inner"  # 61-byte inner packet -> 1 byte of padding


def esp_tunnel(inner, spi=ESP_SPI, seq=1, iv=bytes(7) + b"\x01"):
    """RFC 4303/4106 tunnel mode: hdr(spi, seq) | IV | E(inner | pad | pad_len | 41) | ICV"""
    pad_len = -(len(inner) + 2) % 4
    plaintext = inner + bytes(range(1, pad_len + 1)) + bytes([pad_len, 41])
    hdr = spi.to_bytes(4, "big") + seq.to_bytes(4, "big")
    return hdr + iv + AESGCM(ESP_KEY).encrypt(ESP_SALT + iv, plaintext, hdr)


def gen_esp_decrypt():
    inner = IPv6(src=SRC_IP, dst=DST_IP) / UDP(sport=1234, dport=5678) / Raw(ESP_INNER_DATA)

    def outer(esp):
        pkt = Ether(src=SRC_MAC, dst=DST_MAC) / IPv6(src=SRC_IP, dst=MOS_IP, nh=50) / Raw(esp)
        pkt.time = FIXED_TIME
        return pkt

    good = esp_tunnel(bytes(inner))
    bad_icv = good[:-1] + bytes([good[-1] ^ 0x01])
    wrong_spi = esp_tunnel(bytes(inner), spi=ESP_SPI + 1)
    write("esp_decrypt.pcap", [outer(good), outer(bad_icv), outer(wrong_spi)])

    # Only the good one comes out: decapped inner, routed back out if0
    out = Ether(src=SRC_MAC, dst=DST_MAC) / IPv6(bytes(inner))
    write("control/esp_decrypt.pcap", [rewritten(out)])


# tests/net/test_esp_encrypt.c routes this /48 into tun0
ESP_ENCRYPT_DST = "2001:db8:c::5"


def gen_esp_encrypt():
    """One plain IPv6 packet into the tunnel; the test decrypts what comes out"""
    pkt = Ether(src=SRC_MAC, dst=DST_MAC) / IPv6(src=SRC_IP, dst=ESP_ENCRYPT_DST) / UDP(
        sport=1234, dport=5678
    ) / Raw(ESP_INNER_DATA)
    pkt.time = FIXED_TIME
    write("esp_encrypt.pcap", [pkt])

    # tun0 MTU 1426 (1500 port - 72 fixed ESP overhead, rounded for the 4-byte trailer
    # alignment): 1427 gets Packet Too Big, 1426 is encrypted into exactly 1500
    def inner_of(size):
        p = Ether(src=SRC_MAC, dst=DST_MAC) / IPv6(src=SRC_IP, dst=ESP_ENCRYPT_DST) / UDP(
            sport=1234, dport=5678
        ) / Raw(bytes(size - 48))
        p.time = FIXED_TIME
        assert len(p[IPv6]) == size
        return p

    write("esp_encrypt_mtu.pcap", [inner_of(1427), inner_of(1426)])


def pad_to(pkt, size, fill):
    """Grow the Raw payload of a freshly built packet so the frame is exactly size bytes."""
    pkt[Raw].load += bytes([fill]) * (size - len(pkt))
    assert len(pkt) == size, (len(pkt), size)
    return pkt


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
    gen_srv6_endx()
    gen_srv6_end()
    gen_srv6_end_dt6()
    gen_srv6_transit()
    gen_srv6_encap()
    gen_icmp6()
    gen_esp_decrypt()
    gen_esp_encrypt()
    gen_bench()


if __name__ == "__main__":
    main()
