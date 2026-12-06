/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/mapi/mapi.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "mos/common.h"
#include "mos/mlib/core/log.h"
#include "mos/mnet/endian.h"
#include "mos/mnet/fib/adj.h"
#include "mos/mnet/fib/hash.h"
#include "mos/mnet/fib/lko.h"
#include "mos/mnet/fib/lpm.h"
#include "mos/mnet/interface.h"
#include "mos/mnet/mnet.h"
#include "mos/mnet/srv6/seg6.h"

extern const struct mnet_interface_backend
	__start_mnet_interface_backends[] // NOLINT(bugprone-reserved-identifier)
	__attribute__((weak));
extern const struct mnet_interface_backend
	__stop_mnet_interface_backends[] // NOLINT(bugprone-reserved-identifier)
	__attribute__((weak));

/*
 * Config indexes are pool indexes: the pools are fresh, so the i-th add returns
 * _IDX_FIRST + i. lko/adj indexes start at 1 (0 is invalid).
 *
 * References to other pools are only checked against the pool size, since the target
 * may be added later (an lko and its adj point at each other).
 */
static int idx_in_pool(uint32_t idx, uint32_t first, uint32_t n_total)
{
	return idx >= first && idx < n_total;
}

static const struct mnet_interface_backend *find_backend(const char *name)
{
	if (!name)
		return NULL;

	for (const struct mnet_interface_backend *b = __start_mnet_interface_backends;
	     b < __stop_mnet_interface_backends; b++) {
		if (strncmp(name, b->name, sizeof(b->name)) == 0)
			return b;
	}

	return NULL;
}

int mapi_iface_set(struct mlib_worker *worker, const struct mlib_interface_config *c)
{
	struct mnet_interface_table *table = worker->modules[MNET_WM_IFACE_TABLE];

	struct mnet_interface new_iface = {
		.mtu = c->mtu,
		/* Shallow; addresses stay owned by config */
		.ip6_addrs = c->ip6_addrs,
		.prefixes = c->prefixes,
		.n_ip6_addrs = c->n_ip6_addrs,
		.type = c->type,
	};
	memcpy(new_iface.mac, c->mac, sizeof(new_iface.mac));
	if (c->name)
		snprintf(new_iface.name, sizeof(new_iface.name), "%s", c->name);

	int res = mnet_interface_table_set(table, c->ifindex, &new_iface);
	if (res != 0) {
		MLIB_LOG_ERR("interface %u: can't use this ifindex: %d", c->ifindex, res);
		return res;
	}

	/* port_open gets the slot, not new_iface: backends may keep the pointer */
	struct mnet_interface *iface = mnet_interface_table_get(table, c->ifindex);
	if (iface->type != MNET_INTERFACE_TYPE_PORT)
		return 0;

	iface->backend = find_backend(c->backend);
	if (!iface->backend) {
		MLIB_LOG_ERR("interface %u: unknown backend '%s'", c->ifindex,
			     c->backend ? c->backend : "(null)");
		return -ENOENT;
	}

	res = iface->backend->port_open(iface, c->backend_args, worker->pool, &iface->port);
	if (res != 0) {
		MLIB_LOG_ERR("interface %u: %s port_open failed: %d", c->ifindex,
			     iface->backend->name, res);
		iface->port = NULL;
		return res;
	}

	return 0;
}

int mapi_lko_add(struct mlib_worker *worker, const struct mnet_fib_lko_config_static *c)
{
	struct mnet_fib_lko_pool *pool = worker->modules[MNET_WM_LKO_TABLE];
	struct mnet_fib_adj_pool *adj_pool = worker->modules[MNET_WM_ADJ_TABLE];

	if (c->next_type == MNET_FIB_LKO_ADJ &&
	    !idx_in_pool(c->index, mnet_fib_adj_pool_IDX_FIRST, adj_pool->n_total)) {
		MLIB_LOG_ERR("lko: adj index %u out of range", c->index);
		return -EINVAL;
	}

	int idx = mnet_fib_lko_pool_alloc(pool);
	if (idx < 0)
		return idx;

	struct mnet_fib_lko *lko = mnet_fib_lko_pool_get(pool, (uint32_t)idx);
	lko->index = c->index;
	lko->next_type = c->next_type;

	return idx;
}

