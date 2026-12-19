/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

/*
 * SRv6 End (RFC 8986 4.1): SL-1, DA = Segment List[SL], hop limit, then a FIB lookup on
 * the new DA. Captures come from tools/pcapgen/gen.py (gen_srv6_end).
 */

#include <string.h>

#include "mos/mlib/core/buffer.h"
#include "mos/mlib/graph/worker.h"
#include "mos/mnet/ethernet/ethernet.h"
#include "mos/mnet/srv6/seg6.h"

#include "test_common.h"
#include "test_pcap_common.h"

#define PCAP1_OUT	MOS_TEST_DATA_DIR "/out/srv6_end_pcap1.pcap"
#define CONTROL(f)	MOS_TEST_DATA_DIR "/control/" f
#define PCAP0_OUT(pcap) MOS_TEST_DATA_DIR "/out" pcap

/*
 * SETUP_CONFIG plus: pcap1 (tx only), End SID fc00:1::2/128 -> lko 2 (localsid 1),
 * fc00:2::/32 -> lko 3 -> adj 2 -> pcap1, neighbor 02:00:00:00:00:bb
 */
#define SETUP_END(pcap)                                                                           \
	SETUP_CONFIG(pcap);                                                                       \
	config.interfaces[1] = config.interfaces[0];                                              \
	config.interfaces[1].name = "pcap1";                                                      \
	config.interfaces[1].ifindex = 1;                                                         \
	config.interfaces[1].backend_args = "tx=" PCAP1_OUT;                                      \
	memcpy(config.interfaces[1].mac, (const uint8_t[]){0x02, 0, 0, 0, 0, 0x03}, 6);           \
	config.n_interfaces = 2;                                                                  \
	lkos[1] = (struct mnet_fib_lko_config_static){.index = 1,                                 \
						      .next_type = MNET_FIB_LKO_LOCALSID};        \
	lkos[2] = (struct mnet_fib_lko_config_static){.index = 2, .next_type = MNET_FIB_LKO_ADJ}; \
	config.n_static_lkos = 3;                                                                 \
	adjs[1] = adjs[0];                                                                        \
	adjs[1].lko_index = 3;                                                                    \
	adjs[1].tx_if = 1;                                                                        \
	memcpy(adjs[1].far_da, (const uint8_t[]){0x02, 0, 0, 0, 0, 0xbb}, 6);                     \
	config.n_static_adjs = 2;                                                                 \
	struct mnet_fib_seg6_config_static seg6[] = {                                             \
		{.behavior = MNET_SEG6_LOCAL_END},                                                \
	};                                                                                        \
	config.static_seg6_routes = seg6;                                                         \
	config.n_static_seg6_routes = 1;                                                          \
	routes[1] = (struct mnet_fib_route_config_static){                                        \
		.ip6 = {0xfc, 0x00, 0x00, 0x01, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x02},           \
		.prefix_length = 128,                                                             \
		.lko_index = 2,                                                                   \
	};                                                                                        \
	routes[2] = (struct mnet_fib_route_config_static){                                        \
		.ip6 = {0xfc, 0x00, 0x00, 0x02},                                                  \
		.prefix_length = 32,                                                              \
		.lko_index = 3,                                                                   \
	};                                                                                        \
	config.n_static_routes = 3

TEST(test_srv6_end_forwards_by_lookup)
{
	/* Next segment fc00:2::1 routes out pcap1 */
	SETUP_END("/srv6_end.pcap");
	START_WORKER();
	CHECK(worker_res == 0);

	mlib_worker_run_once(&worker);
	CLEANUP_WORKER();

	CHECK(compare_pcaps(CONTROL("srv6_end.pcap"), PCAP1_OUT) == 4);
	CHECK(count_pcap_frames(PCAP0_OUT("/srv6_end.pcap")) == 0);
}

TEST(test_srv6_end_follows_default_route)
{
	/* Next segment 2001:db8::9 falls under the default route, back out pcap0 */
	SETUP_END("/srv6_end_default_route.pcap");
	START_WORKER();
	CHECK(worker_res == 0);

	mlib_worker_run_once(&worker);
	CLEANUP_WORKER();

	CHECK(compare_pcaps(CONTROL("srv6_end_default_route.pcap"),
			    PCAP0_OUT("/srv6_end_default_route.pcap")) == 4);
	CHECK(count_pcap_frames(PCAP1_OUT) == 0);
}

TEST(test_srv6_end_last_segment)
{
	/* SL 1 -> 0: DA becomes the final destination, SRH stays */
	SETUP_END("/srv6_end_last_segment.pcap");
	START_WORKER();
	CHECK(worker_res == 0);

	mlib_worker_run_once(&worker);
	CLEANUP_WORKER();

	CHECK(compare_pcaps(CONTROL("srv6_end_last_segment.pcap"),
			    PCAP0_OUT("/srv6_end_last_segment.pcap")) == 4);
	CHECK(count_pcap_frames(PCAP1_OUT) == 0);
}

/* Packets that End must discard: nothing leaves either port */
#define END_DISCARD_TEST(name, pcap, n)                                    \
	TEST(name)                                                         \
	{                                                                  \
		SETUP_END(pcap);                                           \
		START_WORKER();                                            \
		CHECK(worker_res == 0);                                    \
		struct mlib_rte *drop = find_rte_by_name(&worker, "drop"); \
		mlib_worker_run_once(&worker);                             \
		CHECK(drop && drop->counter_packets == (n));               \
		CLEANUP_WORKER();                                          \
		CHECK(count_pcap_frames(PCAP1_OUT) == 0);                  \
		CHECK(count_pcap_frames(PCAP0_OUT(pcap)) == 0);            \
	}

/* SL == 0 at an End SID: upper layer is UDP, not allowed */
END_DISCARD_TEST(test_srv6_end_drops_sl_zero, "/srv6_end_sl0.pcap", 1)
/* Addressed to the SID with no SRH and a UDP payload */
END_DISCARD_TEST(test_srv6_end_drops_without_srh, "/srv6_end_no_srh.pcap", 1)

/* Malformed SRH: nothing is forwarded; one Parameter Problem (code 0, pointer at Segments
 * Left: IPv6 header 40 + 3) goes back to the sender out pcap0 (RFC 8754 4.3.1.1) */
#define END_PARAM_PROB_TEST(name, pcap)                           \
	TEST(name)                                                \
	{                                                         \
		SETUP_END(pcap);                                  \
		START_WORKER();                                   \
		CHECK(worker_res == 0);                           \
		mlib_worker_run_once(&worker);                    \
		CLEANUP_WORKER();                                 \
		CHECK(count_pcap_frames(PCAP1_OUT) == 0);         \
		test_check_param_problem(PCAP0_OUT(pcap), 0, 43); \
	}

/* Segments Left > Last Entry + 1 */
END_PARAM_PROB_TEST(test_srv6_end_param_problem_sl_past_list, "/srv6_end_bad_sl.pcap")
/* Last Entry > max_LE (Hdr Ext Len / 2 - 1); mOS points at Segments Left here too */
END_PARAM_PROB_TEST(test_srv6_end_param_problem_last_entry_past_header, "/srv6_end_bad_le.pcap")
