/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

/*
 * SRv6 End.DT6 (RFC 8986 4.6): SL must be 0, remove the outer IPv6 header and its extension
 * headers, then look up the inner DA in the SID's table.
 * Captures come from tools/pcapgen/gen.py (gen_srv6_end_dt6).
 */

#include <string.h>

#include "mos/mlib/core/buffer.h"
#include "mos/mlib/graph/worker.h"
#include "mos/mnet/ethernet/ethernet.h"

#include "mos/mnet/srv6/seg6.h"
#include "test_common.h"
#include "test_pcap_common.h"

#define PCAP1_OUT	MOS_TEST_DATA_DIR "/out/srv6_dt6_pcap1.pcap"
#define CONTROL(f)	MOS_TEST_DATA_DIR "/control/" f
#define PCAP0_OUT(pcap) MOS_TEST_DATA_DIR "/out" pcap

/*
 * SETUP_CONFIG plus: pcap1 (tx only), End.DT6 SID fc00:1::3/128 (table 0) -> lko 2 -> seg6 1
 * (table 1). Table 1: 2001:db8:1::/48 -> lko 3 -> adj 2 -> pcap1, neighbor 02:00:00:00:00:bb.
 * Table 0 keeps 2001:db8::/32 out pcap0.
 */
#define SETUP_END_DT6(pcap)                                                                       \
	SETUP_CONFIG(pcap);                                                                       \
	config.interfaces[1] = config.interfaces[0];                                              \
	config.interfaces[1].name = "pcap1";                                                      \
	config.interfaces[1].ifindex = 1;                                                         \
	config.interfaces[1].backend_args = "tx=" PCAP1_OUT;                                      \
	memcpy(config.interfaces[1].mac, (const uint8_t[]){0x02, 0, 0, 0, 0, 0x03}, 6);           \
	config.n_interfaces = 2;                                                                  \
	lkos[1] = (struct mnet_fib_lko_config_static){.index = 1,                                 \
						      .next_type = MNET_FIB_LKO_LOCALSID_DECAP};       \
	lkos[2] = (struct mnet_fib_lko_config_static){.index = 2, .next_type = MNET_FIB_LKO_ADJ}; \
	config.n_static_lkos = 3;                                                                 \
	adjs[1] = adjs[0];                                                                        \
	adjs[1].lko_index = 3;                                                                    \
	adjs[1].tx_if = 1;                                                                        \
	memcpy(adjs[1].far_da, (const uint8_t[]){0x02, 0, 0, 0, 0, 0xbb}, 6);                     \
	config.n_static_adjs = 2;                                                                 \
	struct mnet_fib_seg6_config_static seg6[] = {                                             \
		{.behavior = MNET_SEG6_LOCAL_END_DT6, .vrf_index = 1},                            \
	};                                                                                        \
	config.static_seg6_routes = seg6;                                                         \
	config.n_static_seg6_routes = 1;                                                          \
	routes[1] = (struct mnet_fib_route_config_static){                                        \
		.ip6 = {0xfc, 0x00, 0x00, 0x01, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x03},           \
		.prefix_length = 128,                                                             \
		.fib_index = 0,                                                                   \
		.lko_index = 2,                                                                   \
	};                                                                                        \
	routes[2] = (struct mnet_fib_route_config_static){                                        \
		.ip6 = {0x20, 0x01, 0x0d, 0xb8, 0x00, 0x01},                                      \
		.prefix_length = 48,                                                              \
		.fib_index = 1,                                                                   \
		.lko_index = 3,                                                                   \
	};                                                                                        \
	config.n_static_routes = 3

TEST(test_srv6_dt6_decaps_into_table)
{
	SETUP_END_DT6("/srv6_dt6.pcap");
	START_WORKER();
	CHECK(worker_res == 0);

	mlib_worker_run_once(&worker);
	CHECK(pool.n_free == MLIB_POOL_N);
	CLEANUP_WORKER();

	/* Outer IPv6 + SRH removed, inner hop limit 63, out pcap1 via table 1 */
	CHECK(compare_pcaps(CONTROL("srv6_dt6.pcap"), PCAP1_OUT) == 4);
	CHECK(count_pcap_frames(PCAP0_OUT("/srv6_dt6.pcap")) == 0);
}

TEST(test_srv6_dt6_decaps_without_srh)
{
	/* Outer header straight to the SID with next header 41 is valid for DT6 */
	SETUP_END_DT6("/srv6_dt6_no_srh.pcap");
	START_WORKER();
	CHECK(worker_res == 0);

	mlib_worker_run_once(&worker);
	CHECK(pool.n_free == MLIB_POOL_N);
	CLEANUP_WORKER();

	CHECK(compare_pcaps(CONTROL("srv6_dt6_no_srh.pcap"), PCAP1_OUT) == 4);
	CHECK(count_pcap_frames(PCAP0_OUT("/srv6_dt6_no_srh.pcap")) == 0);
}

/* Packets that End.DT6 must discard: nothing leaves either port */
#define DT6_DISCARD_TEST(name, pcap, n)                                    \
	TEST(name)                                                         \
	{                                                                  \
		SETUP_END_DT6(pcap);                                       \
		START_WORKER();                                            \
		CHECK(worker_res == 0);                                    \
		struct mlib_rte *drop = find_rte_by_name(&worker, "drop"); \
		mlib_worker_run_once(&worker);                             \
		CHECK(drop && drop->counter_packets == (n));               \
		CHECK(pool.n_free == MLIB_POOL_N);                         \
		CLEANUP_WORKER();                                          \
		CHECK(count_pcap_frames(PCAP1_OUT) == 0);                  \
		CHECK(count_pcap_frames(PCAP0_OUT(pcap)) == 0);            \
	}

/* Inner DA 2001:db8::2 is only routed in table 0; table 1 must not fall back to it */
DT6_DISCARD_TEST(test_srv6_dt6_drops_route_only_in_main_table, "/srv6_dt6_main_table_only.pcap", 1)
/* SL != 0: DT6 is only valid as the last segment */
DT6_DISCARD_TEST(test_srv6_dt6_drops_sl_nonzero, "/srv6_dt6_sl1.pcap", 1)
/* SL == 0 but the payload is UDP, not an inner IPv6 packet */
DT6_DISCARD_TEST(test_srv6_dt6_drops_non_ip6_payload, "/srv6_dt6_not_ip6.pcap", 1)
/* Inner hop limit would expire when forwarded */
DT6_DISCARD_TEST(test_srv6_dt6_drops_expiring_inner_hop_limit, "/srv6_dt6_inner_hlim1.pcap", 1)

/*
 * End.USD (End behind a decap lko) is only supported as the last segment.
 * SL > 0 would need End processing first; mOS drops it instead (TI-LFA never sends that).
 */
TEST(test_srv6_end_usd_drops_sl_nonzero)
{
	SETUP_END_DT6("/srv6_dt6_sl1.pcap");
	seg6[0].behavior = MNET_SEG6_LOCAL_END;
	START_WORKER();
	CHECK(worker_res == 0);

	struct mlib_rte *drop = find_rte_by_name(&worker, "drop");
	mlib_worker_run_once(&worker);
	CHECK(drop && drop->counter_packets == 1);
	CHECK(pool.n_free == MLIB_POOL_N);
	CLEANUP_WORKER();

	CHECK(count_pcap_frames(PCAP1_OUT) == 0);
	CHECK(count_pcap_frames(PCAP0_OUT("/srv6_dt6_sl1.pcap")) == 0);
}
