/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

/*
 * Mock data for the unikernel end-to-end tests (tools/uktest). Same topology as
 * tests/test_pcap_common.h SETUP_CONFIG + the SRv6 test macros, so their pcaps are reused.
 * lko 1 -> adj 1 -> uk0 (02:..:01), lko 3 -> adj 2 -> uk1 (02:..:bb),
 * 2001:db8::/32 -> lko 1. lko 2 is the scenario's.
 */

#include "uktest/scenarios.h"

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mos/mlib/core/log.h"
#include "mos/mnet/endian.h"
#include "mos/mnet/fib/lko.h"
#include "mos/mnet/interface.h"
#include "mos/mnet/srv6/seg6.h"

static struct mos_config *cfg;

static struct mnet_fib_lko_config_static lkos[3];
static struct mnet_fib_adj_config_static adjs[2];
static struct mnet_fib_route_config_static routes[3];
static struct mnet_fib_seg6_config_static seg6[1];
static struct mnet_fib_seg6_encap_config_static encaps[1];

static mnet_ip6_t encap_sids[] = {
	{0xfc, 0x00, 0x00, 0x02, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x01},
	{0xfc, 0x00, 0x00, 0x03, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x01},
	{0xfc, 0x00, 0x00, 0x04, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x01},
};

static void mock_interfaces(void)
{
	struct mlib_interface_config iface0 = {
		.type = MNET_INTERFACE_TYPE_PORT,
		.mtu = 0,
		.mac = {0x02, 0x0, 0x0, 0x0, 0x0, 0x02},
		.backend = "uknetdev",
		.backend_args = "dev=0",
		.name = "uk0",
		.ifindex = 0,
	};

	struct mlib_interface_config iface1 = {
		.type = MNET_INTERFACE_TYPE_PORT,
		.mtu = 0,
		.mac = {0x02, 0x0, 0x0, 0x0, 0x0, 0x03},
		.backend = "uknetdev",
		.backend_args = "dev=1",
		.name = "uk1",
		.ifindex = 1,
	};

	cfg->interfaces[0] = iface0;
	cfg->interfaces[1] = iface1;
	cfg->n_interfaces = 2;
}

static void mock_base(void)
{
	lkos[0] = (struct mnet_fib_lko_config_static){.index = 1, .next_type = MNET_FIB_LKO_ADJ};
	lkos[2] = (struct mnet_fib_lko_config_static){.index = 2, .next_type = MNET_FIB_LKO_ADJ};
	cfg->static_lkos = lkos;
	cfg->n_static_lkos = 3;

	adjs[0] = (struct mnet_fib_adj_config_static){
		.lko_index = 1,
		.ether_type = mos_htons(0x86DD),
		.tx_if = 0,
		.is_static_da = 1,
		.far_da = {0x02, 0, 0, 0, 0, 0x01},
	};
	adjs[1] = (struct mnet_fib_adj_config_static){
		.lko_index = 3,
		.ether_type = mos_htons(0x86DD),
		.tx_if = 1,
		.is_static_da = 1,
		.far_da = {0x02, 0, 0, 0, 0, 0xbb},
	};
	cfg->static_adjs = adjs;
	cfg->n_static_adjs = 2;

	routes[0] = (struct mnet_fib_route_config_static){
		.ip6 = {0x20, 0x01, 0x0d, 0xb8},
		.prefix_length = 32,
		.lko_index = 1,
	};
	cfg->static_routes = routes;
	cfg->n_static_routes = 1;
}

/* routes[1]: SID fc00:1::<last> -> lko 2 -> seg6 entry 1 */
static void mock_sid(uint32_t next_type, uint8_t last, struct mnet_fib_seg6_config_static s)
{
	lkos[1] = (struct mnet_fib_lko_config_static){.index = 1, .next_type = next_type};
	seg6[0] = s;
	cfg->static_seg6_routes = seg6;
	cfg->n_static_seg6_routes = 1;

	routes[1] = (struct mnet_fib_route_config_static){
		.ip6 = {0xfc, 0x00, 0x00, 0x01, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, last},
		.prefix_length = 128,
		.lko_index = 2,
	};
	cfg->n_static_routes = 2;
}

/* routes[2]: fc00:2::/32 -> lko 3 (uk1) */
static void mock_route_fc00_2(void)
{
	routes[2] = (struct mnet_fib_route_config_static){
		.ip6 = {0xfc, 0x00, 0x00, 0x02},
		.prefix_length = 32,
		.lko_index = 3,
	};
	cfg->n_static_routes = 3;
}

static void mock_encap(uint8_t behavior)
{
	lkos[1] = (struct mnet_fib_lko_config_static){.index = 1,
						      .next_type = MNET_FIB_LKO_SR_POLICY};
	encaps[0] = (struct mnet_fib_seg6_encap_config_static){
		.behavior = behavior,
		.encap_sa = {0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff},
		.sids = encap_sids,
		.n_sids = 3,
	};
	cfg->static_seg6_encap_routes = encaps;
	cfg->n_static_seg6_encap_routes = 1;

	routes[1] = (struct mnet_fib_route_config_static){
		.ip6 = {0x20, 0x01, 0x0d, 0xb8, 0x00, 0x02},
		.prefix_length = 48,
		.lko_index = 2,
	};
	mock_route_fc00_2();
}

/* tests/uktest/fib_embed.S; NULL when routes.txt wasn't there at build time */
extern const char uktest_fib_routes[] __attribute__((weak));
extern const char uktest_fib_routes_end[] __attribute__((weak));

