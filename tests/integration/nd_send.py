import sys
from socket import AF_INET6, inet_pton

from scapy.layers.l2 import Ether
from scapy.layers.inet6 import IPv6, ICMPv6ND_NS, ICMPv6ND_NA, ICMPv6NDOptSrcLLAddr, ICMPv6NDOptDstLLAddr
from scapy.all import sendp
from scapy.utils6 import in6_getnsmac

MOS_MAC="02:00:00:00:01:01"
MOS_LL="fe80::ff:fe00:101" # EUI-64 of MOS_MAC
DIFF_MAC="02:00:00:00:99:99" # To test for the ll_addr not same conditions

kind = sys.argv[1]
a = dict(arg.split("=", 1) for arg in sys.argv[2:])
src = a["src"]
mac = a["mac"]
dst = a.get("dst", MOS_LL)
hlim = int(a.get("hlim", 255))

# Multicast dst (e.g. ff02::1) goes to 33:33 + its low 32 bits
dst_mac = in6_getnsmac(inet_pton(AF_INET6, dst)) if dst.startswith("ff") else MOS_MAC

pkt = Ether(src=mac, dst=dst_mac) / IPv6(src=src, dst=dst, hlim=hlim);

if kind == "ns":
    pkt = pkt / ICMPv6ND_NS(tgt=MOS_LL) / ICMPv6NDOptSrcLLAddr(lladdr=mac)
else:
    R = a.get("R", 0)
    O = a.get("O", 0)
    S = a.get("S", 0)
    pkt = pkt / ICMPv6ND_NA(tgt=src, R=int(R), S=int(S), O=int(O))

    ll = a.get("ll", "none")
    if ll != "none":
        pkt = pkt / ICMPv6NDOptDstLLAddr(lladdr=mac if ll == "same" else DIFF_MAC)

sendp(pkt, iface="eth1", verbose=False)