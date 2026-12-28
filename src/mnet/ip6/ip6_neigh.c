/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/mnet/ip6/ip6_neigh.h"

#include <string.h>

#include "mos/common.h"
#include "mos/mlib/core/buffer_pool.h"
#include "mos/mlib/core/table.h"
#include "mos/mnet/endian.h"
#include "mos/mnet/scratch/scratch.h"

MLIB_GLT_DEFINE(mnet_neigh_cache_table, mnet_neigh_cache_entry, MNET_NEIGH_CACHE_MAX_N,
		MLIB_GLT_TYPE_NO_SEMANTICS)

void mnet_neigh_config_default_init(struct mnet_interface *iface,
				    struct mnet_interface_nd_config *c,
				    uint8_t advertise_all_addresses)
{
	memset(c, 0, sizeof(struct mnet_interface_nd_config));

	c->max_rtr_adv_interval_s = 600;
	c->min_rtr_adv_interval_s = 200;
	c->adv_cur_hop_limit = 0;
	c->adv_default_lifetime_s = 3 * c->max_rtr_adv_interval_s;
	c->adv_send_advertisements = 1; /* Deviating from RFC default for quality of life */

	if (!advertise_all_addresses)
		return;

	mnet_ip6_t *prefix_addr = NULL;
	uint8_t i = 0;
	while ((prefix_addr = mnet_interface_link_local_addr_get(iface, i)) != NULL) {
		c->adv_prefix_list[i] = (struct mnet_interface_nd_prefix){
			.adv_valid_lifetime_s = 2592000,
			.adv_on_link_flag = 1,
			.adv_preferred_lifetime_s = 604800,
			.adv_autonomous_flag = 1,
		};

		memcpy(&c->adv_prefix_list[i], prefix_addr, sizeof(mnet_ip6_t));

		if (iface->prefixes == NULL) {
			c->adv_prefix_list[i].prefix_length = 128;
		} else {
			c->adv_prefix_list[i].prefix_length = iface->prefixes[i];
		}

		i++;
	}

	uint8_t k = 0;
	while ((prefix_addr = mnet_interface_link_local_addr_get(iface, k)) != NULL) {
		c->adv_prefix_list[k] = (struct mnet_interface_nd_prefix){
			.adv_valid_lifetime_s = 2592000,
			.adv_on_link_flag = 1,
			.adv_preferred_lifetime_s = 604800,
			.adv_autonomous_flag = 1,
		};

		memcpy(&c->adv_prefix_list[k], prefix_addr, sizeof(mnet_ip6_t));

		if (iface->prefixes == NULL) {
			c->adv_prefix_list[k].prefix_length = 128;
		} else {
			c->adv_prefix_list[k].prefix_length =
				iface->prefixes[MNET_IFACEADDR_RANGE_GLOBAL_START + k];
		}

		k++;
	}
}

