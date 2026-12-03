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

**AMD Ryzen 9 7950X 16-Core Processor**, pinned to CPU 2, 3 s per run, commit `decdb46`, 2026-12-03

| Traffic      | Frame (B) |  Mpps | ns/pkt | Gbit/s | p50 (µs) | p99 (µs) | p99.99 (µs) | max (µs) | Drops |
|--------------|----------:|------:|-------:|-------:|---------:|---------:|------------:|---------:|------:|
| IPv6 forward |        64 | 34.39 |   29.1 |   17.6 |      7.2 |      9.5 |        20.9 |     35.6 |     0 |
| IPv6 forward |      1200 | 25.54 |   39.1 |  245.2 |      9.9 |     13.0 |        25.7 |     59.4 |     0 |
| IPv6 forward |      1500 | 23.62 |   42.3 |  283.4 |     10.7 |     13.9 |        25.9 |     48.1 |     0 |
| SRv6 End.X   |       160 | 37.36 |   26.8 |   47.8 |      6.8 |      8.8 |        19.3 |     49.3 |     0 |
| SRv6 End.X   |      1200 | 26.39 |   37.9 |  253.3 |      9.6 |     12.5 |        26.7 |     51.5 |     0 |
| SRv6 End.X   |      1500 | 26.04 |   38.4 |  312.5 |      9.7 |     13.8 |        25.5 |     66.5 |     0 |
| SRv6 End     |       160 | 23.66 |   42.3 |   30.3 |     10.1 |     15.3 |        30.5 |     59.0 |     0 |
| SRv6 End     |      1200 | 20.59 |   48.6 |  197.7 |     12.2 |     17.3 |        34.5 |     55.7 |     0 |
| SRv6 End     |      1500 | 18.78 |   53.3 |  225.4 |     13.5 |     19.1 |        33.1 |     80.4 |     0 |
| SRv6 End.DT6 |       160 | 28.73 |   34.8 |   36.8 |      8.8 |     11.6 |        24.9 |     61.1 |     0 |
| SRv6 End.DT6 |      1200 | 19.45 |   51.4 |  186.7 |     13.0 |     15.9 |        32.9 |     63.7 |     0 |
| SRv6 End.DT6 |      1500 | 21.24 |   47.1 |  254.9 |     12.0 |     14.7 |        27.8 |     60.2 |     0 |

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
