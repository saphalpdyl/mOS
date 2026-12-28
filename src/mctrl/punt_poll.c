/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <stdio.h>

#include "mos/mapi/mapi.h"
#include "mos/mctrl/ccore.h"
#include "mos/mctrl/nd.h"
#include "mos/mlib/core/buffer_pool.h"
#include "mos/mlib/core/log.h"
#include "mos/mnet/control/ping.h"
#include "mos/mnet/control/punt.h"
#include "mos/mnet/control/punt_device.h"
#include "mos/mnet/endian.h"
#include "mos/mnet/ethernet/ethernet.h"
#include "mos/mnet/fib/adj.h"
#include "mos/mnet/interface.h"
#include "mos/mnet/ip6/icmp6.h"
#include "mos/mnet/ip6/ip6_hdr.h"
#include "mos/mnet/ip6/ip6_neigh.h"
#include "mos/mnet/mnet.h"
#include "mos/mnet/scratch/scratch.h"

static void punt_echo_reply(struct mctrl_instance *instance, struct mlib_buffer *buf)
{
	struct mnet_scratch *scratch = (void *)buf->scratch;

	struct mnet_ping_request_table *ping_request_table =
		instance->glts_store.modules[MNET_WM_PING_REQUEST_TABLE];
	MOS_ASSERT(ping_request_table != NULL);

	MLIB_LOG_INFO("ext_upper_proto value is %d", scratch->ip6_ext_hdrs.ext_upper_proto);
	struct mnet_icmp6_echo_request_header *icmp_hdr =
		mlib_buffer_get_data_with_offset(buf, scratch->ip6_ext_hdrs.ext_upper_proto);

	MLIB_LOG_INFO("we got %d ping_request_table entires", ping_request_table->n_elts);

	uint16_t identifier = mos_ntohs(icmp_hdr->identifier);

	if (identifier == mnet_ping_request_table_IDX_INVALID ||
	    identifier >= MNET_PING_REQUEST_MAX_N) {
		return;
	}

	struct mnet_ping_request_entry *entry =
		mnet_ping_request_table_get(ping_request_table, identifier);
	if (!entry || entry->identifier != identifier) {
		return;
	}

	struct mnet_icmp6_mos_body *icmp_body = mlib_buffer_get_data_with_offset(
		buf, scratch->ip6_ext_hdrs.ext_upper_proto +
			     sizeof(struct mnet_icmp6_echo_request_header));

	entry->rtt_ns = buf->rx_timestamp - icmp_body->tx_timestamp;
	entry->done = 1;
	mnet_ping_request_table_replace(ping_request_table, identifier, *entry);
}

static struct mnet_neigh_cache_entry *neigh_cache_find(struct mnet_neigh_cache_table *nh_table,
						       mnet_ip6_t sa, uint32_t *out_nh_idx)
{
	for (uint32_t nh_i = mnet_neigh_cache_table_IDX_FIRST; nh_i < MNET_NEIGH_CACHE_MAX_N;
	     nh_i++) {
		struct mnet_neigh_cache_entry *entry = mnet_neigh_cache_table_get(nh_table, nh_i);
		if (entry == NULL) {
			continue;
		}

		/* If L3 addr matched */
		if (memcmp(&entry->neigh_addr, sa, sizeof(mnet_ip6_t)) == 0) {
			*out_nh_idx = nh_i;
			return entry;
		}
	}

	return NULL;
}

static void neigh_walk_options_and_find(struct mnet_neigh_options_common *common_opt_header,
					uint8_t target_option, void **option)
{

	for (int option_i = 0; option_i < MNET_NEIGHT_OPTIONS_MAX_WALK_N; option_i++) {
		if (common_opt_header->type == target_option) {
			*option = (void *)common_opt_header;
			break;
		}

		if (common_opt_header->len == 0) {
			break;
		}

		/* Move by 8 * len octets forward */
		common_opt_header =
			(struct mnet_neigh_options_common *)((uint8_t *)common_opt_header +
							     (common_opt_header->len * 8));
	}
}

