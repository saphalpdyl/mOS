/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

/*
 * esp-decrypt against one static SA (spi 257 = slot 1). Captures come from
 * tools/pcapgen/gen.py (gen_esp_decrypt): IPv6-in-ESP to 2001:db8::ff, then the same with a
 * flipped ICV, then with an in-range SPI that has no SA (258). Only the first one's inner
 * packet comes back out.
 */

#include <string.h>

#include "test_common.h"
#include "test_pcap_common.h"

#define CONTROL(f) MOS_TEST_DATA_DIR "/control/" f
#define OUT(f)	   MOS_TEST_DATA_DIR "/out" f

TEST(test_esp_decrypt_tunnel)
{
	SETUP_CONFIG("/esp_decrypt.pcap");
	/* 2001:db8::ff/128 -> lko 2 (LOCAL); the /32 routes the decapped inner back out */
	lkos[1] = (struct mnet_fib_lko_config_static){.index = 2, .next_type = MNET_FIB_LKO_LOCAL};
	routes[1] = routes[0];
	memcpy(routes[1].ip6, test_mos_ip6, sizeof(mnet_ip6_t));
	routes[1].prefix_length = 128;
	routes[1].lko_index = 2;
	config.n_static_lkos = 2;
	config.n_static_routes = 2;
	/* Key/salt: draft-mcgrew-gcm-test-01, 2nd AES-128 case */
	struct mnet_ipsec_sad_config_static sas[] = {
		{.spi = 257,
		 .key = {0xfe, 0xff, 0xe9, 0x92, 0x86, 0x65, 0x73, 0x1c, 0x6d, 0x6a, 0x8f, 0x94, 0x67,
			 0x30, 0x83, 0x08},
		 .salt = {0xca, 0xfe, 0xba, 0xbe}},
	};
	config.static_ipsec_sas = sas;
	config.n_static_ipsec_sas = 1;
	START_WORKER();
	CHECK(worker_res == 0);
	mlib_worker_run_once(&worker);
	CLEANUP_WORKER();

	CHECK(compare_pcaps(CONTROL("esp_decrypt.pcap"), OUT("/esp_decrypt.pcap")) == 1);
}
