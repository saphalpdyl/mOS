/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "test_pcap_common.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "mos/mio/pcap.h"
#include "mos/mnet/ethernet/ethernet.h"
#include "mos/mnet/interface.h"
#include "mos/mnet/interface_tx.h"
#include "mos/mnet/mnet.h"
#include "mos/mnet/scratch/scratch.h"

#include "test_common.h"

int test_open_punt_standin(void **modules)
{
	static const struct mnet_interface_config punt = {
		.name = "punt",
		.type = MNET_INTERFACE_TYPE_PORT,
		.ifindex = MNET_MAX_INTERFACES - 1,
		.mtu = 1500,
		.backend = "null",
	};

	return mnet_interface_global_open_all(modules, &punt, 1);
}

/* Mirrors the private struct interface_tx_data in interface_tx.c; keep the layout in sync */
struct test_tx_node_data {
	struct mnet_interface *iface;
	uint16_t default_next;
	void *key;
};

void test_close_ports(struct mlib_worker *worker, void **modules)
{
	static const char rx_prefix[] = "interface-rx@";
	static const char tx_prefix[] = MNET_INTERFACE_TX_PREFIX;

	for (uint32_t i = 0; i < worker->n_rtes; i++) {
		struct mlib_rte *rte = &worker->rtes[i];
		if (!rte->name || !rte->data)
			continue;

		int is_rx = strncmp(rte->name, rx_prefix, sizeof(rx_prefix) - 1) == 0;
		int is_tx = strncmp(rte->name, tx_prefix, sizeof(tx_prefix) - 1) == 0;
		if (!is_rx && !is_tx)
			continue;

		if (is_rx) {
			struct interface_rx_data *d = rte->data;
			if (d->iface->backend->port_close_rx)
				d->iface->backend->port_close_rx(d->iface->port, d->key);
			d->key = NULL;
		} else {
			struct test_tx_node_data *d = rte->data;
			if (d->iface->backend->port_close_tx)
				d->iface->backend->port_close_tx(d->iface->port, d->key);
			d->key = NULL;
		}
	}

	struct mnet_interface_table *table = modules[MNET_WM_IFACE_TABLE];
	for (uint32_t ifindex = 0; ifindex < MNET_MAX_INTERFACES; ifindex++) {
		struct mnet_interface *iface = mnet_interface_table_get(table, ifindex);
		if (!iface || iface->type != MNET_INTERFACE_TYPE_PORT || !iface->backend ||
		    !iface->backend->global_close)
			continue;

		iface->backend->global_close(&iface->port);
	}
}

static int read_next_packet(FILE *fptr, struct mlib_buffer *buf)
{
	struct mio_pcap_pkt_record rec;

	mlib_buffer_init(buf, NULL);

	int res = mio_pcap_read_record(fptr, buf, &rec);
	while (res == -EMSGSIZE) {
		res = mio_pcap_read_record(fptr, buf, &rec);
	}

	return res;
}

uint32_t compare_pcaps(const char *in_path, const char *out_path)
{
	FILE *in = fopen(in_path, "rb");
	CHECK(in != NULL);
	if (!in)
		return 0;

	FILE *out = fopen(out_path, "rb");
	CHECK(out != NULL);
	if (!out) {
		fclose(in);
		return 0;
	}

	struct mio_pcap_header in_hdr;
	struct mio_pcap_header out_hdr;
	CHECK(mio_pcap_parse_header(in, &in_hdr) == 0);
	CHECK(mio_pcap_parse_header(out, &out_hdr) == 0);

	struct mlib_buffer in_buf;
	struct mlib_buffer out_buf;
	uint32_t n_same = 0;

	while (1) {
		int in_res = read_next_packet(in, &in_buf);
		int out_res = read_next_packet(out, &out_buf);

		if (in_res != 0 || out_res != 0) {
			CHECK(in_res == -ENODATA);
			CHECK(out_res == -ENODATA);
			break;
		}

		CHECK(in_buf.data_len == out_buf.data_len);
		if (in_buf.data_len != out_buf.data_len)
			break;

		CHECK(memcmp(mlib_buffer_get_data(&in_buf), mlib_buffer_get_data(&out_buf),
			     in_buf.data_len) == 0);
		n_same++;
	}

	fclose(in);
	fclose(out);

	return n_same;
}

