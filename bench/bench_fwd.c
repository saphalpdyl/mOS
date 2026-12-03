/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

/*
 * Forwarding benchmark: pcap-replay-rx -> ... -> interface-tx@null0 (null backend).
 * Usage: bench_fwd [pcap] [seconds]
 * Use a Release build and pin it: taskset -c 2 ./bench_fwd
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "mos/config.h"
#include "mos/lib/core/buffer_pool.h"
#include "mos/lib/graph/worker.h"
#include "mos/net/endian.h"
#include "mos/net/fib/lko.h"

#ifndef BENCH_DEFAULT_PCAP
#define BENCH_DEFAULT_PCAP "ipv6_basic.pcap"
#endif

#define BATCH 1024 /* run_once calls between clock reads */

static double now_s(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

int main(int argc, char **argv)
{
	const char *pcap = argc > 1 ? argv[1] : BENCH_DEFAULT_PCAP;
	double seconds = argc > 2 ? atof(argv[2]) : 5.0;

#ifndef NDEBUG
	fprintf(stderr, "warning: debug build; numbers are meaningless. Use Release.\n");
#endif

	/* 2001:db8::/32 -> lko 1 -> adj 1 -> null0 */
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

	struct mnet_fib_lko_config_static lkos[] = {
		{.index = 1, .next_type = MNET_FIB_LKO_ADJ},
	};
	struct mnet_fib_adj_config_static adjs[] = {
		{.lko_index = 1,
		 .ether_type = mos_htons(0x86DD),
		 .tx_if = 0,
		 .is_static_da = 1,
		 .far_da = {0x02, 0x00, 0x00, 0x00, 0x00, 0x01}},
	};
	struct mnet_fib_route_config_static routes[] = {
		{.ip6 = {0x20, 0x01, 0x0d, 0xb8}, .prefix_length = 32, .lko_index = 1},
	};
	config.static_lkos = lkos;
	config.n_static_lkos = 1;
	config.static_adjs = adjs;
	config.n_static_adjs = 1;
	config.static_routes = routes;
	config.n_static_routes = 1;
	config.pcap_rx.pcap_file_path = pcap;
	config.pcap_rx.ifindex = 0;

	static struct mlib_pool pool;
	static struct mlib_worker worker;
	if (mlib_pool_init(&pool, MLIB_POOL_N) != 0 ||
	    mlib_worker_init(&worker, &pool, &config) != 0) {
		fprintf(stderr, "init failed\n");
		return 1;
	}

	/* Warm caches and the branch predictor */
	for (int i = 0; i < BATCH; i++)
		mlib_worker_run_once(&worker);

	uint64_t start_pkts[MLIB_WORKER_MAX_RTES], start_calls[MLIB_WORKER_MAX_RTES];
	for (uint32_t i = 0; i < worker.n_rtes; i++) {
		start_pkts[i] = worker.rtes[i].counter_packets;
		start_calls[i] = worker.rtes[i].counter_calls;
	}

	double t0 = now_s(), t1;
	do {
		for (int i = 0; i < BATCH; i++)
			mlib_worker_run_once(&worker);
		t1 = now_s();
	} while (t1 - t0 < seconds);

	double elapsed = t1 - t0;
	uint64_t rx = 0;
	printf("%-22s %14s %12s %10s\n", "node", "packets", "calls", "pkts/call");
	for (uint32_t i = 0; i < worker.n_rtes; i++) {
		const struct mlib_rte *rte = &worker.rtes[i];
		uint64_t p = rte->counter_packets - start_pkts[i];
		uint64_t c = rte->counter_calls - start_calls[i];
		if (strcmp(rte->name, "pcap-replay-rx") == 0)
			rx = p;
		printf("%-22s %14llu %12llu %10.1f\n", rte->name, (unsigned long long)p,
		       (unsigned long long)c, c ? (double)p / (double)c : 0.0);
	}

	printf("\n%s: %.2f s, %llu packets\n", pcap, elapsed, (unsigned long long)rx);
	printf("%.2f Mpps, %.1f ns/packet\n", (double)rx / elapsed / 1e6,
	       elapsed * 1e9 / (double)rx);

	mlib_worker_free(&worker);
	mlib_pool_destroy(&pool);
	return 0;
}
