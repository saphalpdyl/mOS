/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

/*
 * Forwarding benchmark: pcap-replay-rx -> ... -> interface-tx@null0 (null backend).
 * Usage: bench_fwd [pcap|-] [seconds] [delay] [routes]
 *   pcap   path, or - (or nothing) for the one embedded at build time
 *   delay  seconds to spin before starting, e.g. to pin a VM's vCPU thread first
 *   routes route file from tools/fibgen; replaces the built-in routes, SIDs and policies
 * Use a Release build and pin it: taskset -c 2 ./bench_fwd
 *
 * Also times every run_once (one full frame through the graph) with the TSC and
 * prints its latency percentiles: the tail (p99.9, max) shows the OS interrupting us.
 */

#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "mos/config.h"
#include "mos/mapi/mapi.h"
#include "mos/mctrl/lifecycle.h"
#include "mos/mlib/core/buffer_pool.h"
#include "mos/mlib/graph/worker.h"
#include "mos/mnet/crypto/ipsec.h"
#include "mos/mnet/endian.h"
#include "mos/mnet/fib/lko.h"
#include "mos/mnet/interface.h"
#include "mos/mnet/mnet.h"
#include "mos/mnet/srv6/seg6.h"

#define BATCH	     1024	/* run_once calls between clock reads */
#define MAX_SAMPLES  (1u << 22) /* ~25 s of frames at ~40 Mpps */
#define SPIKE_FACTOR 10		/* a frame this many times p50 counts as a spike */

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

/*
 * ESP: tun1 (ifindex 1) is protected by SA 257 (slot 1, in) and SA 258 (slot 2, out), key/salt
 * from draft-mcgrew-gcm-test-01 (same as tools/pcapgen ESP_KEY/ESP_SALT). Static config has no
 * tunnel fields yet, so the outer header and bindings are written after init, as mctrl's
 * iface set --src/--dst and protect would
 */
#define ESP_TUN	    1
#define ESP_SA_IN  1
#define ESP_SA_OUT 2

static void esp_bind(void **modules)
{
	struct mnet_interface *tun = mnet_interface_table_get(modules[MNET_WM_IFACE_TABLE], ESP_TUN);
	struct mnet_ipsec_sad_k_table *k_table = modules[MNET_WM_IPSEC_SAD_K_TABLE];
	struct mnet_ipsec_sad_k_entry *in = mnet_ipsec_sad_k_table_get(k_table, ESP_SA_IN);
	struct mnet_ipsec_sad_k_entry *out = mnet_ipsec_sad_k_table_get(k_table, ESP_SA_OUT);
	if (!tun || !in || !out)
		return;

	/* 2001:db8::ff -> 2001:db8:b::1, which the /32 sends to null0 */
	static const mnet_ip6_t src = {0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff};
	static const mnet_ip6_t dst = {0x20, 0x01, 0x0d, 0xb8, 0, 0x0b, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x01};
	struct mnet_ip6_header *h = &tun->precomputed_ip6_tun_hdr;
	memset(h, 0, sizeof(*h));
	h->labels = mos_htonl(6u << 28);
	h->next_hdr = MNET_IP_PROTO_ESP;
	h->hop_limit = 64;
	memcpy(h->sa, src, sizeof(src));
	memcpy(h->da, dst, sizeof(dst));

	tun->outbound_SA_slot = ESP_SA_OUT;
	tun->inbound_SA_slots[0] = ESP_SA_IN;
	in->tun_ifindex = out->tun_ifindex = ESP_TUN;
	in->is_bound = out->is_bound = 1;
}

/* Route file tables; owned until exit */
struct fib_file {
	struct mnet_fib_lko_config_static *lkos;
	struct mnet_fib_adj_config_static *adjs;
	struct mnet_fib_route_config_static *routes;
	uint32_t n_adjs, n_routes;
};

