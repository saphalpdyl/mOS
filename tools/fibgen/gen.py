#!/usr/bin/env python3
"""
Large-FIB benchmark data for bench_fwd (stdlib only, no scapy: 65K packets would take minutes).

Writes to tests/data/bench/fib/:
  routes.txt       route file, bench_fwd's 4th argument
  ipv6_64.pcap     64 B plain IPv6, destinations spread over every route
  mixed_64.pcap    same, with --srv6-pct of the packets as SRv6 End to random SIDs

routes.txt format (one item per line, '#' starts a comment):
  adjs N                     N adjacencies, LKO i -> adj i (1..N), all out null0
                             LKO N+1 is an End localsid (seg6 local entry 1)
  r <32 hex> <len> <lko>     route in table 0

routes.mos: the same routes for `mosctl route load`, one "<prefix> lko<N> 0" per line.
fib.moscfg: `mosctl load-config` file for the hardware benchmark: adjs out moxy0 to TRex,
  their lkos, the End localsid, then routes.mos, then starts the dcores.
"""

import argparse
import ipaddress
import random
import struct
from pathlib import Path

OUT_DIR = Path(__file__).resolve().parents[2] / "tests" / "data" / "bench" / "fib"

SRC_MAC = bytes.fromhex("020000000001")
DST_MAC = bytes.fromhex("020000000002")  # null0's MAC in bench_fwd
SRC_IP = ipaddress.IPv6Address("2001:db8::1").packed
FIXED_TIME = 1700000000

N_ADJS = 16
END_LKO = N_ADJS + 1

# (prefix length, share of the non-SID routes); roughly an edge router's mix
PREFIX_MIX = [(32, 0.02), (40, 0.03), (44, 0.05), (48, 0.40), (56, 0.20), (64, 0.30)]

# Hardware benchmark: every adj goes back out moxy0 to the TRex port
MOS_IFACE = "moxy0"
TREX_MAC = "90:e2:ba:eb:01:88"

UNROUTED_PCT = 5  # destinations outside 2000::/3: only the default route matches


def rand_prefix(rng, top, top_bits, plen):
    """Random prefix of length plen whose first top_bits bits are top."""
    v = (top << (128 - top_bits)) | rng.getrandbits(128 - top_bits)
    return v & (((1 << plen) - 1) << (128 - plen)) if plen else 0


def gen_routes(rng, n_routes, n_sids):
    """Returns (plain routes, sids) as lists of (value, plen, lko)."""
    seen = set()
    routes = []
    for plen, share in PREFIX_MIX:
        want = round(n_routes * share)
        while want:
            v = rand_prefix(rng, 0b001, 3, plen)  # 2000::/3, global unicast
            if (v, plen) in seen:
                continue
            seen.add((v, plen))
            routes.append((v, plen, rng.randint(1, N_ADJS)))
            want -= 1

    sids = set()
    while len(sids) < n_sids:
        sids.add(rand_prefix(rng, 0xFC00, 16, 128))  # fc00::/16 locators
    return routes, [(v, 128, END_LKO) for v in sorted(sids)]


def write_routes(path, routes, sids):
    with open(path, "w") as f:
        f.write(f"# tools/fibgen: {len(routes)} routes, {len(sids)} End SIDs, default route\n")
        f.write(f"adjs {N_ADJS}\n")
        f.write(f"r {0:032x} 0 1\n")  # default route
        for v, plen, lko in routes + sids:
            f.write(f"r {v:032x} {plen} {lko}\n")


def write_mos_routes(path, routes, sids):
    with open(path, "w") as f:
        f.write("::/0 lko1 0\n")
        for v, plen, lko in routes + sids:
            f.write(f"{ipaddress.IPv6Address(v)}/{plen} lko{lko} 0\n")


def write_moscfg(path):
    with open(path, "w") as f:
        f.write("# tools/fibgen: mosctl load-config fib.moscfg\n")
        for i in range(1, N_ADJS + 1):
            f.write(f"adj set adj{i} --iface {MOS_IFACE} --mac {TREX_MAC}\n")
            f.write(f"lko set lko{i} --type adj --target adj{i}\n")
        f.write("seg6-local set end1 --behavior end\n")
        f.write(f"lko set lko{END_LKO} --type localsid --target end1\n")
        f.write("route load routes.mos\n")
        f.write("lc start\n")


