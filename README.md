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

Benchmark runs will be updated here. *Benchmarking code is AI-assissted and extensively verified.*

### Stressed-case benchmark

Stress-run with 1000000 64B packets each with 281K IPv6 routes and 21K SRv6 SIDs installed with 8 unique prefix length.
**NOTE**: This benchmark was run on a fairly busy linux workstation without unikernel isolation or proper CPU core
isolation (only taskset). The numbers likely undermine the forwarding plane's true stats.

**AMD Ryzen 9 7950X 16-Core Processor**, CPU 2, 3 s per run, commit `b4e09b8`

| Traffic  | Mpps | ns/pkt | p50 (µs) | p99 (µs) | p99.99 (µs) | max (µs) | Drops |
|----------|-----:|-------:|---------:|---------:|------------:|---------:|------:|
| ipv6_64  | 7.77 |  128.8 |     32.4 |     43.7 |        76.5 |     84.6 |     0 |
| mixed_64 | 6.83 |  146.4 |     36.7 |     53.4 |        82.9 |     91.4 |     0 | 

### General Benchmark

The Mpps per core (both 64B and 1500B packets) is unrealistically high because everything in L1, L2, and L3 caches.

**AMD Ryzen 9 7950X 16-Core Processor**, pinned to CPU 2, 3 s per run, commit `40a92a2`, 2026-12-04

| Traffic                           | Frame (B) |  Mpps | ns/pkt | Gbit/s | p50 (µs) | p99 (µs) | p99.99 (µs) | max (µs) | Drops |
|-----------------------------------|----------:|------:|-------:|-------:|---------:|---------:|------------:|---------:|------:|
| IPv6 forward                      |        64 | 42.58 |   23.5 |   21.8 |      5.9 |      8.3 |        18.5 |     48.0 |     0 |
| IPv6 forward                      |      1200 | 28.25 |   35.4 |  271.2 |      9.0 |     11.6 |        26.1 |     67.0 |     0 |
| IPv6 forward                      |      1500 | 26.86 |   37.2 |  322.3 |      9.4 |     12.4 |        26.0 |     45.8 |     0 |
| SRv6 End.X                        |       160 | 39.64 |   25.2 |   50.7 |      6.4 |      9.1 |        21.4 |     49.4 |     0 |
| SRv6 End.X                        |      1200 | 29.11 |   34.3 |  279.5 |      8.7 |     11.8 |        24.7 |     48.0 |     0 |
| SRv6 End.X                        |      1500 | 27.12 |   36.9 |  325.4 |      9.3 |     12.5 |        24.8 |     57.6 |     0 |
| SRv6 End                          |       160 | 29.67 |   33.7 |   38.0 |      8.6 |     11.1 |        24.4 |     54.7 |     0 |
| SRv6 End                          |      1200 | 22.79 |   43.9 |  218.8 |     11.1 |     14.3 |        28.2 |     52.0 |     0 |
| SRv6 End                          |      1500 | 21.67 |   46.1 |  260.0 |     11.7 |     14.6 |        28.4 |     58.7 |     0 |
| SRv6 End.DT6                      |       160 | 30.35 |   32.9 |   38.8 |      8.3 |     10.7 |        23.4 |     56.9 |     0 |
| SRv6 End.DT6                      |      1200 | 24.15 |   41.4 |  231.8 |     10.5 |     13.6 |        26.7 |     64.9 |     0 |
| SRv6 End.DT6                      |      1500 | 22.43 |   44.6 |  269.2 |     11.2 |     15.0 |        28.2 |     62.1 |     0 |
| SRv6 H.Encaps (3 SIDs)            |        64 | 28.29 |   35.3 |   14.5 |      9.0 |     11.5 |        25.6 |     59.1 |     0 |
| SRv6 H.Encaps (3 SIDs)            |      1200 | 20.99 |   47.6 |  201.5 |     12.0 |     15.0 |        27.9 |     52.9 |     0 |
| SRv6 H.Encaps (3 SIDs)            |      1500 | 19.94 |   50.2 |  239.3 |     12.7 |     15.9 |        30.6 |     60.2 |     0 |
| SRv6 H.Encaps.Red (3 SIDs)        |        64 | 27.62 |   36.2 |   14.1 |      9.2 |     11.6 |        24.5 |     47.4 |     0 |
| SRv6 H.Encaps.Red (3 SIDs)        |      1200 | 21.40 |   46.7 |  205.4 |     11.9 |     14.9 |        28.2 |     46.1 |     0 |
| SRv6 H.Encaps.Red (3 SIDs)        |      1500 | 19.92 |   50.2 |  239.0 |     12.8 |     15.6 |        29.5 |     54.5 |     0 |
| SRv6 H.Encaps (6 SIDs, slow path) |        64 | 25.90 |   38.6 |   13.3 |      9.8 |     12.1 |        25.0 |     67.6 |     0 |
| SRv6 H.Encaps (6 SIDs, slow path) |      1200 | 15.67 |   63.8 |  150.4 |     16.2 |     19.8 |        34.8 |     64.9 |     0 |
| SRv6 H.Encaps (6 SIDs, slow path) |      1500 | 14.51 |   68.9 |  174.1 |     17.4 |     22.5 |        38.7 |     73.2 |     0 |

Null backend, no NIC: Gbit/s is Mpps × frame size, not wire rate. Latency is per 256-packet frame (one `run_once`).
Encap frame sizes are before encap.


---
<p align="left">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/images/logo/mos-banner-grayscale-dark.svg">
    <source media="(prefers-color-scheme: light)" srcset="docs/images/logo/mos-banner-grayscale-light.svg">
    <img alt="mOS" src="docs/images/logo/mos-banner-grayscale-light.svg" width="56" align="absmiddle">
  </picture>
  &nbsp;by saphalpdyl
</p>
