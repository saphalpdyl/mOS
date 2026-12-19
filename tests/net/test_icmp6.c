/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <string.h>

#include "mos/mlib/core/buffer.h"
#include "mos/mlib/graph/worker.h"
#include "mos/mnet/endian.h"
#include "mos/mnet/ethernet/ethernet.h"
#include "mos/mnet/fib/lko.h"
#include "mos/mnet/ip6/icmp6.h"
#include "mos/mnet/ip6/ip6_hdr.h"
#include "mos/mnet/scratch/scratch.h"

#include "test_common.h"
#include "test_pcap_common.h"

#define OUT(pcap) MOS_TEST_DATA_DIR "/out" pcap

/* No route anywhere in these tests (tools/pcapgen/gen.py DST_IP) */
static const mnet_ip6_t unrouted = {0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x02};

/* Only 2001:db8::1/128 routes (back to the test_sender_ip6); everything else misses */
#define ROUTE_ONLY_SENDER()                                                 \
	do {                                                                \
		memcpy(routes[0].ip6, test_sender_ip6, sizeof(mnet_ip6_t)); \
		routes[0].prefix_length = 128;                              \
	} while (0)

/* An error quotes the packet that caused it, right after the 8-byte ICMPv6 header */
static void check_quotes(const struct test_icmp6_out *o, const mnet_ip6_t quoted_da)
{
	CHECK(o->icmp_len >= 8 + sizeof(struct mnet_ip6_header));
	const struct mnet_ip6_header *quoted = (void *)((uint8_t *)o->icmp + 8);
	CHECK(memcmp(quoted->sa, test_sender_ip6, sizeof(mnet_ip6_t)) == 0);
	CHECK(memcmp(quoted->da, quoted_da, sizeof(mnet_ip6_t)) == 0);
}

/* ipv6_hlim_mix.pcap: hop limits 0, 1, 2, 64. <= 1 expire, the rest are forwarded */
TEST(test_icmp6_time_exceeded)
{
	SETUP_WORKER("/ipv6_hlim_mix.pcap");
	CHECK(worker_res == 0);
	mlib_worker_run_once(&worker);
	CLEANUP_WORKER();

	const char *out = OUT("/ipv6_hlim_mix.pcap");
	CHECK(count_pcap_frames(out) == 4);

	uint32_t n_time_exceeded = 0;
	struct mlib_buffer buf;
	for (uint32_t i = 0; i < 4; i++) {
		CHECK(read_pcap_frame(out, i, &buf) == 0);

		struct mnet_ip6_header *ip = (void *)((uint8_t *)mlib_buffer_get_data(&buf) +
						      sizeof(struct mnet_ethernet_header));
		if (ip->next_hdr != MNET_IP_PROTO_ICMP6)
			continue; /* one of the two forwarded UDP packets */

		struct test_icmp6_out o;
		if (test_parse_icmp6_out(&buf, &o) != 0) {
			CHECK(!"frame is not an ICMPv6 message");
			continue;
		}
		CHECK(o.icmp->type == MNET_ICMP6_TYPE_TIME_EXCD);
		CHECK(o.icmp->code == 0);
		check_quotes(&o, unrouted);
		n_time_exceeded++;
	}

	CHECK(n_time_exceeded == 2);
}

/* ipv6_basic.pcap: 4 packets to 2001:db8::2, which has no route */
TEST(test_icmp6_dst_unreachable)
{
	SETUP_CONFIG("/ipv6_basic.pcap");
	ROUTE_ONLY_SENDER();
	START_WORKER();
	CHECK(worker_res == 0);
	mlib_worker_run_once(&worker);
	CLEANUP_WORKER();

	const char *out = OUT("/ipv6_basic.pcap");
	CHECK(count_pcap_frames(out) == 4);

	struct mlib_buffer buf;
	for (uint32_t i = 0; i < 4; i++) {
		CHECK(read_pcap_frame(out, i, &buf) == 0);

		struct test_icmp6_out o;
		if (test_parse_icmp6_out(&buf, &o) != 0) {
			CHECK(!"frame is not an ICMPv6 message");
			continue;
		}
		CHECK(o.icmp->type == MNET_ICMP6_TYPE_DST_UNREACHABLE);
		CHECK(o.icmp->code == 0);
		check_quotes(&o, unrouted);
	}
}

/* icmp6_error_unrouted.pcap: a Destination Unreachable toward 2001:db8::2 (no route).
 * Answering it with another error is what loops; it must be dropped */
TEST(test_icmp6_no_error_about_an_error)
{
	SETUP_CONFIG("/icmp6_error_unrouted.pcap");
	ROUTE_ONLY_SENDER();
	START_WORKER();
	CHECK(worker_res == 0);

	struct mlib_rte *drop = find_rte_by_name(&worker, "drop");
	CHECK(drop != NULL);

	mlib_worker_run_once(&worker);

	if (drop)
		CHECK(drop->counter_packets == 1);
	CLEANUP_WORKER();

	CHECK(count_pcap_frames(OUT("/icmp6_error_unrouted.pcap")) == 0);
}

/* icmp6_echo.pcap: Echo Request id 0x1234 seq 7 to mOS's 2001:db8::ff */
TEST(test_icmp6_echo_reply)
{
	static const uint8_t data[] = "mos-echo-request";

	SETUP_CONFIG("/icmp6_echo.pcap");
	/* 2001:db8::ff/128 -> lko 2 (LOCAL); the /32 still routes the reply back */
	lkos[1] = (struct mnet_fib_lko_config_static){.index = 2, .next_type = MNET_FIB_LKO_LOCAL};
	routes[1] = routes[0];
	memcpy(routes[1].ip6, test_mos_ip6, sizeof(mnet_ip6_t));
	routes[1].prefix_length = 128;
	routes[1].lko_index = 2;
	config.n_static_lkos = 2;
	config.n_static_routes = 2;
	START_WORKER();
	CHECK(worker_res == 0);
	mlib_worker_run_once(&worker);
	CLEANUP_WORKER();

	const char *out = OUT("/icmp6_echo.pcap");
	CHECK(count_pcap_frames(out) == 1);

	struct mlib_buffer buf;
	if (read_pcap_frame(out, 0, &buf) != 0) {
		CHECK(!"no echo reply written");
		return;
	}

	struct test_icmp6_out o;
	if (test_parse_icmp6_out(&buf, &o) != 0) {
		CHECK(!"echo reply is not an ICMPv6 message");
		return;
	}
	CHECK(o.icmp->type == MNET_ICMP6_TYPE_ECHO_REP);
	CHECK(o.icmp->code == 0);

	/* Identifier, sequence and data come back unchanged */
	struct mnet_icmp6_echo_request_header *echo = (void *)o.icmp;
	CHECK(echo->identifier == mos_htons(0x1234));
	CHECK(echo->seq_number == mos_htons(7));
	CHECK(o.icmp_len == sizeof(*echo) + sizeof(data) - 1);
	CHECK(memcmp((uint8_t *)echo + sizeof(*echo), data, sizeof(data) - 1) == 0);
}
