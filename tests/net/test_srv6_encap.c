/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

/*
 * SRv6 H.Encaps / H.Encaps.Red (RFC 8986 5.1, 5.2): push an outer IPv6 header (+SRH) around
 * the packet, DA = first SID, then look up the new DA.
 * Captures come from tools/pcapgen/gen.py (gen_srv6_encap).
 */

#include <string.h>

#include "mos/mlib/core/buffer.h"
#include "mos/mlib/graph/worker.h"
#include "mos/mnet/ethernet/ethernet.h"

#include "mos/mnet/srv6/seg6.h"
#include "test_common.h"
#include "test_pcap_common.h"

#define PCAP1_OUT	MOS_TEST_DATA_DIR "/out/srv6_encap_pcap1.pcap"
#define CONTROL(f)	MOS_TEST_DATA_DIR "/control/" f
#define PCAP0_OUT(pcap) MOS_TEST_DATA_DIR "/out" pcap

#define ENCAP_SA {0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff}
#define SID(a, b) {0xfc, 0x00, 0x00, (a), 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, (b)}

/* Travel order: first segment first */
static mnet_ip6_t encap_sids[] = {SID(2, 1), SID(3, 1), SID(4, 1)};
static mnet_ip6_t encap_sids_6[] = {SID(2, 1), SID(2, 2), SID(2, 3),
				    SID(2, 4), SID(2, 5), SID(2, 6)};
static mnet_ip6_t encap_sids_9[] = {SID(2, 1), SID(2, 2), SID(2, 3), SID(2, 4), SID(2, 5),
				    SID(2, 6), SID(2, 7), SID(2, 8), SID(2, 9)};

/*
 * SETUP_CONFIG plus: pcap1 (tx only), 2001:db8:2::/48 -> lko 2 (SR policy 1).
 * fc00:2::/32 -> lko 3 -> adj 2 -> pcap1, neighbor 02:00:00:00:00:bb.
 */
#define SETUP_ENCAP(pcap, beh, sid_list, n)                                                       \
	SETUP_CONFIG(pcap);                                                                       \
	config.interfaces[1] = config.interfaces[0];                                              \
	config.interfaces[1].name = "pcap1";                                                      \
	config.interfaces[1].ifindex = 1;                                                         \
	config.interfaces[1].backend_args = "tx=" PCAP1_OUT;                                      \
	memcpy(config.interfaces[1].mac, (const uint8_t[]){0x02, 0, 0, 0, 0, 0x03}, 6);           \
	config.n_interfaces = 2;                                                                  \
	lkos[1] = (struct mnet_fib_lko_config_static){.index = 1,                                 \
						      .next_type = MNET_FIB_LKO_SR_POLICY};       \
	lkos[2] = (struct mnet_fib_lko_config_static){.index = 2, .next_type = MNET_FIB_LKO_ADJ}; \
	config.n_static_lkos = 3;                                                                 \
	adjs[1] = adjs[0];                                                                        \
	adjs[1].lko_index = 3;                                                                    \
	adjs[1].tx_if = 1;                                                                        \
	memcpy(adjs[1].far_da, (const uint8_t[]){0x02, 0, 0, 0, 0, 0xbb}, 6);                     \
	config.n_static_adjs = 2;                                                                 \
	struct mnet_fib_seg6_encap_config_static encaps[] = {                                     \
		{.behavior = (beh), .encap_sa = ENCAP_SA, .sids = (sid_list), .n_sids = (n)},     \
	};                                                                                        \
	config.static_seg6_encap_routes = encaps;                                                 \
	config.n_static_seg6_encap_routes = 1;                                                    \
	routes[1] = (struct mnet_fib_route_config_static){                                        \
		.ip6 = {0x20, 0x01, 0x0d, 0xb8, 0x00, 0x02},                                      \
		.prefix_length = 48,                                                              \
		.lko_index = 2,                                                                   \
	};                                                                                        \
	routes[2] = (struct mnet_fib_route_config_static){                                        \
		.ip6 = {0xfc, 0x00, 0x00, 0x02},                                                  \
		.prefix_length = 32,                                                              \
		.lko_index = 3,                                                                   \
	};                                                                                        \
	config.n_static_routes = 3

