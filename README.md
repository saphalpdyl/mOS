<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/logo/mos-banner-dark.svg">
  <source media="(prefers-color-scheme: light)" srcset="docs/images/logo/mos-banner-light.svg">
  <img alt="mOS" src="docs/images/logo/mos-banner-light.svg" width="128">
</picture>

---

A [VPP](https://fd.io/)-style vector packet processing unikernel for SRv6, or... at least my shot at it.

> [!NOTE]
> The repository on GitHub is a mirror maintained for visibility. Issue tracking and active development are done
on [Forgejo](https://git.saphal.me/saphalpdyl/mos).

## Status

Done/In-progress:

- Graph processing and foundational nodes (ethernet-input, ip6-lookup, ip6-rewrite, drop, interface-tx, interface-rx,
  icmp-create)
- Unikraft build
- `End.X` and IPv6 forwarding supported.

Not yet:

- 10 Mpps per core (~5 Gbit/s @ worst; ~120 Gbit/s @ best)
- Extensive SRv6 support: `End`, `End.X`, `End.DT6`, `End.DX2/6` with **USD**, **PSP**, **USP**, and **NEXT-C-SID** with
  `H.Encaps` & `H.Encaps.Red`
- Neighbor Discovery (NS/NA)
- .... others as I figure it out

## Graph

What the current node graph looks like.

![Current graph layout](out/mos_graph.svg)

## Benchmark

Benchmark runs will be updated here. Currently, the Mpps per core (both 64B and 1500B packets) is unrealistically high
because of the lack of cache miss. I'll build a more robust test harness capable of sending complicated packets with
numerous FIB routes, enough to make cache miss an issue.

```shell
node                          packets        calls  pkts/call
drop                                0            0        0.0
ethernet-input              158072832       617472      256.0
ip6-input                   158072832       617472      256.0
ip6-lookup                  158072832       617472      256.0
ip6-rewrite                 158072832       617472      256.0
interface-tx@null0          158072832       617472      256.0
pcap-replay-rx              158072832       617472      256.0

tests/data/bench/ipv6_64.pcap: 3.00 s, 158072832 packets
52.68 Mpps, 19.0 ns/packet
node                          packets        calls  pkts/call
drop                                0            0        0.0
ethernet-input              101974016       398336      256.0
ip6-input                   101974016       398336      256.0
ip6-lookup                  101974016       398336      256.0
ip6-rewrite                 101974016       398336      256.0
interface-tx@null0          101974016       398336      256.0
pcap-replay-rx              101974016       398336      256.0

tests/data/bench/ipv6_1200.pcap: 3.00 s, 101974016 packets
33.96 Mpps, 29.4 ns/packet
node                          packets        calls  pkts/call
drop                                0            0        0.0
ethernet-input               90439680       353280      256.0
ip6-input                    90439680       353280      256.0
ip6-lookup                   90439680       353280      256.0
ip6-rewrite                  90439680       353280      256.0
interface-tx@null0           90439680       353280      256.0
pcap-replay-rx               90439680       353280      256.0

tests/data/bench/ipv6_1500.pcap: 3.01 s, 90439680 packets
30.07 Mpps, 33.3 ns/packet
```

---
<p align="left">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/images/logo/mos-banner-grayscale-dark.svg">
    <source media="(prefers-color-scheme: light)" srcset="docs/images/logo/mos-banner-grayscale-light.svg">
    <img alt="mOS" src="docs/images/logo/mos-banner-grayscale-light.svg" width="56" align="absmiddle">
  </picture>
  &nbsp;by saphalpdyl
</p>