static struct mnet_neigh_cache_entry *
neigh_create_or_update_cache_entry(struct mctrl_instance *instance,
				   struct mnet_neigh_cache_table *nh_table, uint32_t ifindex,
				   mnet_ether_mac_t *ll_addr, mnet_ip6_t *neigh_ip)
{
	/* Search for the cache entry */
	uint32_t nh_idx;
	struct mnet_neigh_cache_entry *this_nh_entry =
		neigh_cache_find(nh_table, *neigh_ip, &nh_idx);

	/* Addr not found in cache: Create the adj and addr */
	if (!this_nh_entry) {
		/* Create the adj entry */
		uint32_t adj_idx;
		struct mnet_fib_adj_config_static adj_config = {
			.tx_if = ifindex,
			.ether_type = MNET_ETHER_TYPE_IP6,
			.lko_index = mnet_fib_lko_table_IDX_INVALID,
			.is_static_da = 1,
		};
		memcpy(&adj_config.far_da, ll_addr, sizeof(mnet_ether_mac_t));

		if (mapi_adj_append(instance->glts_store.modules, &adj_config, &adj_idx) < 0) {
			MLIB_LOG_ERR("punt_poll: couldn't add adj, skipping....");
			return NULL;
		}

		char adj_name[16];
		snprintf(adj_name, sizeof(adj_name) / sizeof(char), "nd-%d", adj_idx);
		if (mctrl_name_set(instance, MNET_WM_ADJ_TABLE, adj_idx, adj_name) != 0) {
			MLIB_LOG_ERR("punt_poll: could not set ND-adj name ");
		}

		/* Create the neighbor entry with STALE state */
		struct mnet_neigh_cache_entry e = {
			.adj_idx = adj_idx,
			.is_router = 0,
			.state = MNET_NEIGH_CACHE_STATE_STALE,
			.ifindex = ifindex,
		};
		memcpy(&e.neigh_addr, neigh_ip, sizeof(mnet_ip6_t));
		memcpy(&e.neigh_mac, ll_addr, sizeof(mnet_ether_mac_t));

		if (mnet_neigh_cache_table_append(nh_table, e, &nh_idx) < 0) {
			MLIB_LOG_ERR("punt_poll: couldn't add neigh entry, skipping....");
			return NULL;
		}

		struct mnet_neigh_cache_entry *new_nh_entry =
			mnet_neigh_cache_table_get(nh_table, nh_idx);
		MOS_ASSERT(new_nh_entry != NULL);

		/* Arm a REACHABLE_TIME_MS probe check */
		mctrl_neigh_start_probe_timer(instance, new_nh_entry, nh_idx,
					      MNET_NEIGH_CONST_REACHABLE_TIME_MS);

		return new_nh_entry;
	}

	/* Addr found check if we need to update */
	if (memcmp(&this_nh_entry->neigh_mac, ll_addr, sizeof(mnet_ether_mac_t)) != 0) {
		memcpy(&this_nh_entry->neigh_mac, ll_addr, sizeof(mnet_ether_mac_t));
		/* Update adj */
		struct mnet_fib_adj_config_static c = {
			.tx_if = this_nh_entry->ifindex,
			.lko_index = mnet_fib_lko_table_IDX_INVALID,
			.is_static_da = 1,
			.ether_type = MNET_ETHER_TYPE_IP6,
		};

		memcpy(c.far_da, ll_addr, sizeof(mnet_ether_mac_t));
		if (mapi_adj_replace_reserved(instance->glts_store.modules, this_nh_entry->adj_idx,
					      &c) != 0) {
			MLIB_LOG_ERR("punt_poll: failed to replace reserved new adj update");
			return this_nh_entry;
		}

		this_nh_entry->state = MNET_NEIGH_CACHE_STATE_STALE;
	}

	return this_nh_entry;
}