def rand_dst(rng, routes):
    if rng.randrange(100) < UNROUTED_PCT:
        return (0b01 << 126) | rng.getrandbits(126)  # 4000::/2
    v, plen, _ = rng.choice(routes)
    return v | (rng.getrandbits(128 - plen) if plen < 128 else 0)


def ipv6_udp(dst, payload_len=2, hlim=64):
    """Ethernet + IPv6 + UDP; 64 B with the default payload. UDP checksum 0 (unchecked)."""
    udp = struct.pack("!HHHH", 1234, 5678, 8 + payload_len, 0) + b"\x5a" * payload_len
    ip6 = struct.pack("!IHBB", 6 << 28, len(udp), 17, hlim) + SRC_IP + dst.to_bytes(16, "big")
    return DST_MAC + SRC_MAC + b"\x86\xdd" + ip6 + udp


def srv6_end(sid, final_dst, hlim=64):
    """Ethernet + IPv6 (DA = SID) + SRH [final_dst, sid], SL 1 + UDP."""
    udp = struct.pack("!HHHH", 1234, 5678, 10, 0) + b"\x5a\x5a"
    segs = [final_dst, sid]  # Segment List[0] is the last segment
    srh = struct.pack("!BBBBBBH", 17, 2 * len(segs), 4, 1, len(segs) - 1, 0, 0)
    srh += b"".join(s.to_bytes(16, "big") for s in segs)
    payload = srh + udp
    ip6 = struct.pack("!IHBB", 6 << 28, len(payload), 43, hlim) + SRC_IP + sid.to_bytes(16, "big")
    return DST_MAC + SRC_MAC + b"\x86\xdd" + ip6 + payload


def write_pcap(path, frames):
    with open(path, "wb") as f:
        f.write(struct.pack("<IHHiIII", 0xA1B2C3D4, 2, 4, 0, 0, 65535, 1))
        for fr in frames:
            f.write(struct.pack("<IIII", FIXED_TIME, 0, len(fr), len(fr)))
            f.write(fr)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--routes", type=int, default=25_000, help="non-SID routes (default 25000)")
    ap.add_argument("--sids", type=int, default=500, help="End SIDs at /128 (default 500)")
    ap.add_argument("--pkts", type=int, default=65_536, help="packets per pcap (default 65536)")
    ap.add_argument("--srv6-pct", type=int, default=10, help="SRv6 share of mixed_64.pcap (default 10)")
    ap.add_argument("--seed", type=int, default=1)
    args = ap.parse_args()

    rng = random.Random(args.seed)
    routes, sids = gen_routes(rng, args.routes, args.sids)

    OUT_DIR.mkdir(parents=True, exist_ok=True)
    write_routes(OUT_DIR / "routes.txt", routes, sids)
    write_mos_routes(OUT_DIR / "routes.mos", routes, sids)
    write_moscfg(OUT_DIR / "fib.moscfg")

    plain = [ipv6_udp(rand_dst(rng, routes)) for _ in range(args.pkts)]
    write_pcap(OUT_DIR / "ipv6_64.pcap", plain)

    mixed = []
    for _ in range(args.pkts):
        if sids and rng.randrange(100) < args.srv6_pct:
            mixed.append(srv6_end(rng.choice(sids)[0], rand_dst(rng, routes)))
        else:
            mixed.append(ipv6_udp(rand_dst(rng, routes)))
    write_pcap(OUT_DIR / "mixed_64.pcap", mixed)

    lens = sorted({p for _, p, _ in routes + sids} | {0})
    print(f"{OUT_DIR}: {len(routes)} routes + {len(sids)} SIDs + default, prefix lengths {lens}")
    print(f"  ipv6_64.pcap, mixed_64.pcap ({args.srv6_pct}% SRv6 End): {args.pkts} packets each")


if __name__ == "__main__":
    main()
