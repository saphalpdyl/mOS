/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/net/mnet.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mos/common.h"
#include "mos/config.h"
#include "mos/lib/core/buffer_pool.h"
#include "mos/lib/core/log.h"
#include "mos/lib/graph/worker.h"
#include "mos/net/fib/adj.h"
#include "mos/net/fib/hash.h"
#include "mos/net/fib/lko.h"
#include "mos/net/fib/lpm.h"
#include "mos/net/interface.h"
#include "mos/net/scratch/scratch.h"
#include "mos/net/srv6/seg6.h"

extern const struct mnet_interface_backend
	__start_mnet_interface_backends[] // NOLINT(bugprone-reserved-identifier)
	__attribute__((weak));
extern const struct mnet_interface_backend
	__stop_mnet_interface_backends[] // NOLINT(bugprone-reserved-identifier)
	__attribute__((weak));

/*
 * Static config indexes are pool indexes: the pools are fresh, so the i-th alloc
 * returns _IDX_FIRST + i. lko/adj indexes start at 1 (0 is invalid); interface
 * indexes start at 0 and must equal their ifindex.
 */

static __mos_always_inline int idx_in_range(uint32_t idx, uint32_t first, uint32_t n)
{
	return idx >= first && idx - first < n;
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

/* Closes every opened port; safe on a partly filled pool */
static void close_ports(struct mnet_interface_pool *pool)
{
	for (uint32_t idx = 0; idx < pool->n_total - pool->n_free; idx++) {
		struct mnet_interface *iface = mnet_interface_pool_get(pool, idx);
		if (iface->backend && iface->port) {
			iface->backend->port_close(iface->port);
			iface->port = NULL;
		}
	}
}

static int copy_interfaces(struct mnet_interface_pool *pool, struct mlib_pool *buf_pool,
			   const struct mos_config *config)
{
	for (uint32_t i = 0; i < config->n_interfaces; i++) {
		const struct mlib_interface_config *c = &config->interfaces[i];

		int idx = mnet_interface_pool_alloc(pool);
		if (idx < 0)
			return idx;
		if ((uint32_t)idx != c->ifindex) {
			MLIB_LOG_ERR("interface %u: ifindex %u must equal its position", i,
				     c->ifindex);
			return -EINVAL;
		}

		struct mnet_interface *iface = mnet_interface_pool_get(pool, (uint32_t)idx);

		iface->ifindex = c->ifindex;
		iface->mtu = c->mtu;
		memcpy(iface->mac, c->mac, sizeof(iface->mac));
		/* Shallow; addresses stay owned by config */
		iface->ip6_addrs = c->ip6_addrs;
		iface->prefixes = c->prefixes;
		iface->n_ip6_addrs = c->n_ip6_addrs;

		if (c->name)
			snprintf(iface->name, sizeof(iface->name), "%s", c->name);
		iface->type = c->type;

		if (iface->type != MNET_INTERFACE_TYPE_PORT)
			continue;

		iface->backend = find_backend(c->backend);
		if (!iface->backend) {
			MLIB_LOG_ERR("interface %u: unknown backend '%s'", c->ifindex,
				     c->backend ? c->backend : "(null)");
			return -ENOENT;
		}

		int res = iface->backend->port_open(iface, c->backend_args, buf_pool,
						   &iface->port);
		if (res != 0) {
			MLIB_LOG_ERR("interface %u: %s port_open failed: %d", c->ifindex,
				     iface->backend->name, res);
			iface->port = NULL;
			return res;
		}
	}

	return 0;
}

static int copy_lkos(struct mnet_fib_lko_pool *pool, const struct mos_config *config)
{
	for (uint32_t i = 0; i < config->n_static_lkos; i++) {
		const struct mnet_fib_lko_config_static *c = &config->static_lkos[i];
		if (c->next_type == MNET_FIB_LKO_ADJ &&
		    !idx_in_range(c->index, mnet_fib_adj_pool_IDX_FIRST, config->n_static_adjs)) {
			MLIB_LOG_ERR("static lko %u: adj index %u out of range", i, c->index);
			return -EINVAL;
		}

		int idx = mnet_fib_lko_pool_alloc(pool);
		if (idx < 0)
			return idx;

		struct mnet_fib_lko *lko = mnet_fib_lko_pool_get(pool, (uint32_t)idx);

		lko->index = c->index;
		lko->next_type = c->next_type;
	}

	return 0;
}

/* After copy_lkos: parent_lko is a copy, so the lko must be final */
static int copy_adjs(struct mnet_fib_adj_pool *pool, struct mnet_fib_lko_pool *lko_pool,
		     struct mnet_interface_pool *iface_pool, const struct mos_config *config)
{
	for (uint32_t i = 0; i < config->n_static_adjs; i++) {
		const struct mnet_fib_adj_config_static *c = &config->static_adjs[i];
		if (!idx_in_range(c->lko_index, mnet_fib_lko_pool_IDX_FIRST,
				  config->n_static_lkos)) {
			MLIB_LOG_ERR("static adj %u: lko_index %u out of range", i, c->lko_index);
			return -EINVAL;
		}
		if (!idx_in_range(c->tx_if, mnet_interface_pool_IDX_FIRST, config->n_interfaces)) {
			MLIB_LOG_ERR("static adj %u: tx_if %u out of range", i, c->tx_if);
			return -EINVAL;
		}

		int idx = mnet_fib_adj_pool_alloc(pool);
		if (idx < 0)
			return idx;

		struct mnet_fib_adj *adj = mnet_fib_adj_pool_get(pool, (uint32_t)idx);
		adj->tx_if = c->tx_if;
		struct mnet_interface *iface = mnet_interface_pool_get(iface_pool, adj->tx_if);
		if (!iface) {
			MLIB_LOG_ERR("tx_if does not have a corresponding interface");
			return -EINVAL;
		}

		struct mnet_fib_lko *lko = mnet_fib_lko_pool_get(lko_pool, c->lko_index);
		if (!lko) {
			MLIB_LOG_ERR("lko_index does not have a corresponding LKO");
			return -EINVAL;
		}

		struct mnet_ethernet_header hdr = {.ether_type = c->ether_type};
		memcpy(&hdr.sa, iface->mac, sizeof(mnet_ether_mac_t));
		if (c->is_static_da) {
			lko->next_type = MNET_FIB_LKO_ADJ;
			memcpy(&hdr.da, c->far_da, sizeof(mnet_ether_mac_t));
			memcpy(adj->dst_mac, c->far_da, sizeof(mnet_ether_mac_t));
		} else {
			lko->next_type = MNET_FIB_LKO_GLEAN;
		}

		adj->parent_lko = c->lko_index;
		adj->ref_count = c->ref_count;
		adj->rewrite = hdr;
	}

	return 0;
}

static int copy_seg6_local_endpoints(struct mnet_fib_seg6_local_pool *pool,
				     struct mos_config *config)
{
	for (uint32_t i = 0; i < config->n_static_seg6_routes; i++) {
		const struct mnet_fib_seg6_config_static *c = &config->static_seg6_routes[i];
		if (c->behavior == MNET_SEG6_LOCAL_END_X) {
			if (!idx_in_range(c->adj_index, mnet_fib_adj_pool_IDX_FIRST,
					  config->n_static_adjs)) {
				MLIB_LOG_ERR("static route %u: adj_index %u out of range", i,
					     c->adj_index);
				return -EINVAL;
			}
		}

		int idx = mnet_fib_seg6_local_pool_alloc(pool);
		if (idx < 0)
			return idx;

		struct mnet_fib_seg6_local_entry *s_entry = mnet_fib_seg6_local_pool_get(pool, idx);
		s_entry->behavior = c->behavior;
		s_entry->adj_idx = c->adj_index;
		s_entry->vrf_idx = c->vrf_index;
	}

	return 0;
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

static int copy_seg6_local_encap_behavior(struct mnet_fib_seg6_encap_pool *pool,
					  struct mos_config *config)
{
	for (uint32_t i = 0; i < config->n_static_seg6_encap_routes; i++) {
		const struct mnet_fib_seg6_encap_config_static *c =
			&config->static_seg6_encap_routes[i];

		int idx = mnet_fib_seg6_encap_pool_alloc(pool);
		if (idx < 0)
			return idx;

		struct mnet_fib_seg6_encap_entry *e = mnet_fib_seg6_encap_pool_get(pool, idx);
		e->behavior = c->behavior;
		e->n_sids = c->n_sids;

		// Construct pkt
		if (c->n_sids < 1) {
			MLIB_LOG_ERR("encap route must have at least one segment");
			return -EINVAL;
		}

		if ((sizeof(struct mnet_ip6_header) + sizeof(struct mnet_ip6_hdr_ext_srh) +
		     c->n_sids * sizeof(mnet_ip6_t)) > MNET_SEG6_ENCAP_REWRITE_MAX_SIZE) {
			MLIB_LOG_ERR("too many segments in encap route");
			return -EINVAL;
		}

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
	}

	return 0;
}

static int copy_routes(struct mnet_fib_lpm_hash_table *table, const struct mos_config *config)
{
	for (uint32_t i = 0; i < config->n_static_routes; i++) {
		const struct mnet_fib_route_config_static *c = &config->static_routes[i];
		if (!idx_in_range(c->lko_index, mnet_fib_lko_pool_IDX_FIRST,
				  config->n_static_lkos)) {
			MLIB_LOG_ERR("static route %u: lko_index %u out of range", i, c->lko_index);
			return -EINVAL;
		}
		if (c->prefix_length > 128) {
			MLIB_LOG_ERR("static route %u: prefix length %u > 128", i,
				     c->prefix_length);
			return -EINVAL;
		}

		uint64_t hi, lo;
		mnet_ip6_mask(&hi, &lo, c->ip6, c->prefix_length);
		uint64_t meta = mnet_fib_lpm_gen_meta(c->fib_index, c->prefix_length);
		uint32_t key = mnet_fib_hash_gen(MNET_FIB_HASH_SEED, &meta, &hi, &lo);

		int res = mnet_fib_lpm_insert_into_bucket(table, key, meta, hi, lo, c->lko_index);
		if (res != 0) {
			MLIB_LOG_ERR("static route %u: insert failed: %d", i, res);
			return res;
		}
	}

	return 0;
}

static void free_tables(struct mnet_fib_lko_pool *lko_pool, struct mnet_fib_adj_pool *adj_pool,
			struct mnet_interface_pool *iface_pool,
			struct mnet_fib_lpm_hash_table *hash_table,
			struct mnet_fib_seg6_local_pool *seg6_pool,
			struct mnet_fib_seg6_encap_pool *seg6_encap_pool)
{
	if (lko_pool) {
		mnet_fib_lko_pool_destroy(lko_pool);
		free(lko_pool);
	}
	if (adj_pool) {
		mnet_fib_adj_pool_destroy(adj_pool);
		free(adj_pool);
	}
	if (iface_pool) {
		close_ports(iface_pool);
		mnet_interface_pool_destroy(iface_pool);
		free(iface_pool);
	}
	if (hash_table) {
		mnet_fib_lpm_hash_table_free(hash_table);
		free(hash_table);
	}

	if (seg6_pool) {
		mnet_fib_seg6_local_pool_destroy(seg6_pool);
		free(seg6_pool);
	}

	if (seg6_encap_pool) {
		mnet_fib_seg6_encap_pool_destroy(seg6_encap_pool);
		free(seg6_encap_pool);
	}
}

static int init(struct mlib_worker *worker)
{
	struct mos_config *config = worker->config;
	if (!config) {
		MLIB_LOG_ERR("config is NULL ");
		return -EINVAL;
	}

	struct mnet_fib_lko_pool *lko_pool = calloc(1, sizeof(*lko_pool));
	struct mnet_fib_adj_pool *adj_pool = calloc(1, sizeof(*adj_pool));
	struct mnet_interface_pool *iface_pool = calloc(1, sizeof(*iface_pool));
	struct mnet_fib_seg6_local_pool *seg6_pool = calloc(1, sizeof(*seg6_pool));
	struct mnet_fib_seg6_encap_pool *seg6_encap_pool = calloc(1, sizeof(*seg6_encap_pool));
	/* 64B-aligned struct; sizeof is already a multiple of 64 */
	struct mnet_fib_lpm_hash_table *hash_table =
		aligned_alloc(MLIB_CACHE_LINE_SIZE, sizeof(*hash_table));

	int res = -ENOMEM;
	if (!lko_pool || !adj_pool || !iface_pool || !hash_table || !seg6_pool) {
		/* destroy() on a zeroed pool is a no-op; the table needs zeroing first */
		if (hash_table)
			memset(hash_table, 0, sizeof(*hash_table));
		goto fail;
	}

	if ((res = mnet_fib_lpm_hash_table_init(hash_table)) != 0 ||
	    (res = mnet_fib_lko_pool_init(lko_pool, MNET_FIB_LKO_MAX_N)) != 0 ||
	    (res = mnet_fib_adj_pool_init(adj_pool, MNET_FIB_ADJ_MAX_N)) != 0 ||
	    (res = mnet_interface_pool_init(iface_pool, MNET_MAX_INTERFACES)) != 0 ||
	    (res = mnet_fib_seg6_local_pool_init(seg6_pool, MNET_FIB_SEG6_MAX_N)) != 0 ||
	    (res = mnet_fib_seg6_encap_pool_init(seg6_encap_pool, MNET_FIB_SEG6_MAX_N)) != 0)
		goto fail;

	if ((res = copy_interfaces(iface_pool, worker->pool, config)) != 0 ||
	    (res = copy_lkos(lko_pool, config)) != 0 ||
	    (res = copy_adjs(adj_pool, lko_pool, iface_pool, config)) != 0 ||
	    (res = copy_routes(hash_table, config)) != 0 ||
	    (res = copy_seg6_local_endpoints(seg6_pool, config)) != 0 ||
	    (res = copy_seg6_local_encap_behavior(seg6_encap_pool, config)) != 0)
		goto fail;

	worker->modules[MNET_WM_LKO_TABLE] = lko_pool;
	worker->modules[MNET_WM_ADJ_TABLE] = adj_pool;
	worker->modules[MNET_WM_ROUTE_TABLE] = hash_table;
	worker->modules[MNET_WM_IFACE_TABLE] = iface_pool;
	worker->modules[MNET_WM_SEG6_LOCAL_TABLE] = seg6_pool;
	worker->modules[MNET_WM_SEG6_ENCAP_TABLE] = seg6_encap_pool;

	return 0;

fail:
	MLIB_LOG_ERR("failed to init mnet");
	free_tables(lko_pool, adj_pool, iface_pool, hash_table, seg6_pool, seg6_encap_pool);
	return res;
}

static int deinit(struct mlib_worker *worker)
{
	struct mnet_fib_lko_pool *lko_pool = worker->modules[MNET_WM_LKO_TABLE];
	struct mnet_fib_adj_pool *adj_pool = worker->modules[MNET_WM_ADJ_TABLE];
	struct mnet_fib_lpm_hash_table *route_table = worker->modules[MNET_WM_ROUTE_TABLE];
	struct mnet_interface_pool *iface_pool = worker->modules[MNET_WM_IFACE_TABLE];
	struct mnet_fib_seg6_local_pool *seg6_pool = worker->modules[MNET_WM_SEG6_LOCAL_TABLE];
	struct mnet_fib_seg6_encap_pool *seg6_encap_pool =
		worker->modules[MNET_WM_SEG6_ENCAP_TABLE];

	free_tables(lko_pool, adj_pool, iface_pool, route_table, seg6_pool, seg6_encap_pool);
	return 0;
}

static int set_pool_scratch(struct mlib_worker *worker)
{
	if (!worker->pool) {
		MLIB_LOG_ERR("worker pool is not allocated");
		return -EINVAL;
	}

	/* adj_idx and lko_idx consider 0 as a value, pool stores this template and copy's it when
	 * initing a buffer*/
	struct mnet_scratch *scr = malloc(MLIB_BUF_SCRATCH_SIZE);
	memset(scr, 0, sizeof(struct mnet_scratch));
	scr->adj_idx = mnet_fib_adj_pool_IDX_INVALID;
	scr->seg6_idx = mnet_fib_seg6_local_pool_IDX_INVALID;
	worker->pool->scratch_tmpl = scr;

	return 0;
}

MLIB_WORKER_INIT_FUNCTION(mnet_scratch_template_set) = {
	.name = "mnet_scratch_template_set",
	.init = set_pool_scratch,
	.hook = MLIB_WORKER_INIT_HOOK_PRE_PASS,
};

MLIB_WORKER_INIT_FUNCTION(mnet) = {
	.init = init,
	.name = "mnet_init",
	.hook = MLIB_WORKER_INIT_HOOK_PRE_PASS,
};

MLIB_WORKER_INIT_FUNCTION(mnet_deinit) = {
	.init = deinit,
	.name = "mnet_deinit",
	.hook = MLIB_WORKER_DEINIT_HOOK_POST_FREE,
};