static void punt_neigh_rs(struct mctrl_instance *instance, struct mnet_punt_data *punt_port_data,
			  uint8_t i, struct mlib_buffer *buf)
{
	struct mnet_scratch *scratch = (void *)buf->scratch;

	struct mnet_neigh_cache_table *nh_table =
		instance->glts_store.modules[MNET_WM_NEIGH_CACHE_TABLE];
	MOS_ASSERT(nh_table != NULL);

	struct mnet_interface_table *iface_table =
		instance->glts_store.modules[MNET_WM_IFACE_TABLE];

	struct mlib_ring *rx_ring = &punt_port_data->rx_rings[i];
	MOS_ASSERT(rx_ring != NULL);

	struct mnet_ip6_header *ip6_header = mlib_buffer_get_data(buf);

	/* Get the link-local address of the RS sender */
	struct mnet_interface *rx_iface = mnet_interface_table_get(iface_table, buf->rx_if);

	if (!mnet_ip6_is_link_local(ip6_header->sa)) {
		/* Silently reject RS with non link-local addr */
		return;
	}

	struct mnet_neigh_options_common *common_opt_header = mlib_buffer_get_data_with_offset(
		buf, scratch->ip6_ext_hdrs.ext_upper_proto + sizeof(mnet_neigh_rs_hdr_t));

	struct mnet_neigh_options_ll_addr *ll_addr_opt = NULL;
	neigh_walk_options_and_find(common_opt_header, MNET_NEIGH_OPTIONS_TYPE_SOURCE_LL_ADDR,
				    (void **)&ll_addr_opt);

	struct mlib_ring_desc desc;
	if (mnet_punt_dev_rx_one(rx_ring, &desc) != 1) {
		MLIB_LOG_INFO("punt_poll: could not fetch one rx "
			      "slot from rx_ring ");
		return;
	}

	struct mlib_buffer *ra_buf =
		mlib_pool_get_buffer(instance->workers[mctrl_dcore_ids[i]]->pool, desc.buf_idx);
	MOS_ASSERT(ra_buf != NULL);

	/* As per RFC, we have to unicast RA if we have a neigbor cache entry. We won't do
	 * that for now because it requires more machinery */
	/* TODO: UNICAST RA */
	if (ll_addr_opt != NULL) {
		neigh_create_or_update_cache_entry(instance, nh_table, buf->rx_if,
						   (mnet_ether_mac_t *)ll_addr_opt->addr,
						   &ip6_header->sa);
	}

	mnet_ip6_t *ra_link_local_addr = mnet_interface_link_local_addr_get(rx_iface, 0);
	MOS_ASSERT(ra_link_local_addr != NULL);

	mnet_neigh_create_ra_pkt(ra_buf, ra_link_local_addr, buf->rx_if, NULL);

	if (mnet_punt_dev_tx(rx_ring, 1) != 0) {
		return;
	}
}