/* After the lko is added: parent_lko is a copy, so the lko must be final */
int mapi_adj_add(struct mlib_worker *worker, const struct mnet_fib_adj_config_static *c)
{
	struct mnet_fib_adj_pool *pool = worker->modules[MNET_WM_ADJ_TABLE];
	struct mnet_fib_lko_pool *lko_pool = worker->modules[MNET_WM_LKO_TABLE];
	struct mnet_interface_table *iface_table = worker->modules[MNET_WM_IFACE_TABLE];

	if (!idx_in_pool(c->lko_index, mnet_fib_lko_pool_IDX_FIRST, lko_pool->n_total)) {
		MLIB_LOG_ERR("adj: lko_index %u out of range", c->lko_index);
		return -EINVAL;
	}

	struct mnet_interface *iface = mnet_interface_table_get(iface_table, c->tx_if);
	if (!iface) {
		MLIB_LOG_ERR("adj: no interface with tx_if %u", c->tx_if);
		return -EINVAL;
	}

	int idx = mnet_fib_adj_pool_alloc(pool);
	if (idx < 0)
		return idx;

	struct mnet_fib_adj *adj = mnet_fib_adj_pool_get(pool, (uint32_t)idx);
	struct mnet_fib_lko *lko = mnet_fib_lko_pool_get(lko_pool, c->lko_index);

	struct mnet_ethernet_header hdr = {.ether_type = c->ether_type};
	memcpy(&hdr.sa, iface->mac, sizeof(mnet_ether_mac_t));
	if (c->is_static_da) {
		lko->next_type = MNET_FIB_LKO_ADJ;
		memcpy(&hdr.da, c->far_da, sizeof(mnet_ether_mac_t));
		memcpy(adj->dst_mac, c->far_da, sizeof(mnet_ether_mac_t));
	} else {
		lko->next_type = MNET_FIB_LKO_GLEAN;
	}

	adj->tx_if = c->tx_if;
	adj->parent_lko = c->lko_index;
	adj->ref_count = c->ref_count;
	adj->rewrite = hdr;

	return idx;
}

int mapi_route_add(struct mlib_worker *worker, const struct mnet_fib_route_config_static *c)
{
	struct mnet_fib_lpm_hash_table *table = worker->modules[MNET_WM_ROUTE_TABLE];
	struct mnet_fib_lko_pool *lko_pool = worker->modules[MNET_WM_LKO_TABLE];

	if (!idx_in_pool(c->lko_index, mnet_fib_lko_pool_IDX_FIRST, lko_pool->n_total)) {
		MLIB_LOG_ERR("route: lko_index %u out of range", c->lko_index);
		return -EINVAL;
	}
	if (c->prefix_length > 128) {
		MLIB_LOG_ERR("route: prefix length %u > 128", c->prefix_length);
		return -EINVAL;
	}

	uint64_t hi, lo;
	mnet_ip6_mask(&hi, &lo, c->ip6, c->prefix_length);
	uint64_t meta = mnet_fib_lpm_gen_meta(c->fib_index, c->prefix_length);
	uint32_t key = mnet_fib_hash_gen(MNET_FIB_HASH_SEED, &meta, &hi, &lo);

	int res = mnet_fib_lpm_insert_into_bucket(table, key, meta, hi, lo, c->lko_index);
	if (res != 0) {
		MLIB_LOG_ERR("route: insert failed: %d", res);
		return res;
	}

	return 0;
}

