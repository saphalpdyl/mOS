/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

/*
 * Forwarding benchmark: pcap-replay-rx -> ... -> interface-tx@null0 (null backend).
 * Usage: bench_fwd [pcap|-] [seconds] [delay]
 *   pcap   path, or - (or nothing) for the one embedded at build time
 *   delay  seconds to spin before starting, e.g. to pin a VM's vCPU thread first
 * Use a Release build and pin it: taskset -c 2 ./bench_fwd
 *
 * Also times every run_once (one full frame through the graph) with the TSC and
 * prints its latency percentiles: the tail (p99.9, max) shows the OS interrupting us.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "mos/config.h"
#include "mos/lib/core/buffer_pool.h"
#include "mos/lib/graph/worker.h"
#include "mos/net/endian.h"
#include "mos/net/fib/lko.h"

#include "mos/net/srv6/seg6.h"

#define BATCH 1024 /* run_once calls between clock reads */
#define MAX_SAMPLES (1u << 22) /* ~25 s of frames at ~40 Mpps */
#define SPIKE_FACTOR 10	       /* a frame this many times p50 counts as a spike */

/* Builtins, not <x86intrin.h>: Unikraft builds with -nostdinc */
static inline uint64_t tsc(void)
{
	__builtin_ia32_lfence(); /* don't let earlier work drift past the read */
	return __builtin_ia32_rdtsc();
}

static int cmp_u32(const void *a, const void *b)
{
	uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
	return (x > y) - (x < y);
}

/* Value at percentile q (0..100) of sorted v */
static uint32_t pct(const uint32_t *v, uint32_t n, double q)
{
	uint32_t i = (uint32_t)(q / 100.0 * (double)(n - 1) + 0.5);
	return v[i];
}

/* Sorts cyc in place */
static void print_latency(uint32_t *cyc, uint32_t n, double ns_per_cycle, uint32_t frame_pkts)
{
	if (n == 0)
		return;

	qsort(cyc, n, sizeof(*cyc), cmp_u32);

	static const double qs[] = {0, 50, 90, 99, 99.9, 99.99, 100};
	static const char *names[] = {"min", "p50", "p90", "p99", "p99.9", "p99.99", "max"};
	uint32_t n_q = sizeof(qs) / sizeof(qs[0]);

	printf("\nper-frame latency (%u samples, %u pkts/frame, TSC %.2f GHz)\n", n, frame_pkts,
	       1.0 / ns_per_cycle);
	for (uint32_t i = 0; i < n_q; i++)
		printf("%10s", names[i]);
	printf("\n");
	for (uint32_t i = 0; i < n_q; i++)
		printf("%8.0fns", (double)pct(cyc, n, qs[i]) * ns_per_cycle);
	printf("\n");

	uint32_t p50 = pct(cyc, n, 50);
	uint32_t spikes = 0;
	for (uint32_t i = 0; i < n; i++)
		spikes += cyc[i] > (uint64_t)p50 * SPIKE_FACTOR;
	printf("spikes (> %dx p50): %u (%.4f%%), worst %.1fx p50\n", SPIKE_FACTOR, spikes,
	       100.0 * spikes / n, (double)cyc[n - 1] / p50);
}

