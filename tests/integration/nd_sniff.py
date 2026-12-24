import sys

from scapy.all import sniff
from scapy.layers.inet6 import IPv6, ICMPv6ND_RA, ICMPv6ND_RS

MOS_LL = "fe80::ff:fe00:2"

# Usage: nd_sniff.py <seconds>. Prints "ra=<n> rs=<n>".
secs = float(sys.argv[1])
pkts = sniff(iface="eth1", timeout=secs)

ra = sum(1 for p in pkts if p.haslayer(ICMPv6ND_RA)
         and p[IPv6].src == MOS_LL and p[IPv6].dst == "ff02::1")
rs = sum(1 for p in pkts if p.haslayer(ICMPv6ND_RS))

print(f"ra={ra} rs={rs}")