int mapi_seg6_local_add(struct mlib_worker *worker, const struct mnet_fib_seg6_config_static *c)
{
	struct mnet_fib_seg6_local_pool *pool = worker->modules[MNET_WM_SEG6_LOCAL_TABLE];
	struct mnet_fib_adj_pool *adj_pool = worker->modules[MNET_WM_ADJ_TABLE];

	if (c->behavior == MNET_SEG6_LOCAL_END_X &&
	    !idx_in_pool(c->adj_index, mnet_fib_adj_pool_IDX_FIRST, adj_pool->n_total)) {
		MLIB_LOG_ERR("seg6 local: adj_index %u out of range", c->adj_index);
		return -EINVAL;
	}

	int idx = mnet_fib_seg6_local_pool_alloc(pool);
	if (idx < 0)
		return idx;

	struct mnet_fib_seg6_local_entry *s_entry = mnet_fib_seg6_local_pool_get(pool, idx);
	s_entry->behavior = c->behavior;
	s_entry->adj_idx = c->adj_index;
	s_entry->vrf_idx = c->vrf_index;

	return idx;
}

static void configure_srh_for_encap(struct mnet_ip6_hdr_ext_srh *srh_hdr,
				    struct mnet_fib_seg6_encap_entry *e,
				    const struct mnet_fib_seg6_encap_config_static *c, uint8_t red)
{

	srh_hdr->last_entry = c->n_sids - (red + 1);
	srh_hdr->routing_hdr.hdr_ext_len =
		((sizeof(struct mnet_ip6_hdr_ext_srh) + (c->n_sids - red) * sizeof(mnet_ip6_t)) /
		 8) -
		1;

	/* Write the SRH header*/
	memcpy(e->rewrite_hdr + sizeof(struct mnet_ip6_header), srh_hdr,
	       sizeof(struct mnet_ip6_hdr_ext_srh));
	/* Write the SIDs*/
	// memcpy(e->rewrite_hdr + sizeof(struct mnet_ip6_header) +
	//	       sizeof(struct mnet_ip6_hdr_ext_srh),
	//        c->sids, sizeof(mnet_ip6_t) * (c->n_sids - red));

	void *sid_ptr = e->rewrite_hdr + sizeof(struct mnet_ip6_header) +
			sizeof(struct mnet_ip6_hdr_ext_srh);
	for (int i = c->n_sids - 1; i >= red; i--) {
		memcpy(sid_ptr, (mnet_ip6_t *)c->sids + i, sizeof(mnet_ip6_t));
		sid_ptr += sizeof(mnet_ip6_t);
	}

	e->rewrite_hdr_size +=
		sizeof(struct mnet_ip6_hdr_ext_srh) + sizeof(mnet_ip6_t) * (c->n_sids - red);
}

