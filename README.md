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
numerous FIB routes, enough to make cache miss an issue. *Benchmarking code is AI-assissted and extensively verified.*

**AMD Ryzen 9 7950X 16-Core Processor**, pinned to CPU 2, 3 s per run, commit `71bc5a4`, 2026-12-03

| Traffic | Frame (B) | Mpps | ns/pkt | Gbit/s | p50 (µs) | p99 (µs) | p99.99 (µs) | max (µs) | Drops |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| IPv6 forward | 64 | 30.58 | 32.7 | 15.7 | 8.2 | 11.1 | 22.3 | 44.1 | 0 |
| IPv6 forward | 1200 | 23.70 | 42.2 | 227.5 | 10.7 | 13.9 | 26.1 | 49.2 | 0 |
| IPv6 forward | 1500 | 22.18 | 45.1 | 266.2 | 11.5 | 14.4 | 26.5 | 67.8 | 0 |
| SRv6 End.X | 160 | 39.10 | 25.6 | 50.0 | 6.5 | 8.5 | 21.1 | 49.4 | 0 |
| SRv6 End.X | 1200 | 28.64 | 34.9 | 274.9 | 8.8 | 12.2 | 24.0 | 44.8 | 0 |
| SRv6 End.X | 1500 | 26.16 | 38.2 | 313.9 | 9.7 | 12.3 | 25.4 | 42.9 | 0 |
| SRv6 End | 160 | 24.46 | 40.9 | 31.3 | 10.4 | 13.2 | 25.4 | 48.2 | 0 |
| SRv6 End | 1200 | 19.41 | 51.5 | 186.3 | 13.1 | 16.6 | 33.3 | 63.2 | 0 |
| SRv6 End | 1500 | 18.41 | 54.3 | 220.9 | 13.8 | 17.0 | 29.2 | 52.1 | 0 |
| SRv6 End.DT6 | 160 | 27.88 | 35.9 | 35.7 | 9.1 | 11.6 | 23.4 | 48.1 | 0 |
| SRv6 End.DT6 | 1200 | 21.38 | 46.8 | 205.2 | 11.8 | 18.3 | 39.4 | 65.4 | 0 |
| SRv6 End.DT6 | 1500 | 20.57 | 48.6 | 246.8 | 12.3 | 16.1 | 33.6 | 51.4 | 0 |

Null backend, no NIC: Gbit/s is Mpps × frame size, not wire rate. Latency is per 256-packet frame (one `run_once`).

---
<p align="left">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/images/logo/mos-banner-grayscale-dark.svg">
    <source media="(prefers-color-scheme: light)" srcset="docs/images/logo/mos-banner-grayscale-light.svg">
    <img alt="mOS" src="docs/images/logo/mos-banner-grayscale-light.svg" width="56" align="absmiddle">
  </picture>
  &nbsp;by saphalpdyl
</p>
