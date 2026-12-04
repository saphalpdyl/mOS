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

**AMD Ryzen 9 7950X 16-Core Processor**, pinned to CPU 2, 3 s per run, commit `383de52`, 2026-12-04

| Traffic                           | Frame (B) |  Mpps | ns/pkt | Gbit/s | p50 (µs) | p99 (µs) | p99.99 (µs) | max (µs) | Drops |
|-----------------------------------|----------:|------:|-------:|-------:|---------:|---------:|------------:|---------:|------:|
| IPv6 forward                      |        64 | 38.73 |   25.8 |   19.8 |      6.5 |      9.3 |        21.8 |     50.8 |     0 |
| IPv6 forward                      |      1200 | 27.25 |   36.7 |  261.6 |      9.3 |     12.0 |        24.8 |     58.8 |     0 |
| IPv6 forward                      |      1500 | 24.97 |   40.0 |  299.6 |     10.1 |     14.3 |        28.3 |    185.3 |     0 |
| SRv6 End.X                        |       160 | 36.78 |   27.2 |   47.1 |      6.9 |      9.3 |        21.0 |     48.9 |     0 |
| SRv6 End.X                        |      1200 | 27.38 |   36.5 |  262.8 |      9.3 |     11.9 |        24.8 |     54.3 |     0 |
| SRv6 End.X                        |      1500 | 25.04 |   39.9 |  300.5 |     10.1 |     12.6 |        25.4 |     68.8 |     0 |
| SRv6 End                          |       160 | 27.43 |   36.5 |   35.1 |      9.3 |     11.8 |        24.0 |     49.7 |     0 |
| SRv6 End                          |      1200 | 21.18 |   47.2 |  203.3 |     11.9 |     16.3 |        27.6 |     53.9 |     0 |
| SRv6 End                          |      1500 | 20.48 |   48.8 |  245.8 |     12.4 |     15.3 |        28.3 |     60.4 |     0 |
| SRv6 End.DT6                      |       160 | 28.81 |   34.7 |   36.9 |      8.8 |     11.3 |        24.4 |     57.9 |     0 |
| SRv6 End.DT6                      |      1200 | 22.46 |   44.5 |  215.6 |     11.3 |     15.3 |        28.9 |     67.9 |     0 |
| SRv6 End.DT6                      |      1500 | 21.46 |   46.6 |  257.5 |     11.8 |     15.0 |        30.5 |     49.6 |     0 |
| SRv6 H.Encaps (3 SIDs)            |        64 | 26.06 |   38.4 |   13.3 |      9.8 |     12.3 |        26.4 |     67.1 |     0 |
| SRv6 H.Encaps (3 SIDs)            |      1200 | 19.89 |   50.3 |  190.9 |     12.7 |     17.0 |        30.0 |     65.0 |     0 |
| SRv6 H.Encaps (3 SIDs)            |      1500 | 18.92 |   52.9 |  227.0 |     13.4 |     16.7 |        32.3 |     64.7 |     0 |
| SRv6 H.Encaps.Red (3 SIDs)        |        64 | 25.60 |   39.1 |   13.1 |      9.9 |     12.4 |        25.9 |     53.7 |     0 |
| SRv6 H.Encaps.Red (3 SIDs)        |      1200 | 20.10 |   49.8 |  193.0 |     12.6 |     15.5 |        29.4 |     63.8 |     0 |
| SRv6 H.Encaps.Red (3 SIDs)        |      1500 | 19.08 |   52.4 |  229.0 |     13.3 |     16.7 |        35.5 |     56.1 |     0 |
| SRv6 H.Encaps (6 SIDs, slow path) |        64 | 24.64 |   40.6 |   12.6 |     10.3 |     13.5 |        25.8 |     46.0 |     0 |
| SRv6 H.Encaps (6 SIDs, slow path) |      1200 | 14.81 |   67.5 |  142.2 |     17.1 |     20.9 |        37.5 |     65.8 |     0 |
| SRv6 H.Encaps (6 SIDs, slow path) |      1500 | 14.02 |   71.3 |  168.2 |     18.0 |     24.3 |        39.3 |     69.6 |     0 |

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