static void punt_neigh_ns(struct mctrl_instance *instance, struct mnet_punt_data *punt_port_data,
			  uint8_t i, struct mlib_buffer *buf)
{
	struct mnet_scratch *scratch = mlib_buffer_get_scratch(buf);
	struct mnet_neigh_cache_table *nh_table =
		instance->glts_store.modules[MNET_WM_NEIGH_CACHE_TABLE];
	MOS_ASSERT(nh_table != NULL);

	struct mnet_interface_table *iface_table =
		instance->glts_store.modules[MNET_WM_IFACE_TABLE];

	struct mlib_ring *rx_ring = &punt_port_data->rx_rings[i];
	MOS_ASSERT(rx_ring != NULL);

	/* Get target address */
	struct mnet_ip6_header *ip6_header = mlib_buffer_get_data(buf);

	struct mnet_neigh_options_common *common_opt_header = mlib_buffer_get_data_with_offset(
		buf, scratch->ip6_ext_hdrs.ext_upper_proto + sizeof(struct mnet_neigh_ns_hdr));

	struct mnet_neigh_options_ll_addr *ll_addr_opt = NULL;
	neigh_walk_options_and_find(common_opt_header, MNET_NEIGH_OPTIONS_TYPE_SOURCE_LL_ADDR,
				    (void **)&ll_addr_opt);

	/* Get the link-local address of the RS sender */
	struct mnet_interface *rx_iface = mnet_interface_table_get(iface_table, buf->rx_if);
	mnet_ip6_t *link_local_addr = mnet_interface_link_local_addr_get(rx_iface, 0);
	MOS_ASSERT(link_local_addr != NULL);

	struct mnet_neigh_ns_hdr *ns_header =
		mlib_buffer_get_data_with_offset(buf, scratch->ip6_ext_hdrs.ext_upper_proto);

	if (!mnet_ip6_is_unicast(ns_header->target_addr)) {
		/* VERIFY: target addr is a "valid" unicast or anycast (unicast) addr */
		return;
	}

	/* TODO: The Target Address is a unicast or anycast address for which the
      node is offering proxy service, or The Target Address is a "tentative" address on which
      Duplicate Address Detection is being performed [ADDRCONF]. */

	mnet_ip6_t *target_addr = NULL;

	/* We search if the target_addr matches any of the addr of the receieving interface */
	for (int k = 0; k < rx_iface->n_ip6_link_local_addrs; k++) {
		if (memcmp(ns_header->target_addr, mnet_interface_link_local_addr_get(rx_iface, k),
			   sizeof(mnet_ip6_t)) != 0) {
			continue;
		}

		/* Found a match */
		target_addr = &ns_header->target_addr;
		break;
	}

	if (!target_addr) /* The packet was not for us or likely miserably spoofed */
		return;

	/* Creating the NA packet */
	uint8_t send_na_unsoliticed = 0;
	if (mnet_ip6_is_unspecified(ip6_header->sa)) {

		/* VERIFY: SA = :: with SLLA option is to be rejected */
		if (ll_addr_opt)
			return;

		send_na_unsoliticed = 1;
	}

	/* Get a free buffer form the rx-punt descriptor ring */
	struct mlib_ring_desc desc;
	if (mnet_punt_dev_rx_one(rx_ring, &desc) != 1) {
		MLIB_LOG_INFO("punt_poll: could not fetch one rx "
			      "slot from rx_ring ");
		return;
	}

	struct mlib_buffer *na_buf =
		mlib_pool_get_buffer(instance->workers[mctrl_dcore_ids[i]]->pool, desc.buf_idx);
	MOS_ASSERT(buf != NULL);

	struct mnet_neigh_cache_entry *this_nh_entry = NULL;
	if (ll_addr_opt != NULL) {
		/* Store the cache in the neighbor cache entry */
		this_nh_entry = neigh_create_or_update_cache_entry(
			instance, nh_table, rx_iface->ifindex,
			(mnet_ether_mac_t *)&ll_addr_opt->addr, &ip6_header->sa);

		if (!this_nh_entry) {
			MLIB_LOG_ERR("punt_poll: NS failed to get or create nh entry");
			return;
		}
	}

	mnet_neigh_create_na_pkt(na_buf, this_nh_entry, target_addr, send_na_unsoliticed,
				 &ip6_header->sa, rx_iface->ifindex, &rx_iface->mac);

	if (mnet_punt_dev_tx(rx_ring, 1) != 0) {
		MLIB_LOG_ERR("punt_poll: couldn't tx to punt");
		return;
	}
}

/* 0 as lower bits if unchanged other returns state */
#define MNET_NEIGH_NA_FSM_MAC_UPDATE	0x80
#define MNET_NEIGH_NA_FSM_ROUTER_UPDATE 0x40
#define MNET_NEIGH_NA_FSM_STATE_MASK	0x3F

