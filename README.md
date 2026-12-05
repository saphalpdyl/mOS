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

**AMD Ryzen 9 7950X 16-Core Processor**, CPU 2, 3 s per run, 281001 routes, commit `420c381`

| Traffic  |  Mpps | ns/pkt | p50 (µs) | p99 (µs) | p99.99 (µs) | max (µs) | Drops |
|----------|------:|-------:|---------:|---------:|------------:|---------:|------:|
| ipv6_64  | 15.28 |   65.5 |     16.3 |     25.2 |        51.4 |     83.3 |     0 |
| mixed_64 | 11.70 |   85.5 |     19.4 |     66.9 |       109.7 |    566.4 |     0 ||

### General Benchmark

The Mpps per core (both 64B and 1500B packets) is unrealistically high because everything in L1, L2, and L3 caches.

**AMD Ryzen 9 7950X 16-Core Processor**, pinned to CPU 2, 3 s per run, commit `420c381`, 2026-12-04

| Traffic                           | Frame (B) |  Mpps | ns/pkt | Gbit/s | p50 (µs) | p99 (µs) | p99.99 (µs) | max (µs) | Drops |
|-----------------------------------|----------:|------:|-------:|-------:|---------:|---------:|------------:|---------:|------:|
| IPv6 forward                      |        64 | 42.42 |   23.6 |   21.7 |      5.9 |      8.1 |        20.5 |     46.1 |     0 |
| IPv6 forward                      |      1200 | 28.16 |   35.5 |  270.3 |      9.0 |     11.5 |        25.1 |     63.6 |     0 |
| IPv6 forward                      |      1500 | 26.10 |   38.3 |  313.2 |      9.7 |     13.3 |        26.7 |     53.6 |     0 |
| SRv6 End.X                        |       160 | 39.64 |   25.2 |   50.7 |      6.4 |      8.9 |        21.9 |     51.5 |     0 |
| SRv6 End.X                        |      1200 | 29.09 |   34.4 |  279.3 |      8.7 |     11.9 |        25.2 |     53.6 |     0 |
| SRv6 End.X                        |      1500 | 25.96 |   38.5 |  311.5 |      9.7 |     13.4 |        30.6 |     71.1 |     0 |
| SRv6 End                          |       160 | 27.71 |   36.1 |   35.5 |      9.1 |     12.7 |        23.4 |     52.3 |     0 |
| SRv6 End                          |      1200 | 21.67 |   46.1 |  208.0 |     11.5 |     17.6 |        32.7 |     63.3 |     0 |
| SRv6 End                          |      1500 | 20.56 |   48.6 |  246.7 |     12.2 |     18.2 |        33.1 |     63.7 |     0 |
| SRv6 End.DT6                      |       160 | 29.80 |   33.6 |   38.1 |      8.5 |     11.3 |        25.6 |     56.2 |     0 |
| SRv6 End.DT6                      |      1200 | 22.94 |   43.6 |  220.2 |     11.0 |     15.2 |        29.5 |     69.4 |     0 |
| SRv6 End.DT6                      |      1500 | 21.19 |   47.2 |  254.3 |     11.7 |     17.7 |        32.8 |     58.4 |     0 |
| SRv6 H.Encaps (3 SIDs)            |        64 | 26.03 |   38.4 |   13.3 |      9.5 |     14.3 |        30.1 |     67.9 |     0 |
| SRv6 H.Encaps (3 SIDs)            |      1200 | 20.30 |   49.3 |  194.9 |     12.0 |     18.8 |        35.4 |     67.0 |     0 |
| SRv6 H.Encaps (3 SIDs)            |      1500 | 18.73 |   53.4 |  224.8 |     13.2 |     19.9 |        33.8 |     74.2 |     0 |
| SRv6 H.Encaps.Red (3 SIDs)        |        64 | 25.38 |   39.4 |   13.0 |      9.7 |     14.4 |        28.9 |     56.9 |     0 |
| SRv6 H.Encaps.Red (3 SIDs)        |      1200 | 19.92 |   50.2 |  191.2 |     12.4 |     18.8 |        40.9 |     59.4 |     0 |
| SRv6 H.Encaps.Red (3 SIDs)        |      1500 | 19.22 |   52.0 |  230.6 |     13.1 |     17.4 |        36.0 |     59.8 |     0 |
| SRv6 H.Encaps (6 SIDs, slow path) |        64 | 24.54 |   40.8 |   12.6 |     10.1 |     15.3 |        33.5 |     65.7 |     0 |
| SRv6 H.Encaps (6 SIDs, slow path) |      1200 | 15.37 |   65.1 |  147.6 |     16.1 |     25.4 |        43.4 |     96.6 |     0 |
| SRv6 H.Encaps (6 SIDs, slow path) |      1500 | 13.98 |   71.5 |  167.8 |     17.8 |     27.7 |        48.0 |     71.0 |     0 |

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
