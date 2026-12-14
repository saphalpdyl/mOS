#!/usr/bin/env python3
"""routes.txt (tools/fibgen) -> VPP CLI script, same FIB as the mOS hardware benchmark.

LKO i (1..16) -> next hop fd00:ff::i, all resolving to TRex's MAC out eth1.
End SIDs (LKO > adjs) become SRv6 End localsids, like in mOS.
"""

import ipaddress
from pathlib import Path

FIB = Path(__file__).resolve().parents[2] / "tests" / "data" / "bench" / "fib"
IF = "eth1"
MAC = "02:00:00:00:00:02"
TREX_MAC = "90:e2:ba:eb:01:88"

out = []
n_adjs = 0
n_routes = 0
for line in open(FIB / "routes.txt"):
    p = line.split()
    if not p or p[0].startswith("#"):
        continue
    if p[0] == "adjs":
        n_adjs = int(p[1])
        out += [
            f"set interface mac address {IF} {MAC}",
            f"set interface state {IF} up",
            f"set interface ip address {IF} fd00:ff::ffff/64",
        ]
        out += [f"set ip neighbor {IF} fd00:ff::{i:x} {TREX_MAC} static" for i in range(1, n_adjs + 1)]
        continue
    prefix = ipaddress.IPv6Address(int(p[1], 16))
    lko = int(p[3])
    if lko > n_adjs:
        out.append(f"sr localsid address {prefix} behavior end")
    else:
        out.append(f"ip route add {prefix}/{p[2]} via fd00:ff::{lko:x} {IF}")
    n_routes += 1

(FIB / "vpp_routes.cli").write_text("\n".join(out) + "\n")
print(f"{FIB / 'vpp_routes.cli'}: {n_routes} routes, {n_adjs} next hops")