/* RFC 4861 section Appendix C: State machine for the Reachability State */
static int na_fsm_update(uint16_t previous_state, uint8_t flags, int is_ll_addr_diff)
{
	/*
	 * NEED RFC alongside for this!
	 *
	 * @RFC 4861 Sec. 7.2 5
	 *
	 * If the target's Neighbor Cache entry is in the INCOMPLETE state when the advertisement is
	 * received, one of two things happens.  If the link layer has addresses and no Target
	 * Link-Layer Address option is included, the receiving node SHOULD silently discard the
	 * received advertisement.
	 */
	if (previous_state == MNET_NEIGH_CACHE_STATE_INCOMPLETE) {
		if (is_ll_addr_diff == -1) /* No LL addr*/
			return 0;	   /* Appendix contradicts sec. 7.2.5 */

		/*
		 * - It records the link-layer address in the Neighbor Cache entry.
		 * - It sets the IsRouter flag in the cache entry based on the Router flag in the
		 * received advertisement.
		 */
		int returning_state =
			MNET_NEIGH_NA_FSM_MAC_UPDATE | MNET_NEIGH_NA_FSM_ROUTER_UPDATE;

		/*
		 * If the advertisement's Solicited flag is set, the state of the entry is set to
		 * REACHABLE; otherwise, it is set to STALE.
		 */
		if (flags & MNET_NEIGH_NA_FLAG_SOLICITED_FLAG)
			returning_state |= MNET_NEIGH_CACHE_STATE_REACHABLE;
		else
			returning_state |= MNET_NEIGH_CACHE_STATE_STALE;

		/*
		 * TODO: It sends any packets queued for the neighbor awaiting address resolution.
		 */

		return returning_state;
	}

	/*
	 * If the Override flag is clear and the supplied link-layer address differs from that in
	 * the cache, then one of two actions takes place:
	 *
	 * a. If the state of the entry is
	 * REACHABLE, set it to STALE, but do not update the entry in any other way.
	 *
	 * b. Otherwise,
	 * the received advertisement should be ignored and MUST NOT update the cache.
	 */
	if (!(flags & MNET_NEIGH_NA_FLAG_OVERRIDE_FLAG) && is_ll_addr_diff == 1) {
		if (previous_state == MNET_NEIGH_CACHE_STATE_REACHABLE)
			return MNET_NEIGH_CACHE_STATE_STALE;

		return 0;
	}

	/*
	 * If the Override flag is set, or the supplied link-layer address is the same as that in
	 * the cache, or no Target Link-Layer Address option was supplied
	 */
	if (flags & MNET_NEIGH_NA_FLAG_OVERRIDE_FLAG || is_ll_addr_diff == -1 || !is_ll_addr_diff) {

		/*
		 * The IsRouter flag in the cache entry MUST be set based on the Router flag in the
		 * received advertisement.
		 */
		int returning_state = MNET_NEIGH_NA_FSM_ROUTER_UPDATE;

		/*
		 * The link-layer address in the Target Link-Layer Address option MUST be inserted
		 * in the cache (if one is supplied and differs from the already recorded address).
		 */
		if (is_ll_addr_diff == 1)
			returning_state |= MNET_NEIGH_NA_FSM_MAC_UPDATE;

		/*
		 * If the Solicited flag is set, the state of the entry MUST be set to REACHABLE. If
		 * the Solicited flag is zero and the link- layer address was updated with a
		 * different address, the state MUST be set to STALE.  Otherwise, the entry's state
		 * remains unchanged.
		 */
		if (flags & MNET_NEIGH_NA_FLAG_SOLICITED_FLAG) {
			returning_state |= MNET_NEIGH_CACHE_STATE_REACHABLE;
		} else if (is_ll_addr_diff == 1) {
			returning_state |= MNET_NEIGH_CACHE_STATE_STALE;
		}

		/*
		 * TODO: If the urgent information indicates a change from what a node is currently
		 * using, the node should verify the reachability of the (new) path when it sends
		 * the next packet.  There is no need to update the state for unsolicited
		 * advertisements that do not change the contents of the cache
		 *
		 */

		return returning_state;
	}

	return 0;
}