/*
 * "fib": tools/fibgen routes.txt (format in tools/fibgen/gen.py). Every adjacency goes out
 * uk1 to 02:..:bb; LKO adjs+1 is an End localsid.
 */
static int mock_fib(void)
{
	if (!uktest_fib_routes) {
		MLIB_LOG_ERR("no routes embedded; generate tests/data/bench/fib/routes.txt and rebuild");
		return -ENOENT;
	}

	const char *p = uktest_fib_routes;
	const char *end = uktest_fib_routes_end;

	uint32_t n_lines = 0;
	for (const char *q = p; q < end; q++)
		n_lines += *q == '\n';

	struct mnet_fib_route_config_static *r = calloc(n_lines, sizeof(*r));
	if (!r)
		return -ENOMEM;

	uint32_t n_adjs = 0, n_routes = 0;
	while (p < end) {
		const char *nl = memchr(p, '\n', (size_t)(end - p));
		size_t len = nl ? (size_t)(nl - p) : (size_t)(end - p);
		char line[128];
		if (len >= sizeof(line))
			len = sizeof(line) - 1;
		memcpy(line, p, len);
		line[len] = '\0';
		p = nl ? nl + 1 : end;

		if (line[0] == '#' || line[0] == '\0')
			continue;
		if (sscanf(line, "adjs %" SCNu32, &n_adjs) == 1)
			continue;

		uint64_t hi, lo;
		unsigned plen, lko;
		if (sscanf(line, "r %16" SCNx64 "%16" SCNx64 " %u %u", &hi, &lo, &plen, &lko) != 4 ||
		    plen > 128) {
			MLIB_LOG_ERR("routes.txt: bad line \"%s\"", line);
			free(r);
			return -EINVAL;
		}

		struct mnet_fib_route_config_static *rt = &r[n_routes++];
		rt->prefix_length = (uint8_t)plen;
		rt->lko_index = lko;
		for (int b = 0; b < 8; b++) {
			rt->ip6[b] = (uint8_t)(hi >> (56 - 8 * b));
			rt->ip6[8 + b] = (uint8_t)(lo >> (56 - 8 * b));
		}
	}

	struct mnet_fib_lko_config_static *l = calloc(n_adjs + 1, sizeof(*l));
	struct mnet_fib_adj_config_static *a = calloc(n_adjs, sizeof(*a));
	if (!l || !a || n_adjs == 0) {
		free(r);
		free(l);
		free(a);
		return n_adjs ? -ENOMEM : -EINVAL;
	}

	for (uint32_t i = 0; i < n_adjs; i++) {
		l[i] = (struct mnet_fib_lko_config_static){.index = i + 1,
							   .next_type = MNET_FIB_LKO_ADJ};
		a[i] = (struct mnet_fib_adj_config_static){
			.lko_index = i + 1,
			.ether_type = mos_htons(0x86DD),
			.tx_if = 1,
			.is_static_da = 1,
			.far_da = {0x02, 0, 0, 0, 0, 0xbb},
		};
	}
	l[n_adjs] = (struct mnet_fib_lko_config_static){.index = 1,
							.next_type = MNET_FIB_LKO_LOCALSID};
	seg6[0] = (struct mnet_fib_seg6_config_static){.behavior = MNET_SEG6_LOCAL_END};

	cfg->static_lkos = l;
	cfg->n_static_lkos = n_adjs + 1;
	cfg->static_adjs = a;
	cfg->n_static_adjs = n_adjs;
	cfg->static_routes = r;
	cfg->n_static_routes = n_routes;
	cfg->static_seg6_routes = seg6;
	cfg->n_static_seg6_routes = 1;

	printf("fib: %" PRIu32 " routes, %" PRIu32 " adjacencies\n", n_routes, n_adjs);
	return 0;
}

int mos_uktest_config(struct mos_config *config, const char *name)
{
	cfg = config;
	mock_interfaces();

	if (strcmp(name, "fib") == 0)
		return mock_fib();

	mock_base();

	if (strcmp(name, "end") == 0) {
		mock_sid(MNET_FIB_LKO_LOCALSID, 0x02,
			 (struct mnet_fib_seg6_config_static){.behavior = MNET_SEG6_LOCAL_END});
		mock_route_fc00_2();
	} else if (strcmp(name, "endx") == 0) {
		mock_sid(MNET_FIB_LKO_LOCALSID, 0x01,
			 (struct mnet_fib_seg6_config_static){.behavior = MNET_SEG6_LOCAL_END_X,
							      .adj_index = 2});
	} else if (strcmp(name, "dt6") == 0) {
		mock_sid(MNET_FIB_LKO_LOCALSID_DECAP, 0x03,
			 (struct mnet_fib_seg6_config_static){.behavior = MNET_SEG6_LOCAL_END_DT6,
							      .vrf_index = 1});
		routes[2] = (struct mnet_fib_route_config_static){
			.ip6 = {0x20, 0x01, 0x0d, 0xb8, 0x00, 0x01},
			.prefix_length = 48,
			.fib_index = 1,
			.lko_index = 3,
		};
		cfg->n_static_routes = 3;
	} else if (strcmp(name, "encap") == 0) {
		mock_encap(MNET_SEG6_ENCAPS_H);
	} else if (strcmp(name, "encap_red") == 0) {
		mock_encap(MNET_SEG6_ENCAPS_H_RED);
	} else {
		return -EINVAL;
	}

	return 0;
}