/* Every packet of srv6_encap.pcap comes out pcap1 matching the control */
#define ENCAP_FORWARD_TEST(name, beh, sid_list, n, control)                    \
	TEST(name)                                                             \
	{                                                                      \
		SETUP_ENCAP("/srv6_encap.pcap", beh, sid_list, n);             \
		START_WORKER();                                                \
		CHECK(worker_res == 0);                                        \
		mlib_worker_run_once(&worker);                                 \
		CHECK(pool.n_free == MLIB_POOL_N);                             \
		CLEANUP_WORKER();                                              \
		CHECK(compare_pcaps(CONTROL(control), PCAP1_OUT) == 4);        \
		CHECK(count_pcap_frames(PCAP0_OUT("/srv6_encap.pcap")) == 0); \
	}

/* SRH carries all SIDs reversed, SL = LE = n - 1 */
ENCAP_FORWARD_TEST(test_srv6_encap_h, MNET_SEG6_ENCAPS_H, encap_sids, 3, "srv6_encap_h.pcap")
/* Single SID still gets an SRH (SL 0, LE 0) */
ENCAP_FORWARD_TEST(test_srv6_encap_h_one_sid, MNET_SEG6_ENCAPS_H, encap_sids, 1,
		   "srv6_encap_h_1sid.pcap")
/* 40 + 8 + 96 bytes does not fit the headroom: slow path */
ENCAP_FORWARD_TEST(test_srv6_encap_h_six_sids, MNET_SEG6_ENCAPS_H, encap_sids_6, 6,
		   "srv6_encap_h_6sid.pcap")

/* First SID only in the DA: SRH has n - 1 SIDs, SL = n - 1, LE = n - 2 */
ENCAP_FORWARD_TEST(test_srv6_encap_red, MNET_SEG6_ENCAPS_H_RED, encap_sids, 3,
		   "srv6_encap_red.pcap")
/* Single SID: no SRH, outer next header is IPv6 */
ENCAP_FORWARD_TEST(test_srv6_encap_red_one_sid, MNET_SEG6_ENCAPS_H_RED, encap_sids, 1,
		   "srv6_encap_red_1sid.pcap")
ENCAP_FORWARD_TEST(test_srv6_encap_red_six_sids, MNET_SEG6_ENCAPS_H_RED, encap_sids_6, 6,
		   "srv6_encap_red_6sid.pcap")

/* Inner hop limit would expire: dropped by ip6-lookup before any encap */
#define ENCAP_HLIM_TEST(name, beh)                                                  \
	TEST(name)                                                                  \
	{                                                                           \
		SETUP_ENCAP("/srv6_encap_hlim1.pcap", beh, encap_sids, 3);          \
		START_WORKER();                                                     \
		CHECK(worker_res == 0);                                             \
		struct mlib_rte *drop = find_rte_by_name(&worker, "drop");          \
		mlib_worker_run_once(&worker);                                      \
		CHECK(drop && drop->counter_packets == 1);                          \
		CHECK(pool.n_free == MLIB_POOL_N);                                  \
		CLEANUP_WORKER();                                                   \
		CHECK(count_pcap_frames(PCAP1_OUT) == 0);                           \
		CHECK(count_pcap_frames(PCAP0_OUT("/srv6_encap_hlim1.pcap")) == 0); \
	}

ENCAP_HLIM_TEST(test_srv6_encap_h_drops_expiring_hop_limit, MNET_SEG6_ENCAPS_H)
ENCAP_HLIM_TEST(test_srv6_encap_red_drops_expiring_hop_limit, MNET_SEG6_ENCAPS_H_RED)

/* Bad policies are refused at install */
#define ENCAP_REJECT_TEST(name, beh, sid_list, n)                     \
	TEST(name)                                                    \
	{                                                             \
		SETUP_ENCAP("/srv6_encap.pcap", beh, sid_list, n);    \
		START_WORKER();                                       \
		CHECK(worker_res != 0);                               \
		test_close_ports(&worker, mctrl->glts_store.modules); \
		if (worker_res == 0)                                  \
			mlib_worker_free(&worker);                    \
		mctrl_lifecycle_deinit(mctrl);                        \
		free(mctrl);                                          \
		mlib_frame_pool_destroy(&frame_pool);                 \
		mlib_pool_destroy(&pool);                             \
	}

ENCAP_REJECT_TEST(test_srv6_encap_h_rejects_no_sids, MNET_SEG6_ENCAPS_H, encap_sids, 0)
ENCAP_REJECT_TEST(test_srv6_encap_red_rejects_no_sids, MNET_SEG6_ENCAPS_H_RED, encap_sids, 0)
/* 40 + 8 + 9 * 16 > MNET_SEG6_ENCAP_REWRITE_MAX_SIZE */
ENCAP_REJECT_TEST(test_srv6_encap_h_rejects_too_many_sids, MNET_SEG6_ENCAPS_H, encap_sids_9, 9)