void mnet_neigh_create_ra_pkt(struct mlib_buffer *ra_buf, mnet_ip6_t *source_addr, /* link-local */
			      uint32_t tx_if, mnet_ether_mac_t *slla /* NULL if not to include */)
{
	struct mnet_neigh_ra_hdr response_ra = {
		.icmp_hdr_common =
			{
				.type = MNET_ICMP6_TYPE_RA,
				.code = 0,
				.chksm = 0,
			},
		.flags = 0,
		.cur_hop_limit = 0,
		.reachable_time_ms = mos_htonl(120000), /* 120s */
		.router_lifetime_s = mos_htons(120),
		.retrans_timer_ms = 0,
	};

	struct mnet_scratch *ra_buf_scratch = (void *)ra_buf->scratch;

	/* Destination MAC resolution depends on ll addr's presence
	 */
	ra_buf_scratch->local_metadata.proto = MNET_IP_PROTO_ICMP6;
	ra_buf_scratch->l2_flag = MNET_L2_TYPE_MULTICAST;
	ra_buf_scratch->l3_flag = MNET_L3_TYPE_MULTICAST;

	ra_buf_scratch->local_metadata.proto =
		MNET_IP_PROTO_ICMP6;			/* To route through punt-dispatch */
	ra_buf_scratch->icmp.type = MNET_ICMP6_TYPE_RA; /* To route through icmp-write */

	/* Goes through ip6-mcast-write, tx_if being set signifies to ip6-icmp-write that it
	 * goes to ip6-mcast-write */
	ra_buf_scratch->local_metadata.tx_if = tx_if;

	/* Write to RA offset */
	memcpy(mlib_buffer_get_data_with_offset(ra_buf, sizeof(struct mnet_ip6_header)),
	       &response_ra, sizeof(struct mnet_neigh_ra_hdr));

	struct mnet_ip6_header *ra_ip6_hdr = mlib_buffer_get_data(ra_buf);

	memcpy(&ra_ip6_hdr->sa, source_addr, sizeof(mnet_ip6_t));
	memcpy(&ra_ip6_hdr->da, MNET_IP6_MCAST_ALL_NODES, sizeof(mnet_ip6_t));

	ra_buf->data_len = sizeof(struct mnet_neigh_ra_hdr) + sizeof(struct mnet_ip6_header);

	if (slla) {
		struct mnet_neigh_options_ll_addr *slla_hdr =
			mlib_buffer_get_data_with_offset(ra_buf, ra_buf->data_len);
		slla_hdr->common.type = MNET_NEIGH_OPTIONS_TYPE_SOURCE_LL_ADDR;
		slla_hdr->common.len = 1;
		memcpy(slla_hdr->addr, slla, sizeof(mnet_ether_mac_t));

		ra_buf->data_len +=
			sizeof(struct mnet_neigh_options_ll_addr) + sizeof(mnet_ether_mac_t);
	}
}

void mnet_neigh_create_na_pkt(
	struct mlib_buffer *na_buf,
	struct mnet_neigh_cache_entry *nh_entry, /* NULL if the NS had no SLLA */
	mnet_ip6_t *source_addr, uint8_t send_na_unsoliticed,
	mnet_ip6_t *solicited_na_ip6_sa,	 /* this gets copied as da in the NA packet */
	uint32_t tx_if, mnet_ether_mac_t *tx_mac /* mac of the iface this pkt goes out of */
)
{

	struct mnet_scratch *na_buf_scratch = (void *)na_buf->scratch;

	if (nh_entry != NULL) {
		na_buf_scratch->adj_idx = nh_entry->adj_idx;
		/* This stops ip6-rewrite from decrementing hop limit */
		na_buf_scratch->general_flag = MNET_GENERAL_FLAG_PKT_GENERATED_LOCAL;
	}

	/* Destination MAC resolution depends on ll addr's presence
	 */
	na_buf_scratch->local_metadata.proto =
		MNET_IP_PROTO_ICMP6;			/* To route through punt-dispatch */
	na_buf_scratch->icmp.type = MNET_ICMP6_TYPE_NA; /* To route through icmp-write */

	/* Goes through ip6-mcast-write, tx_if being set signifies to ip6-icmp-write that it
	 * goes to ip6-mcast-write */
	na_buf_scratch->local_metadata.tx_if = tx_if;

	struct mnet_ip6_header *na_ip6_header = mlib_buffer_get_data(na_buf);
	if (send_na_unsoliticed) {
		memcpy(na_ip6_header->da, MNET_IP6_MCAST_ALL_NODES, sizeof(mnet_ip6_t));
		/* Setting the flag accordingly */
		na_buf_scratch->l2_flag = MNET_L2_TYPE_MULTICAST;
		na_buf_scratch->l3_flag = MNET_L3_TYPE_MULTICAST;
	} else {
		MOS_ASSERT(solicited_na_ip6_sa != NULL);

		memcpy(na_ip6_header->da, solicited_na_ip6_sa, sizeof(mnet_ip6_t));
		na_buf_scratch->l2_flag = MNET_L2_TYPE_UNICAST;
		na_buf_scratch->l3_flag = MNET_L3_TYPE_UNICAST;
	}
	memcpy(na_ip6_header->sa, source_addr, sizeof(mnet_ip6_t));

	struct mnet_neigh_na_hdr *na_header =
		mlib_buffer_get_data_with_offset(na_buf, sizeof(*na_ip6_header));

	na_header->icmp_hdr_common.type = MNET_ICMP6_TYPE_NA;
	na_header->icmp_hdr_common.code = 0;
	na_header->flags = send_na_unsoliticed == 1 ? 0 : MNET_NEIGH_NA_FLAG_SOLICITED_FLAG;
	/* TODO: Override should be set to 0 for ip6_header->sa == anycast */
	na_header->flags |= MNET_NEIGH_NA_FLAG_ROUTER_FLAG | MNET_NEIGH_NA_FLAG_OVERRIDE_FLAG;

	na_header->_res_ = 0;
	na_header->_res__ = 0;

	/* For unsolicited addrs, the target_addr/source_addr cannot be a multicast */
	memcpy(&na_header->target_addr, source_addr, sizeof(mnet_ip6_t));
	MOS_ASSERT(!mnet_ip6_is_multicast(na_header->target_addr));

	/* Setting option target link layer address. MUST on unsolicited. SHOULD on solicited */
	struct mnet_neigh_options_ll_addr *na_target_ll_addr_header =
		mlib_buffer_get_data_with_offset(na_buf,
						 sizeof(*na_ip6_header) + sizeof(*na_header));
	na_target_ll_addr_header->common.type = MNET_NEIGH_OPTIONS_TYPE_TARGET_LL_ADDR;
	na_target_ll_addr_header->common.len =
		1; /* common.len requires length in units of 8 octets */

	memcpy(na_target_ll_addr_header->addr, tx_mac, sizeof(mnet_ether_mac_t));

	na_buf->data_len = sizeof(struct mnet_ip6_header) + sizeof(struct mnet_neigh_ns_hdr) +
			   sizeof(struct mnet_neigh_options_ll_addr) + sizeof(mnet_ether_mac_t);
}