int mapi_seg6_encap_add(struct mlib_worker *worker,
			const struct mnet_fib_seg6_encap_config_static *c)
{
	struct mnet_fib_seg6_encap_pool *pool = worker->modules[MNET_WM_SEG6_ENCAP_TABLE];

	if (c->n_sids < 1) {
		MLIB_LOG_ERR("encap route must have at least one segment");
		return -EINVAL;
	}

	if ((sizeof(struct mnet_ip6_header) + sizeof(struct mnet_ip6_hdr_ext_srh) +
	     c->n_sids * sizeof(mnet_ip6_t)) > MNET_SEG6_ENCAP_REWRITE_MAX_SIZE) {
		MLIB_LOG_ERR("too many segments in encap route");
		return -EINVAL;
	}

	int idx = mnet_fib_seg6_encap_pool_alloc(pool);
	if (idx < 0)
		return idx;

	struct mnet_fib_seg6_encap_entry *e = mnet_fib_seg6_encap_pool_get(pool, idx);
	e->behavior = c->behavior;
	e->n_sids = c->n_sids;

	struct mnet_ip6_header ip6_hdr = {0};
	memcpy(&ip6_hdr.sa, c->encap_sa, sizeof(mnet_ip6_t));
	memcpy(&ip6_hdr.da, c->sids, sizeof(mnet_ip6_t));
	ip6_hdr.hop_limit = 255;
	ip6_hdr.labels = mos_htonl(0x60000000); /* Overwritten by worker */
	ip6_hdr.payload_len = 0;		/* Overwritten by worker */
	ip6_hdr.next_hdr = MNET_IP6_EXT_PROTO_ROUTING;

	struct mnet_ip6_hdr_ext_srh srh_hdr = {0};
	srh_hdr.routing_hdr.next_hdr = MNET_IP_PROTO_IP6;
	srh_hdr.routing_hdr.routing_type = MNET_IP6_ROUTING_TYPE_SRH;
	srh_hdr.routing_hdr.segments_left = c->n_sids - 1;

	srh_hdr.flags = 0;
	srh_hdr.tag = 0;

	e->rewrite_hdr_size = sizeof(struct mnet_ip6_header);
	switch (e->behavior) {
	case MNET_SEG6_ENCAPS_H:
		configure_srh_for_encap(&srh_hdr, e, c, 0);
		break;
	case MNET_SEG6_ENCAPS_H_RED:
		/* H.Encaps.Red with 1 segment is to be dropped */
		if (c->n_sids > 1) {
			configure_srh_for_encap(&srh_hdr, e, c, 1);
		} else {
			ip6_hdr.next_hdr = MNET_IP_PROTO_IP6;
		}
		break;
	case MNET_SEG6_ENCAPS_H_L2_RED:
	case MNET_SEG6_ENCAPS_H_L2:
	default:
		MLIB_LOG_ERR("unsupported encap type");
	}

	memcpy(&e->rewrite_hdr, &ip6_hdr, sizeof(struct mnet_ip6_header));

	return idx;
}

static int apply_config(struct mlib_worker *worker)
{
	const struct mos_config *config = worker->config;
	if (!config) {
		MLIB_LOG_ERR("config is NULL");
		return -EINVAL;
	}

	/* A failed hook doesn't stop the worker, so mnet's tables may be missing */
	if (!worker->modules[MNET_WM_LKO_TABLE] || !worker->modules[MNET_WM_ADJ_TABLE] ||
	    !worker->modules[MNET_WM_ROUTE_TABLE] || !worker->modules[MNET_WM_IFACE_TABLE] ||
	    !worker->modules[MNET_WM_SEG6_LOCAL_TABLE] ||
	    !worker->modules[MNET_WM_SEG6_ENCAP_TABLE]) {
		MLIB_LOG_ERR("mnet tables are not allocated");
		return -EINVAL;
	}

	int res;
	for (uint32_t i = 0; i < config->n_interfaces; i++) {
		if ((res = mapi_iface_set(worker, &config->interfaces[i])) < 0)
			return res;
	}
	for (uint32_t i = 0; i < config->n_static_lkos; i++) {
		if ((res = mapi_lko_add(worker, &config->static_lkos[i])) < 0)
			return res;
	}
	for (uint32_t i = 0; i < config->n_static_adjs; i++) {
		if ((res = mapi_adj_add(worker, &config->static_adjs[i])) < 0)
			return res;
	}
	for (uint32_t i = 0; i < config->n_static_routes; i++) {
		if ((res = mapi_route_add(worker, &config->static_routes[i])) < 0)
			return res;
	}
	for (uint32_t i = 0; i < config->n_static_seg6_routes; i++) {
		if ((res = mapi_seg6_local_add(worker, &config->static_seg6_routes[i])) < 0)
			return res;
	}
	for (uint32_t i = 0; i < config->n_static_seg6_encap_routes; i++) {
		if ((res = mapi_seg6_encap_add(worker, &config->static_seg6_encap_routes[i])) < 0)
			return res;
	}

	return 0;
}

MLIB_WORKER_INIT_FUNCTION(mapi_config) = {
	.init = apply_config,
	.name = "mapi_apply_config",
	.hook = MLIB_WORKER_INIT_HOOK_PRE_PASS,
};
