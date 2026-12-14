#!/usr/bin/env python3
"""routes.txt (tools/fibgen) -> DPDK l3fwd --rule_ipv6 file, every route out port 0.

Skips the default route (l3fwd's LPM rejects /0; its misses go back out the input port anyway).
"""

import ipaddress
from pathlib import Path

FIB = Path(__file__).resolve().parents[2] / "tests" / "data" / "bench" / "fib"

out = []
for line in open(FIB / "routes.txt"):
    p = line.split()
    if not p or p[0] != "r" or p[2] == "0":
        continue
    out.append(f"R{ipaddress.IPv6Address(int(p[1], 16))}/{p[2]} 0")

(FIB / "l3fwd_v6.cfg").write_text("\n".join(out) + "\n")
print(f"{FIB / 'l3fwd_v6.cfg'}: {len(out)} routes")