static double now_s(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

int main(int argc, char **argv)
{
	/* NULL = embedded */
	const char *pcap = argc > 1 && strcmp(argv[1], "-") != 0 ? argv[1] : NULL;
	double seconds = argc > 2 ? atof(argv[2]) : 5.0;
	double delay = argc > 3 ? atof(argv[3]) : 0.0;

#ifndef NDEBUG
	fprintf(stderr, "warning: debug build; numbers are meaningless. Use Release.\n");
#endif

	/* 2001:db8::/32 -> lko 1 -> adj 1 -> null0, plus the SRv6 SIDs below */
	static struct mos_config config;
	mos_config_init(&config);
	config.interfaces[0] = (struct mlib_interface_config){
		.name = "null0",
		.type = MNET_INTERFACE_TYPE_PORT,
		.ifindex = 0,
		.mtu = 1500,
		.mac = {0x02, 0x00, 0x00, 0x00, 0x00, 0x02},
		.backend = "null",
	};
	config.n_interfaces = 1;

	/*
	 * SRv6 SIDs, all ending at null0 (pcap picks which one runs):
	 *   fc00:1::1 End.X -> adj 1
	 *   fc00:1::2 End, next segment fc00:2::1 via fc00:2::/32
	 *   fc00:1::3 End.DT6 -> table 1, inner 2001:db8:1::2 via 2001:db8:1::/48
	 * Encap policies, outer DA fc00:2::1 via fc00:2::/32:
	 *   2001:db8:2::/48 H.Encaps 3 SIDs
	 *   2001:db8:3::/48 H.Encaps.Red 3 SIDs
	 *   2001:db8:4::/48 H.Encaps 6 SIDs (exceeds headroom: slow path)
	 */
	struct mnet_fib_lko_config_static lkos[] = {
		{.index = 1, .next_type = MNET_FIB_LKO_ADJ},
		{.index = 1, .next_type = MNET_FIB_LKO_LOCALSID},
		{.index = 2, .next_type = MNET_FIB_LKO_LOCALSID},
		{.index = 3, .next_type = MNET_FIB_LKO_LOCALSID_DECAP},
		{.index = 1, .next_type = MNET_FIB_LKO_SR_POLICY},
		{.index = 2, .next_type = MNET_FIB_LKO_SR_POLICY},
		{.index = 3, .next_type = MNET_FIB_LKO_SR_POLICY},
	};
	struct mnet_fib_seg6_config_static seg6[] = {
		{.behavior = MNET_SEG6_LOCAL_END_X, .adj_index = 1},
		{.behavior = MNET_SEG6_LOCAL_END},
		{.behavior = MNET_SEG6_LOCAL_END_DT6, .vrf_index = 1},
	};
#define SID(a, b) {0xfc, 0x00, 0x00, (a), 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, (b)}
	static mnet_ip6_t sids3[] = {SID(2, 1), SID(3, 1), SID(4, 1)};
	static mnet_ip6_t sids6[] = {SID(2, 1), SID(2, 2), SID(2, 3), SID(2, 4), SID(2, 5), SID(2, 6)};
#undef SID
#define ENCAP_SA {0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff}
	struct mnet_fib_seg6_encap_config_static encaps[] = {
		{.behavior = MNET_SEG6_ENCAPS_H, .encap_sa = ENCAP_SA, .sids = sids3, .n_sids = 3},
		{.behavior = MNET_SEG6_ENCAPS_H_RED, .encap_sa = ENCAP_SA, .sids = sids3, .n_sids = 3},
		{.behavior = MNET_SEG6_ENCAPS_H, .encap_sa = ENCAP_SA, .sids = sids6, .n_sids = 6},
	};
#undef ENCAP_SA
	struct mnet_fib_adj_config_static adjs[] = {
		{.lko_index = 1,
		 .ether_type = mos_htons(0x86DD),
		 .tx_if = 0,
		 .is_static_da = 1,
		 .far_da = {0x02, 0x00, 0x00, 0x00, 0x00, 0x01}},
	};
	struct mnet_fib_route_config_static routes[] = {
		{.ip6 = {0x20, 0x01, 0x0d, 0xb8}, .prefix_length = 32, .lko_index = 1},
		{.ip6 = {0xfc, 0x00, 0x00, 0x01, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x01},
		 .prefix_length = 128,
		 .lko_index = 2},
		{.ip6 = {0xfc, 0x00, 0x00, 0x01, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x02},
		 .prefix_length = 128,
		 .lko_index = 3},
		{.ip6 = {0xfc, 0x00, 0x00, 0x01, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x03},
		 .prefix_length = 128,
		 .lko_index = 4},
		{.ip6 = {0xfc, 0x00, 0x00, 0x02}, .prefix_length = 32, .lko_index = 1},
		{.ip6 = {0x20, 0x01, 0x0d, 0xb8, 0x00, 0x01},
		 .prefix_length = 48,
		 .fib_index = 1,
		 .lko_index = 1},
		{.ip6 = {0x20, 0x01, 0x0d, 0xb8, 0x00, 0x02}, .prefix_length = 48, .lko_index = 5},
		{.ip6 = {0x20, 0x01, 0x0d, 0xb8, 0x00, 0x03}, .prefix_length = 48, .lko_index = 6},
		{.ip6 = {0x20, 0x01, 0x0d, 0xb8, 0x00, 0x04}, .prefix_length = 48, .lko_index = 7},
	};
	config.static_lkos = lkos;
	config.n_static_lkos = 7;
	config.static_adjs = adjs;
	config.n_static_adjs = 1;
	config.static_routes = routes;
	config.n_static_routes = 9;
	config.static_seg6_routes = seg6;
	config.n_static_seg6_routes = 3;
	config.static_seg6_encap_routes = encaps;
	config.n_static_seg6_encap_routes = 3;
	config.pcap_rx.pcap_file_path = pcap;
	config.pcap_rx.ifindex = 0;

	static struct mlib_pool pool;
	static struct mlib_worker worker;
	if (mlib_pool_init(&pool, MLIB_POOL_N) != 0 ||
	    mlib_worker_init(&worker, &pool, &config) != 0) {
		fprintf(stderr, "init failed\n");
		return 1;
	}

	/* Busy wait, not sleep: no scheduler needed in the unikernel */
	if (delay > 0) {
		printf("waiting %.1f s before starting\n", delay);
		fflush(stdout);
		for (double t = now_s(); now_s() - t < delay;)
			;
	}

	/* Warm caches and the branch predictor */
	for (int i = 0; i < BATCH; i++)
		mlib_worker_run_once(&worker);

	uint64_t start_pkts[MLIB_WORKER_MAX_RTES], start_calls[MLIB_WORKER_MAX_RTES];
	for (uint32_t i = 0; i < worker.n_rtes; i++) {
		start_pkts[i] = worker.rtes[i].counter_packets;
		start_calls[i] = worker.rtes[i].counter_calls;
	}

	uint32_t *lat = malloc(MAX_SAMPLES * sizeof(*lat));
	if (!lat) {
		fprintf(stderr, "no memory for latency samples\n");
		return 1;
	}
	uint32_t n_lat = 0;

	double t0 = now_s(), t1;
	uint64_t c0 = tsc();
	do {
		for (int i = 0; i < BATCH; i++) {
			uint64_t a = tsc();
			mlib_worker_run_once(&worker);
			uint64_t d = tsc() - a;
			if (n_lat < MAX_SAMPLES)
				lat[n_lat++] = d > UINT32_MAX ? UINT32_MAX : (uint32_t)d;
		}
		t1 = now_s();
	} while (t1 - t0 < seconds);
	uint64_t c1 = tsc();

	double elapsed = t1 - t0;
	/* TSC rate measured against the wall clock over the same run */
	double ns_per_cycle = elapsed * 1e9 / (double)(c1 - c0);
	uint64_t rx = 0, drops = 0;
	printf("%-22s %14s %12s %10s\n", "node", "packets", "calls", "pkts/call");
	for (uint32_t i = 0; i < worker.n_rtes; i++) {
		const struct mlib_rte *rte = &worker.rtes[i];
		uint64_t p = rte->counter_packets - start_pkts[i];
		uint64_t c = rte->counter_calls - start_calls[i];
		if (strcmp(rte->name, "pcap-replay-rx") == 0)
			rx = p;
		else if (strcmp(rte->name, "drop") == 0)
			drops = p;
		printf("%-22s %14llu %12llu %10.1f\n", rte->name, (unsigned long long)p,
		       (unsigned long long)c, c ? (double)p / (double)c : 0.0);
	}

	printf("\n%s: %.2f s, %llu packets\n", pcap ? pcap : "embedded pcap", elapsed,
	       (unsigned long long)rx);
	printf("%.2f Mpps, %.1f ns/packet\n", (double)rx / elapsed / 1e6,
	       elapsed * 1e9 / (double)rx);

	print_latency(lat, n_lat, ns_per_cycle, MLIB_FRAME_MAX_SIZE);

	/* One line for scripts/benchmark.sh: Mpps ns/pkt, frame p50 p99 p99.99 max in us, drops */
	if (n_lat) {
		double us = ns_per_cycle / 1e3;
		printf("RESULT %.2f %.1f %.1f %.1f %.1f %.1f %llu\n", (double)rx / elapsed / 1e6,
		       elapsed * 1e9 / (double)rx, pct(lat, n_lat, 50) * us, pct(lat, n_lat, 99) * us,
		       pct(lat, n_lat, 99.99) * us, lat[n_lat - 1] * us, (unsigned long long)drops);
	}
	free(lat);

	mlib_worker_free(&worker);
	mlib_pool_destroy(&pool);
	return 0;
}
