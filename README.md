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

**AMD Ryzen 9 7950X 16-Core Processor**, pinned to CPU 2, 3 s per run, commit `55e3bac`, 2026-12-04

| Traffic | Frame (B) | Mpps | ns/pkt | Gbit/s | p50 (µs) | p99 (µs) | p99.99 (µs) | max (µs) | Drops |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| IPv6 forward | 64 | 46.33 | 21.6 | 23.7 | 5.4 | 8.1 | 17.9 | 52.0 | 0 |
| IPv6 forward | 1200 | 29.28 | 34.2 | 281.1 | 8.3 | 13.2 | 29.7 | 83.2 | 0 |
| IPv6 forward | 1500 | 28.39 | 35.2 | 340.7 | 8.9 | 13.1 | 26.5 | 72.0 | 0 |
| SRv6 End.X | 160 | 41.54 | 24.1 | 53.2 | 6.1 | 8.6 | 21.2 | 53.7 | 0 |
| SRv6 End.X | 1200 | 29.62 | 33.8 | 284.4 | 8.6 | 11.5 | 24.7 | 49.4 | 0 |
| SRv6 End.X | 1500 | 26.89 | 37.2 | 322.7 | 9.4 | 13.8 | 27.8 | 48.9 | 0 |
| SRv6 End | 160 | 31.00 | 32.3 | 39.7 | 8.2 | 11.2 | 23.9 | 77.4 | 0 |
| SRv6 End | 1200 | 23.83 | 42.0 | 228.8 | 10.5 | 16.2 | 32.0 | 82.0 | 0 |
| SRv6 End | 1500 | 21.50 | 46.5 | 258.0 | 11.3 | 18.1 | 31.0 | 71.1 | 0 |
| SRv6 End.DT6 | 160 | 33.03 | 30.3 | 42.3 | 7.7 | 10.3 | 23.4 | 86.5 | 0 |
| SRv6 End.DT6 | 1200 | 25.05 | 39.9 | 240.5 | 10.1 | 13.7 | 26.6 | 53.4 | 0 |
| SRv6 End.DT6 | 1500 | 23.63 | 42.3 | 283.6 | 10.7 | 14.2 | 27.3 | 54.4 | 0 |
| SRv6 H.Encaps (3 SIDs) | 64 | 30.41 | 32.9 | 15.6 | 8.3 | 11.7 | 23.9 | 61.0 | 0 |
| SRv6 H.Encaps (3 SIDs) | 1200 | 22.29 | 44.9 | 214.0 | 11.3 | 15.6 | 31.9 | 64.0 | 0 |
| SRv6 H.Encaps (3 SIDs) | 1500 | 21.13 | 47.3 | 253.6 | 11.9 | 18.2 | 31.0 | 65.7 | 0 |
| SRv6 H.Encaps.Red (3 SIDs) | 64 | 29.77 | 33.6 | 15.2 | 8.5 | 11.5 | 24.7 | 251.8 | 0 |
| SRv6 H.Encaps.Red (3 SIDs) | 1200 | 22.43 | 44.6 | 215.3 | 11.3 | 15.5 | 29.6 | 64.8 | 0 |
| SRv6 H.Encaps.Red (3 SIDs) | 1500 | 21.18 | 47.2 | 254.2 | 11.9 | 16.1 | 32.6 | 58.4 | 0 |
| SRv6 H.Encaps (6 SIDs, slow path) | 64 | 27.60 | 36.2 | 14.1 | 9.0 | 13.5 | 28.3 | 51.9 | 0 |
| SRv6 H.Encaps (6 SIDs, slow path) | 1200 | 16.11 | 62.1 | 154.7 | 15.5 | 23.4 | 40.1 | 64.8 | 0 |
| SRv6 H.Encaps (6 SIDs, slow path) | 1500 | 14.93 | 67.0 | 179.2 | 16.6 | 25.5 | 43.1 | 73.8 | 0 |

Null backend, no NIC: Gbit/s is Mpps × frame size, not wire rate. Latency is per 256-packet frame (one `run_once`). Encap frame sizes are before encap.

---
<p align="left">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/images/logo/mos-banner-grayscale-dark.svg">
    <source media="(prefers-color-scheme: light)" srcset="docs/images/logo/mos-banner-grayscale-light.svg">
    <img alt="mOS" src="docs/images/logo/mos-banner-grayscale-light.svg" width="56" align="absmiddle">
  </picture>
  &nbsp;by saphalpdyl
</p>