static void punt_neigh_na(struct mctrl_instance *instance, struct mnet_punt_data *punt_port_data,
			  uint8_t i, struct mlib_buffer *buf)
{
	struct mnet_scratch *scratch = mlib_buffer_get_scratch(buf);
	struct mnet_neigh_cache_table *nh_table =
		instance->glts_store.modules[MNET_WM_NEIGH_CACHE_TABLE];
	MOS_ASSERT(nh_table != NULL);

	struct mlib_ring *rx_ring = &punt_port_data->rx_rings[i];
	MOS_ASSERT(rx_ring != NULL);

	/* Get target address */
	struct mnet_ip6_header *ip6_header = mlib_buffer_get_data(buf);
	if (scratch->ip6_ext_hdrs.upper_proto != MNET_IP_PROTO_ICMP6)
		return;

	/* VERIFY: Reject hop limit < 255 */
	if (ip6_header->hop_limit < 255)
		return;

	struct mnet_neigh_na_hdr *na_hdr =
		mlib_buffer_get_data_with_offset(buf, scratch->ip6_ext_hdrs.ext_upper_proto);
	struct mnet_neigh_options_common *common_opt_header = mlib_buffer_get_data_with_offset(
		buf, scratch->ip6_ext_hdrs.ext_upper_proto + sizeof(struct mnet_neigh_ns_hdr));

	/* VERIFY: Solicited NA to multicast is ignored*/
	if (mnet_ip6_is_multicast(ip6_header->da) &&
	    na_hdr->flags & MNET_NEIGH_NA_FLAG_SOLICITED_FLAG) {
		return;
	}

	struct mnet_neigh_options_ll_addr *ll_target_addr_opt = NULL;
	neigh_walk_options_and_find(common_opt_header, MNET_NEIGH_OPTIONS_TYPE_TARGET_LL_ADDR,
				    (void **)&ll_target_addr_opt);

	uint32_t nh_idx;
	struct mnet_neigh_cache_entry *cache_entry =
		neigh_cache_find(nh_table, na_hdr->target_addr, &nh_idx);
	/* VERIFY: If no cache entry exists, the advertisement should be silently discarded */
	if (!cache_entry)
		return;

	/* VERIFY: If no target ll addr supplied and cache state is INCOMPLETE */
	if (ll_target_addr_opt == NULL && cache_entry->state == MNET_NEIGH_CACHE_STATE_INCOMPLETE) {
		return;
	}

	int is_ll_addr_diff = -1; /* ll_addr doesn't exist */
	if (ll_target_addr_opt != NULL) {
		is_ll_addr_diff = memcmp(cache_entry->neigh_mac, ll_target_addr_opt->addr,
					 sizeof(mnet_ether_mac_t)) == 0
					  ? 0
					  : 1;
	}

	int result = na_fsm_update(cache_entry->state, na_hdr->flags, is_ll_addr_diff);
	uint8_t new_state = result & MNET_NEIGH_NA_FSM_STATE_MASK;
	MOS_ASSERT(new_state <= MNET_NEIGH_CACHE_STATE_DELAY);

	if (new_state) {
		cache_entry->state = new_state;
	}

	if (result & MNET_NEIGH_NA_FSM_ROUTER_UPDATE) {
		cache_entry->is_router = na_hdr->flags & MNET_NEIGH_NA_FLAG_ROUTER_FLAG ? 1 : 0;
	}

	if (result & MNET_NEIGH_NA_FSM_MAC_UPDATE) {
		/* This is the only thing that changes the adj */
		struct mnet_fib_adj_config_static new_adj_config = {
			.ether_type = MNET_ETHER_TYPE_IP6,
			.is_static_da = 1,
			.lko_index = mnet_fib_lko_table_IDX_INVALID,
			.tx_if = buf->rx_if,
		};
		memcpy(&new_adj_config.far_da, (mnet_ether_mac_t *)&ll_target_addr_opt->addr,
		       sizeof(mnet_ether_mac_t));
		memcpy(&cache_entry->neigh_mac, (mnet_ether_mac_t *)&ll_target_addr_opt->addr,
		       sizeof(mnet_ether_mac_t));

		if (mapi_adj_replace_reserved(instance->glts_store.modules, cache_entry->adj_idx,
					      &new_adj_config) != 0) {
			MLIB_LOG_ERR("punt_poll: NA failed to replace adjacency with updates");
		}
	}

	/* Arm probe timer in 30s */
	if (new_state == MNET_NEIGH_CACHE_STATE_REACHABLE ||
	    new_state == MNET_NEIGH_CACHE_STATE_STALE) {
		if (mctrl_neigh_start_probe_timer(instance, cache_entry, nh_idx,
						  MNET_NEIGH_CONST_REACHABLE_TIME_MS) != 0) {
			MLIB_LOG_ERR("punt_poll: failed to enqueue probe timer");
		}
	}
}

/* mOS recieves unsolicited RAs to create STALE entries. This behavior is not strictly specified in
 * the RFC and was left open to implementations. Learning neighbors is mOS's own implementation
 * before routing-protocols are used.
 */