static void free_fib_file(struct fib_file *ff)
{
	free(ff->lkos);
	free(ff->adjs);
	free(ff->routes);
}

/* Format in tools/fibgen/gen.py. Returns 0 or -1 */
static int load_fib_file(const char *path, struct fib_file *ff)
{
	FILE *f = fopen(path, "r");
	if (!f) {
		fprintf(stderr, "cannot open %s\n", path);
		return -1;
	}

	uint32_t cap = 0;
	char line[128];
	int res = 0;
	for (uint32_t ln = 1; fgets(line, sizeof(line), f); ln++) {
		uint64_t hi, lo;
		unsigned plen, lko;
		if (line[0] == '#' || line[0] == '\n')
			continue;

		if (sscanf(line, "adjs %" SCNu32, &ff->n_adjs) == 1) {
			uint32_t n_lkos = ff->n_adjs + 1; /* + the End localsid */
			ff->lkos = calloc(n_lkos, sizeof(*ff->lkos));
			ff->adjs = calloc(ff->n_adjs, sizeof(*ff->adjs));
			if (!ff->lkos || !ff->adjs) {
				res = -1;
				break;
			}
			for (uint32_t i = 0; i < ff->n_adjs; i++) {
				ff->lkos[i] = (struct mnet_fib_lko_config_static){
					.index = i + 1, .next_type = MNET_FIB_LKO_ADJ};
				ff->adjs[i] = (struct mnet_fib_adj_config_static){
					.lko_index = i + 1,
					.ether_type = 0x86DD,
					.tx_if = 0,
					.is_static_da = 1,
					.far_da = {0x02, 0x00, 0x00, 0x00, 0x00, 0x01},
				};
			}
			ff->lkos[ff->n_adjs] = (struct mnet_fib_lko_config_static){
				.index = 1, .next_type = MNET_FIB_LKO_LOCALSID};
			continue;
		}

		if (sscanf(line, "r %16" SCNx64 "%16" SCNx64 " %u %u", &hi, &lo, &plen, &lko) !=
			    4 ||
		    plen > 128) {
			fprintf(stderr, "%s:%" PRIu32 ": bad line\n", path, ln);
			res = -1;
			break;
		}

		if (ff->n_routes == cap) {
			cap = cap ? cap * 2 : 1024;
			void *nr = realloc(ff->routes, cap * sizeof(*ff->routes));
			if (!nr) {
				res = -1;
				break;
			}
			ff->routes = nr;
		}

		struct mnet_fib_route_config_static *r = &ff->routes[ff->n_routes++];
		*r = (struct mnet_fib_route_config_static){.prefix_length = (uint8_t)plen,
							   .lko_index = lko};
		for (int b = 0; b < 8; b++) {
			r->ip6[b] = (uint8_t)(hi >> (56 - 8 * b));
			r->ip6[8 + b] = (uint8_t)(lo >> (56 - 8 * b));
		}
	}
	fclose(f);

	if (res == 0 && !ff->lkos) {
		fprintf(stderr, "%s: missing 'adjs' line\n", path);
		res = -1;
	}
	return res;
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
	const char *fib_path = argc > 4 ? argv[4] : NULL;

#ifndef NDEBUG
	fprintf(stderr, "warning: debug build; numbers are meaningless. Use Release.\n");
#endif

	/* 2001:db8::/32 -> lko 1 -> adj 1 -> null0, plus the SRv6 SIDs below */
	static struct mos_config config;
	mos_config_init(&config);
	config.interfaces[0] = (struct mnet_interface_config){
		.name = "null0",
		.type = MNET_INTERFACE_TYPE_PORT,
		.ifindex = 0,
		.mtu = 1500,
		.mac = {0x02, 0x00, 0x00, 0x00, 0x00, 0x02},
		.backend = "null",
	};
	config.interfaces[1] = (struct mnet_interface_config){
		.name = "tun1",
		.type = MNET_INTERFACE_TYPE_TUN,
		.ifindex = ESP_TUN,
		.mtu = 1500,
	};
	config.n_interfaces = 2;

	/*
	 * SRv6 SIDs, all ending at null0 (pcap picks which one runs):
	 *   fc00:1::1 End.X -> adj 1
	 *   fc00:1::2 End, next segment fc00:2::1 via fc00:2::/32
	 *   fc00:1::3 End.DT6 -> table 1, inner 2001:db8:1::2 via 2001:db8:1::/48
	 * Encap policies, outer DA fc00:2::1 via fc00:2::/32:
	 *   2001:db8:2::/48 H.Encaps 3 SIDs
	 *   2001:db8:3::/48 H.Encaps.Red 3 SIDs
	 *   2001:db8:4::/48 H.Encaps 6 SIDs (exceeds headroom: slow path)
	 * ESP (see esp_bind):
	 *   2001:db8::ff/128 LOCAL: ESP in, decrypted, inner 2001:db8::2 via the /32
	 *   2001:db8:5::/48 -> tun1: encrypted, outer to 2001:db8:b::1 via the /32
	 */
	struct mnet_fib_lko_config_static lkos[] = {
		{.index = 1, .next_type = MNET_FIB_LKO_ADJ},
		{.index = 1, .next_type = MNET_FIB_LKO_LOCALSID},
		{.index = 2, .next_type = MNET_FIB_LKO_LOCALSID},
		{.index = 3, .next_type = MNET_FIB_LKO_LOCALSID_DECAP},
		{.index = 1, .next_type = MNET_FIB_LKO_SR_POLICY},
		{.index = 2, .next_type = MNET_FIB_LKO_SR_POLICY},
		{.index = 3, .next_type = MNET_FIB_LKO_SR_POLICY},
		{.index = 0, .next_type = MNET_FIB_LKO_LOCAL},
		{.index = ESP_TUN, .next_type = MNET_FIB_LKO_TUN},
	};
	struct mnet_fib_seg6_config_static seg6[] = {
		{.behavior = MNET_SEG6_LOCAL_END_X, .adj_index = 1},
		{.behavior = MNET_SEG6_LOCAL_END},
		{.behavior = MNET_SEG6_LOCAL_END_DT6, .vrf_index = 1},
	};
#define SID(a, b)                                                           \
	{                                                                   \
		0xfc, 0x00, 0x00, (a), 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, (b) \
	}
	static mnet_ip6_t sids3[] = {SID(2, 1), SID(3, 1), SID(4, 1)};
	static mnet_ip6_t sids6[] = {SID(2, 1), SID(2, 2), SID(2, 3),
				     SID(2, 4), SID(2, 5), SID(2, 6)};
#undef SID
#define ENCAP_SA {0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff}
	struct mnet_fib_seg6_encap_config_static encaps[] = {
		{.behavior = MNET_SEG6_ENCAPS_H, .encap_sa = ENCAP_SA, .sids = sids3, .n_sids = 3},
		{.behavior = MNET_SEG6_ENCAPS_H_RED,
		 .encap_sa = ENCAP_SA,
		 .sids = sids3,
		 .n_sids = 3},
		{.behavior = MNET_SEG6_ENCAPS_H, .encap_sa = ENCAP_SA, .sids = sids6, .n_sids = 6},
	};
#undef ENCAP_SA
	struct mnet_fib_adj_config_static adjs[] = {
		{.lko_index = 1,
		 .ether_type = 0x86DD,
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
		{.ip6 = {0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff},
		 .prefix_length = 128,
		 .lko_index = 8},
		{.ip6 = {0x20, 0x01, 0x0d, 0xb8, 0x00, 0x05}, .prefix_length = 48, .lko_index = 9},
	};
	/* Static SAs are inbound-shaped (SPI = BASE + slot); esp_bind uses slot 2 to send */
#define ESP_KEY                                                                         \
	{0xfe, 0xff, 0xe9, 0x92, 0x86, 0x65, 0x73, 0x1c, 0x6d, 0x6a, 0x8f, 0x94, 0x67, 0x30, \
	 0x83, 0x08}
	static struct mnet_ipsec_sad_config_static sas[] = {
		{.spi = MNET_IPSEC_SA_SPI_BASE + ESP_SA_IN,
		 .key = ESP_KEY,
		 .salt = {0xca, 0xfe, 0xba, 0xbe}},
		{.spi = MNET_IPSEC_SA_SPI_BASE + ESP_SA_OUT,
		 .key = ESP_KEY,
		 .salt = {0xca, 0xfe, 0xba, 0xbe}},
	};
#undef ESP_KEY
	config.static_lkos = lkos;
	config.n_static_lkos = 9;
	config.static_adjs = adjs;
	config.n_static_adjs = 1;
	config.static_routes = routes;
	config.n_static_routes = 11;
	config.static_ipsec_sas = sas;
	config.n_static_ipsec_sas = 2;
	config.static_seg6_routes = seg6;
	config.n_static_seg6_routes = 3;
	config.static_seg6_encap_routes = encaps;
	config.n_static_seg6_encap_routes = 3;

	/* Large FIB: tools/fibgen routes + one End localsid, nothing else */
	static struct fib_file ff;
	static struct mnet_fib_seg6_config_static fib_seg6[] = {{.behavior = MNET_SEG6_LOCAL_END}};
	if (fib_path) {
		if (load_fib_file(fib_path, &ff) != 0) {
			free_fib_file(&ff);
			return 1;
		}
		config.static_lkos = ff.lkos;
		config.n_static_lkos = ff.n_adjs + 1;
		config.static_adjs = ff.adjs;
		config.n_static_adjs = ff.n_adjs;
		config.static_routes = ff.routes;
		config.n_static_routes = ff.n_routes;
		config.static_seg6_routes = fib_seg6;
		config.n_static_seg6_routes = 1;
		config.static_seg6_encap_routes = NULL;
		config.n_static_seg6_encap_routes = 0;
		printf("%s: %" PRIu32 " routes\n", fib_path, ff.n_routes);
	}

	config.pcap_rx.pcap_file_path = pcap;
	config.pcap_rx.ifindex = 0;

	static struct mlib_pool pool;
	static struct mlib_frame_pool frame_pool;
	static struct mlib_worker worker;
	static struct mctrl_instance mctrl;
	static struct mlib_worker_global_data global_data = { .n_workers = 1 };
	if (mlib_pool_init(&pool, MLIB_POOL_N) != 0 ||
	    mlib_frame_pool_init(&frame_pool, MLIB_FRAME_POOL_N) != 0 ||
	    mctrl_lifecycle_init(&mctrl) != 0 ||
	    /* Interfaces exist before the worker, which only opens its own keys */
	    mnet_interface_global_open_all(mctrl.glts_store.modules, config.interfaces,
					   config.n_interfaces) != 0 ||
	    /* Tables once, before the worker, like main.c */
	    mapi_apply_static_config(mctrl.glts_store.modules, &config) != 0 ||
	    mlib_worker_init(&worker, &pool, &config, &frame_pool, mctrl.glts_store.modules,
			     &global_data, 0) != 0) {
		fprintf(stderr, "init failed\n");
		return 1;
	}
	esp_bind(mctrl.glts_store.modules);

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
		       elapsed * 1e9 / (double)rx, pct(lat, n_lat, 50) * us,
		       pct(lat, n_lat, 99) * us, pct(lat, n_lat, 99.99) * us, lat[n_lat - 1] * us,
		       (unsigned long long)drops);
	}
	free(lat);

	mlib_worker_free(&worker);
	mctrl_lifecycle_deinit(&mctrl);
	mlib_pool_destroy(&pool);
	free_fib_file(&ff);
	return 0;
}