int read_pcap_frame(const char *path, uint32_t n, struct mlib_buffer *buf)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		return -ENOENT;

	struct mio_pcap_header hdr;
	int res = mio_pcap_parse_header(f, &hdr);
	for (uint32_t i = 0; res == 0 && i <= n; i++)
		res = read_next_packet(f, buf);

	fclose(f);
	return res;
}

int count_pcap_frames(const char *path)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		return -ENOENT;

	struct mio_pcap_header hdr;
	struct mlib_buffer buf;
	int n = 0;
	int res = mio_pcap_parse_header(f, &hdr);
	while (res == 0 && (res = read_next_packet(f, &buf)) == 0)
		n++;

	fclose(f);
	return res == -ENODATA ? n : res;
}

const mnet_ip6_t test_sender_ip6 = {0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x01};
const mnet_ip6_t test_mos_ip6 = {0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff};

int test_parse_icmp6_out(struct mlib_buffer *buf, struct test_icmp6_out *o)
{
	uint8_t *frame = mlib_buffer_get_data(buf);
	if (buf->data_len < sizeof(struct mnet_ethernet_header) + sizeof(struct mnet_ip6_header) +
				    sizeof(struct mnet_icmp6_header))
		return -1;

	struct mnet_ethernet_header *eth = (void *)frame;
	const mnet_ether_mac_t neigh = TEST_NEIGH_MAC;
	CHECK(memcmp(eth->da, neigh, sizeof(neigh)) == 0);
	CHECK(eth->ether_type == mos_htons(0x86DD));

	o->ip = (void *)(frame + sizeof(*eth));
	if (o->ip->next_hdr != MNET_IP_PROTO_ICMP6)
		return -1;

	o->icmp = (void *)((uint8_t *)o->ip + sizeof(*o->ip));
	o->icmp_len = mos_ntohs(o->ip->payload_len);
	CHECK(sizeof(*eth) + sizeof(*o->ip) + o->icmp_len == buf->data_len);

	/* Built with hop limit 64; ip6-rewrite takes one off on the way out */
	CHECK(o->ip->hop_limit == 63);
	CHECK(memcmp(o->ip->sa, test_mos_ip6, sizeof(mnet_ip6_t)) == 0);
	CHECK(memcmp(o->ip->da, test_sender_ip6, sizeof(mnet_ip6_t)) == 0);

	/* Summing a correct message, checksum included, finishes to 0 */
	CHECK(mnet_ip6_upper_csum(o->ip, o->icmp, o->icmp_len, MNET_IP_PROTO_ICMP6) == 0);
	return 0;
}

void test_check_param_problem(const char *out_path, uint8_t code, uint32_t ptr)
{
	CHECK(count_pcap_frames(out_path) == 1);

	struct mlib_buffer buf;
	if (read_pcap_frame(out_path, 0, &buf) != 0) {
		CHECK(!"no Parameter Problem written");
		return;
	}

	struct test_icmp6_out o;
	if (test_parse_icmp6_out(&buf, &o) != 0) {
		CHECK(!"frame is not an ICMPv6 message");
		return;
	}

	/* Type 4, then a 32-bit pointer (network order) into the offending packet */
	CHECK(o.icmp->type == MNET_ICMP6_TYPE_PARAM_PROB);
	CHECK(o.icmp->code == code);

	uint32_t got;
	memcpy(&got, (uint8_t *)o.icmp + sizeof(struct mnet_icmp6_header), sizeof(got));
	CHECK(got == mos_htonl(ptr));
}