static void punt_neigh_ra(struct mctrl_instance *instance, struct mnet_punt_data *punt_port_data,
			  uint8_t i, struct mlib_buffer *buf)
{

	struct mnet_scratch *scratch = mlib_buffer_get_scratch(buf);
	struct mnet_neigh_cache_table *nh_table =
		instance->glts_store.modules[MNET_WM_NEIGH_CACHE_TABLE];
	MOS_ASSERT(nh_table != NULL);

	struct mlib_ring *rx_ring = &punt_port_data->rx_rings[i];
	MOS_ASSERT(rx_ring != NULL);

	/* Get target address */
	struct mnet_ip6_header *ip6_header = mlib_buffer_get_data(buf);

	/* VERIFY: IP6 SA is link-local and upper proto is ICMPv6	 */
	if (scratch->ip6_ext_hdrs.upper_proto != MNET_IP_PROTO_ICMP6 &&
	    mnet_ip6_is_link_local(ip6_header->sa))
		return;

	/* VERIFY: Reject hop limit < 255 */
	if (ip6_header->hop_limit < 255 || !mnet_ip6_is_link_local(ip6_header->sa))
		return;

	if (buf->data_len <= sizeof(struct mnet_ip6_header) + sizeof(struct mnet_neigh_ra_hdr))
		return;

	struct mnet_neigh_options_ll_addr *ll_addr_opt = NULL;
	struct mnet_neigh_options_common *common_opt_header = mlib_buffer_get_data_with_offset(
		buf, scratch->ip6_ext_hdrs.ext_upper_proto + sizeof(struct mnet_neigh_ra_hdr));

	neigh_walk_options_and_find(common_opt_header, MNET_NEIGH_OPTIONS_TYPE_SOURCE_LL_ADDR,
				    (void **)&ll_addr_opt);

	if (!ll_addr_opt || ll_addr_opt->common.len == 0 ||
	    ll_addr_opt->common.type != MNET_NEIGH_OPTIONS_TYPE_SOURCE_LL_ADDR)
		return;

	mnet_ether_mac_t *ll_addr = &ll_addr_opt->addr;

	struct mnet_neigh_cache_entry *result_nh = neigh_create_or_update_cache_entry(
		instance, nh_table, buf->rx_if, ll_addr, &ip6_header->sa);

	if (!result_nh)
		MLIB_LOG_ERR("punt_poll: RA failed to create/update neigh cache entry");

	result_nh->is_router = 1;
}

static void punt_learn_neigh(struct mctrl_instance *instance, struct mnet_punt_data *punt_port_data,
			     uint8_t i, struct mlib_buffer *buf)
{
	struct mnet_scratch *scratch = (void *)buf->scratch;

	switch (scratch->icmp.type) {
	case MNET_ICMP6_TYPE_RS:
		punt_neigh_rs(instance, punt_port_data, i, buf);
		break;
	case MNET_ICMP6_TYPE_RA:
		punt_neigh_ra(instance, punt_port_data, i, buf);
		break;
	case MNET_ICMP6_TYPE_NA:
		punt_neigh_na(instance, punt_port_data, i, buf);
		break;
	case MNET_ICMP6_TYPE_NS:
		punt_neigh_ns(instance, punt_port_data, i, buf);
		break;
	default:
		break;
	}
}

void mctrl_punt_ring_poll(struct mctrl_instance *instance)
{
	struct mnet_interface_table *iface_table =
		instance->glts_store.modules[MNET_WM_IFACE_TABLE];
	struct mnet_interface *punt_iface =
		mnet_interface_table_get(iface_table, MNET_INTERFACE_RES_PUNT);
	struct mnet_punt_data *data = punt_iface->port;

#define MCTRL_PUNT_POLL_CCORE_MAX 32

	for (uint8_t i = 0; i < instance->n_workers; i++) {
		/* rx the dcore's tx-rings */
		struct mlib_ring *ring = &data->tx_rings[i];
		struct mlib_ring_desc descs[MCTRL_PUNT_POLL_CCORE_MAX];
		uint32_t n_got = mlib_ring_fetch(ring, (struct mlib_ring_desc *)descs,
						 MCTRL_PUNT_POLL_CCORE_MAX);

		for (uint32_t pkt_i = 0; pkt_i < n_got; pkt_i++) {
			struct mlib_buffer *buf = mlib_pool_get_buffer(
				instance->workers[mctrl_dcore_ids[i]]->pool, descs[pkt_i].buf_idx);
			struct mnet_scratch *scratch = (void *)buf->scratch;

			switch (scratch->punt_reason) {
			case MNET_PUNT_REASON_ICMP_ECHO_REPLY:
				punt_echo_reply(instance, buf);
				break;
			case MNET_PUNT_REASON_LEARN_NEIGH:
				punt_learn_neigh(instance, data, i, buf);
				break;
			case MNET_PUNT_REASON_REPORT_TO_CONTROL_PLANE:
			default:
				break;
			}
		}

		mlib_ring_ack_fetch(ring, n_got);
	}
}