void mnet_neigh_create_ns_probe_pkt(struct mlib_buffer *ns_buf, mnet_ip6_t *source_addr,
				    mnet_ether_mac_t *tx_mac,
				    struct mnet_neigh_cache_entry *nh_entry)
{
	/* Probe assumes there's a nh_entry */
	struct mnet_scratch *scratch = mlib_buffer_get_scratch(ns_buf);
	if (nh_entry != NULL) {
		scratch->adj_idx = nh_entry->adj_idx;
	}

	scratch->general_flag = MNET_GENERAL_FLAG_PKT_GENERATED_LOCAL;
	scratch->local_metadata.proto = MNET_IP_PROTO_ICMP6;
	scratch->local_metadata.tx_if = nh_entry->ifindex;
	scratch->icmp.type = MNET_ICMP6_TYPE_NS;
	scratch->l3_flag = MNET_L3_TYPE_UNICAST;
	scratch->l2_flag = MNET_L2_TYPE_UNICAST;

	struct mnet_ip6_header *ip6_header = mlib_buffer_get_data(ns_buf);
	ns_buf->data_len = sizeof(struct mnet_ip6_header);

	memcpy(ip6_header->da, nh_entry->neigh_addr, sizeof(mnet_ip6_t));
	memcpy(ip6_header->sa, source_addr, sizeof(mnet_ip6_t));

	struct mnet_neigh_ns_hdr *ns_header =
		mlib_buffer_get_data_with_offset(ns_buf, ns_buf->data_len);
	ns_buf->data_len += sizeof(struct mnet_neigh_ns_hdr);

	ns_header->icmp_hdr_common.type = MNET_ICMP6_TYPE_NS;
	ns_header->icmp_hdr_common.code = 0;

	MOS_ASSERT(!mnet_ip6_is_multicast(nh_entry->neigh_addr));
	memcpy(ns_header->target_addr, nh_entry->neigh_addr, sizeof(mnet_ip6_t));

	/* SLLA option header */
	struct mnet_neigh_options_ll_addr *source_ll_addr =
		mlib_buffer_get_data_with_offset(ns_buf, ns_buf->data_len);
	ns_buf->data_len += sizeof(struct mnet_neigh_options_ll_addr) + sizeof(mnet_ether_mac_t);

	source_ll_addr->common.type = MNET_NEIGH_OPTIONS_TYPE_SOURCE_LL_ADDR;
	memcpy(&source_ll_addr->addr, tx_mac, sizeof(mnet_ether_mac_t));
	source_ll_addr->common.len = 1;
}
