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

## Architecture
Ideally, mOS runs in a separate machine and punts complex control-plane packets (routing protocols like BGP, ISIS, OSPF etc.) through the CPU port. The punt architecture is identical to C-core punting. This allows for connecting multiple mOS instances to single Linux box to make them act like one cohesive system.

Nonetheless, for resource-constrained or single-machine scenarios, mOS in QEMU with VFIO-passthrough should provide decent performance given that control plane packets are usually fine with TAP overhead. Hence, this architecture should allow for the best of both worlds.

*Certain elements have been left out for brevity.*

![Architecture](/docs/images/mos-architecture.svg)

## Status

Done/In-progress:

- ~14.3 Mpps per core on 82599: ~98% of 10G line rate with 66 B frames (~7.6 Gbit/s L2). *Previous target was 10 Mpps
  per core. Blew past it lol*
- Graph processing and foundational nodes (ethernet-input, ip6-lookup, ip6-rewrite, drop, interface-tx, interface-rx,
  icmp-create)
- RCU with tiered concurrent update semantics: `ATOMIC`, `DOUBLE_BUFFER`, `BARRIER` & `NO SEMANTICS`.
- Unikraft build
- `End.X`, `End`, `End.DT6`, `H.Encaps`, `H.Encaps.Red` and IPv6 forwarding supported.
- Benchmarked on a custom 82599 poll-mode driver `moxy` on 10GbE Intel X520-DA2
- Containerlab support and Go client to allow for Maeto port
- ICMPv6 errors and Echo Request/Reply and `ping`
- Neighbor Discovery (NS/NA)
- Single-threaded event loop in control core for scheduled events (NUDs, Unsolicited RAs etc.)

Not yet:

- Extensive SRv6 support: `End.DX2/6` with **USD**, **PSP**, **USP**, and **NEXT-C-SID**.

## Graph

What the current node graph looks like. The unikernel (with `moxy` + `X520-DA2`) has no filesystem, so the graph cannot
be dumped. The graph below represents one of the test runs. Everything is the same except rx/tx interfaces would be
`interface-rx@moxy0` (for example) in the unikernel run.

![Current graph layout](out/mos_graph.svg)

## Benchmark

Benchmark runs will be updated here. *Benchmarking code is AI-assissted and extensively verified.*

### Hardware benchmark

> *~14.3 Mpps per core: ~7.6 Gbit/s @ 66 B, ~172 Gbit/s @ 1500 B (**theoretical**, if NIC/PCIe weren't the
> limit). Recently, it has been consistently hitting 14.51-14.53 Mpps (0 misses) which is about 99.9% line rate. I will
> benchmark it officially before declaring it as a performance baseline.*

**FLOW**: TRex → Intel X520-DA2 (82599, PCIe 5GT/s x8) → `moxy` → mOS on Unikraft (QEMU/KVM, VFIO, 1 pinned vCPU) →
TRex.

281K IPv6 routes and 21K SRv6 End SIDs installed, uniform random destinations.

**AMD Ryzen 9 7950X 16-Core Processor**, 1 core, commit `ab96e3d`

| Traffic                        | Packet size (B, wire) | Line rate (Mpps) | Offered (Mpps) | Forwarded (Mpps) | % of line rate | Loss at line rate |
|--------------------------------|----------------------:|-----------------:|---------------:|-----------------:|---------------:|------------------:|
| IPv6 forward                   |                    66 |            14.53 |          14.53 |            ~14.3 |           ~98% |               ~1% |
| Mixed: 90% IPv6 / 10% SRv6 End |          66 / 108(SR) |            13.86 |          13.86 |            ~12.5 |           ~90% |               ~8% |

### Comparison against other software forwaders

| Forwarder          | Traffic                   | Forwarded (Mpps) | Line Rate % |
|--------------------|---------------------------|------------------|-------------|
| mOS(VM, hugepages) | DFZ                       | **~14.3**        | ~98-99%     |
| VPP 26.10          | DFZ                       | 10.10            | 69.5%       |
| VPP 26.10*         | Single dst                | 14.11            | 97%         |
| DPDK l3fwd LPM     | DFZ                       | **~14.5**        | 99.75%      |
| mOS                | 90% Ipv6 / 10% SRv6 (DFZ) | ~12.5            | ~90%        |
| VPP 26.10*         | 90% Ipv6 / 10% SRv6 (DFZ) | 6.96             | ~50%        |

VPP: main heap on 2 MB hugepages, `x86_64_v4` (AVX-512) node variants, all plugins but DPDK disabled; config in
`bench/vpp/`.

\* Measured before the hugepage heap, which gave VPP +11% on DFZ at full speed (9.11 → 10.10 Mpps); expect these ~10%
higher.

## CPU capped run

l3fwd and mOS were near line rate for the CPU, so we capped the clock speed at 2.5 Ghz.

| Forwarder           | Traffic | Mpps                 | Cycles/pkt |
|---------------------|---------|----------------------|------------|
| DPDK l3fwd FIB      | DFZ     | >= 14.47 (line rate) | <= 173     |
| DPDK l3fwd LPM      | DFZ     | 11.9                 | ~210       | 
| mOS (VM, hugepages) | DFZ     | **7.8**              | 320        |
| VPP*                | DFZ     | 4.89                 | 510        |

Loss is from offering 100% of line rate; reasonable drop rate (<1%) around 95% of line rate. *We have been seeing
improvements. Recently, mOS has been forwarding 100% of traffic offerred at no loss.*

## Blogs

I write about these things at [blogs.saphal.me](https://blogs.saphal.me/tags/mos/). Bytes are where I explain the
architectures and decisions in a human-friendly way instead of dumping gazillion LOC in your face.

---
<p align="left">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/images/logo/mos-banner-grayscale-dark.svg">
    <source media="(prefers-color-scheme: light)" srcset="docs/images/logo/mos-banner-grayscale-light.svg">
    <img alt="mOS" src="docs/images/logo/mos-banner-grayscale-light.svg" width="56" align="absmiddle">
  </picture>
  &nbsp;by saphalpdyl
</p>
