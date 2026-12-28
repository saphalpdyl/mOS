import sys

from scapy.all import sniff
from scapy.layers.inet6 import IPv6, ICMPv6ND_RA, ICMPv6ND_RS

MOS_LL = "fe80::ff:fe00:101"  # EUI-64 of 02:00:00:00:01:01

# Usage: nd_sniff.py <seconds> [stop_after_n_ra]. Prints "ra=<n> rs=<n>".
secs = float(sys.argv[1])
stop_ra = int(sys.argv[2]) if len(sys.argv) > 2 else 0

n = {"ra": 0, "rs": 0}


def count(p):
    if p.haslayer(ICMPv6ND_RA) and p[IPv6].src == MOS_LL and p[IPv6].dst == "ff02::1":
        n["ra"] += 1
    elif p.haslayer(ICMPv6ND_RS):
        n["rs"] += 1


sniff(iface="eth1", timeout=secs, prn=count, store=False,
      stop_filter=lambda _: stop_ra and n["ra"] >= stop_ra)

print(f"ra={n['ra']} rs={n['rs']}")
