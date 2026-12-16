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

/* Refs whatever an lko of this type points at; types that point nowhere return 0 */
static int lko_target_ref(void **modules, uint16_t next_type, uint32_t index)
{
	switch (next_type) {
	case MNET_FIB_LKO_ADJ:
		return mnet_fib_adj_table_ref(modules[MNET_WM_ADJ_TABLE], index);
	case MNET_FIB_LKO_LOCALSID:
	case MNET_FIB_LKO_LOCALSID_DECAP:
		return mnet_fib_seg6_local_table_ref(modules[MNET_WM_SEG6_LOCAL_TABLE], index);
	case MNET_FIB_LKO_SR_POLICY:
		return mnet_fib_seg6_encap_table_ref(modules[MNET_WM_SEG6_ENCAP_TABLE], index);
	default:
		return 0;
	}
}

static int lko_target_unref(void **modules, uint16_t next_type, uint32_t index)
{
	switch (next_type) {
	case MNET_FIB_LKO_ADJ:
		return mnet_fib_adj_table_unref(modules[MNET_WM_ADJ_TABLE], index);
	case MNET_FIB_LKO_LOCALSID:
	case MNET_FIB_LKO_LOCALSID_DECAP:
		return mnet_fib_seg6_local_table_unref(modules[MNET_WM_SEG6_LOCAL_TABLE], index);
	case MNET_FIB_LKO_SR_POLICY:
		return mnet_fib_seg6_encap_table_unref(modules[MNET_WM_SEG6_ENCAP_TABLE], index);
	default:
		return 0;
	}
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

int mapi_iface_set(void **modules, struct mlib_pool *pool, const struct mlib_interface_config *c)
{
	struct mnet_interface_table *table = modules[MNET_WM_IFACE_TABLE];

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

	res = iface->backend->port_open(iface, c->backend_args, pool, &iface->port);
	if (res != 0) {
		MLIB_LOG_ERR("interface %u: %s port_open failed: %d", c->ifindex,
			     iface->backend->name, res);
		iface->port = NULL;
		return res;
	}

	return 0;
}

static int lko_write(void **modules, uint32_t slot, const struct mnet_fib_lko_config_static *c,
		     int replace)
{
	struct mnet_fib_lko_table *table = modules[MNET_WM_LKO_TABLE];

	if (c->next_type >= MNET_FIB_LKO_N_TYPES) {
		MLIB_LOG_ERR("lko %u: unknown type %u", slot, c->next_type);
		return -EINVAL;
	}

	/* Saved before the overwrite, to unref what the slot pointed at */
	struct mnet_fib_lko old;
	int res = mnet_fib_lko_table_get(table, slot, &old);
	int had_old = res == 0;

	struct mnet_fib_lko old_lko = had_old ? old : (struct mnet_fib_lko){0};

	res = lko_target_ref(modules, c->next_type, c->index);
	if (res != 0) {
		MLIB_LOG_ERR("lko %u: nothing to point at (type %u, index %u)", slot, c->next_type,
			     c->index);
		return res;
	}

	struct mnet_fib_lko lko = {
		.index = c->index,
		.next_type = c->next_type,
	};

	res = replace ? mnet_fib_lko_table_replace(table, slot, lko)
		      : mnet_fib_lko_table_set(table, slot, lko);
	if (res != 0) {
		lko_target_unref(modules, c->next_type, c->index);
		return res;
	}

	if (had_old)
		lko_target_unref(modules, old_lko.next_type, old_lko.index);

	return 0;
}

static int adj_write(void **modules, uint32_t slot, const struct mnet_fib_adj_config_static *c,
		     int replace)
{
	struct mnet_fib_adj_table *table = modules[MNET_WM_ADJ_TABLE];
	struct mnet_interface_table *iface_table = modules[MNET_WM_IFACE_TABLE];

	struct mnet_interface *iface = mnet_interface_table_get(iface_table, c->tx_if);
	if (!iface) {
		MLIB_LOG_ERR("adj %u: no interface with tx_if %u", slot, c->tx_if);
		return -EINVAL;
	}

	struct mnet_fib_adj adj = {
		.tx_if = c->tx_if,
		.parent_lko = c->lko_index,
	};

	struct mnet_ethernet_header hdr = {.ether_type = c->ether_type};
	memcpy(&hdr.sa, iface->mac, sizeof(mnet_ether_mac_t));
	if (c->is_static_da) {
		memcpy(&hdr.da, c->far_da, sizeof(mnet_ether_mac_t));
		memcpy(adj.dst_mac, c->far_da, sizeof(mnet_ether_mac_t));
	}
	adj.rewrite = hdr;

	return replace ? mnet_fib_adj_table_replace(table, slot, adj)
		       : mnet_fib_adj_table_set(table, slot, adj);
}

int mapi_route_add(void **modules, const struct mnet_fib_route_config_static *c)
{
	struct mnet_fib_lpm_hash_table *table = modules[MNET_WM_ROUTE_TABLE];
	struct mnet_fib_lko_table *lko_table = modules[MNET_WM_LKO_TABLE];

	if (c->prefix_length > 128) {
		MLIB_LOG_ERR("route: prefix length %u > 128", c->prefix_length);
		return -EINVAL;
	}

	uint64_t hi, lo;
	mnet_ip6_mask(&hi, &lo, c->ip6, c->prefix_length);
	uint64_t meta = mnet_fib_lpm_gen_meta(c->fib_index, c->prefix_length);
	uint32_t key = mnet_fib_hash_gen(MNET_FIB_HASH_SEED, &meta, &hi, &lo);

	/* Adding an existing route moves it to the new lko */
	uint32_t old_lko_index;
	mnet_fib_lpm_search_in_bucket(table, &old_lko_index, key, meta, hi, lo);

	int res = mnet_fib_lko_table_ref(lko_table, c->lko_index);
	if (res != 0) {
		MLIB_LOG_ERR("route: no lko at lko_index %u", c->lko_index);
		return res;
	}

	res = mnet_fib_lpm_insert_into_bucket(table, key, meta, hi, lo, c->lko_index);
	if (res != 0) {
		MLIB_LOG_ERR("route: insert failed: %d", res);
		mnet_fib_lko_table_unref(lko_table, c->lko_index);
		return res;
	}

	if (old_lko_index != mnet_fib_lko_table_IDX_INVALID)
		mnet_fib_lko_table_unref(lko_table, old_lko_index);

	return 0;
}

static int seg6_local_write(void **modules, uint32_t slot,
			    const struct mnet_fib_seg6_config_static *c, int replace)
{
	struct mnet_fib_seg6_local_table *table = modules[MNET_WM_SEG6_LOCAL_TABLE];
	struct mnet_fib_adj_table *adj_table = modules[MNET_WM_ADJ_TABLE];

	/* Saved before the overwrite, to unref the adj an End.X pointed at */
	struct mnet_fib_seg6_local_entry old;
	int res = mnet_fib_seg6_local_table_get(table, slot, &old);
	uint32_t old_adj = (res == 0 && old.behavior == MNET_SEG6_LOCAL_END_X)
				   ? old.adj_idx
				   : mnet_fib_adj_table_IDX_INVALID;

	if (c->behavior == MNET_SEG6_LOCAL_END_X) {
		res = mnet_fib_adj_table_ref(adj_table, c->adj_index);
		if (res != 0) {
			MLIB_LOG_ERR("seg6 local %u: no adj at adj_index %u", slot, c->adj_index);
			return res;
		}
	}

	struct mnet_fib_seg6_local_entry s_entry = {
		.behavior = c->behavior,
		.adj_idx = c->adj_index,
		.vrf_idx = c->vrf_index,
	};

	res = replace ? mnet_fib_seg6_local_table_replace(table, slot, s_entry)
		      : mnet_fib_seg6_local_table_set(table, slot, s_entry);
	if (res != 0) {
		if (c->behavior == MNET_SEG6_LOCAL_END_X)
			mnet_fib_adj_table_unref(adj_table, c->adj_index);
		return res;
	}

	if (old_adj != mnet_fib_adj_table_IDX_INVALID)
		mnet_fib_adj_table_unref(adj_table, old_adj);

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

static int seg6_encap_write(void **modules, uint32_t slot,
			    const struct mnet_fib_seg6_encap_config_static *c, int replace)
{
	struct mnet_fib_seg6_encap_table *table = modules[MNET_WM_SEG6_ENCAP_TABLE];

	if (c->n_sids < 1) {
		MLIB_LOG_ERR("encap route must have at least one segment");
		return -EINVAL;
	}

	if ((sizeof(struct mnet_ip6_header) + sizeof(struct mnet_ip6_hdr_ext_srh) +
	     c->n_sids * sizeof(mnet_ip6_t)) > MNET_SEG6_ENCAP_REWRITE_MAX_SIZE) {
		MLIB_LOG_ERR("too many segments in encap route");
		return -EINVAL;
	}

	struct mnet_fib_seg6_encap_entry entry = {0};
	struct mnet_fib_seg6_encap_entry *e = &entry;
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

	return replace ? mnet_fib_seg6_encap_table_replace(table, slot, entry)
		       : mnet_fib_seg6_encap_table_set(table, slot, entry);
}

/* set: free slots only, -EEXIST on a used one. replace: set, or replace a used one */

int mapi_lko_set(void **modules, uint32_t slot, const struct mnet_fib_lko_config_static *c)
{
	return lko_write(modules, slot, c, 0);
}

int mapi_lko_replace(void **modules, uint32_t slot, const struct mnet_fib_lko_config_static *c)
{
	return lko_write(modules, slot, c, 1);
}

int mapi_adj_set(void **modules, uint32_t slot, const struct mnet_fib_adj_config_static *c)
{
	return adj_write(modules, slot, c, 0);
}

int mapi_adj_replace(void **modules, uint32_t slot, const struct mnet_fib_adj_config_static *c)
{
	return adj_write(modules, slot, c, 1);
}

int mapi_seg6_local_set(void **modules, uint32_t slot, const struct mnet_fib_seg6_config_static *c)
{
	return seg6_local_write(modules, slot, c, 0);
}

int mapi_seg6_local_replace(void **modules, uint32_t slot,
			    const struct mnet_fib_seg6_config_static *c)
{
	return seg6_local_write(modules, slot, c, 1);
}

int mapi_seg6_encap_set(void **modules, uint32_t slot,
			const struct mnet_fib_seg6_encap_config_static *c)
{
	return seg6_encap_write(modules, slot, c, 0);
}

int mapi_seg6_encap_replace(void **modules, uint32_t slot,
			    const struct mnet_fib_seg6_encap_config_static *c)
{
	return seg6_encap_write(modules, slot, c, 1);
}

/* Busy is checked before unreffing, so a refused delete changes nothing */

int mapi_adj_clear(void **modules, uint32_t slot)
{
	struct mnet_fib_adj_table *table = modules[MNET_WM_ADJ_TABLE];

	if (!mnet_fib_adj_table_get(table, slot))
		return -ENOENT;

	return mnet_fib_adj_table_clear(table, slot);
}

int mapi_lko_clear(void **modules, uint32_t slot)
{
	struct mnet_fib_lko_table *table = modules[MNET_WM_LKO_TABLE];

	struct mnet_fib_lko lko;
	int res = mnet_fib_lko_table_get(table, slot, &lko);
	if (res != 0)
		return -ENOENT;
	if (table->refs[slot] > 0)
		return -EBUSY;

	struct mnet_fib_lko old = lko;

	res = mnet_fib_lko_table_clear(table, slot);
	if (res != 0)
		return res;

	lko_target_unref(modules, old.next_type, old.index);
	return 0;
}

int mapi_seg6_local_clear(void **modules, uint32_t slot)
{
	struct mnet_fib_seg6_local_table *table = modules[MNET_WM_SEG6_LOCAL_TABLE];
	struct mnet_fib_adj_table *adj_table = modules[MNET_WM_ADJ_TABLE];

	struct mnet_fib_seg6_local_entry entry;
	int res = mnet_fib_seg6_local_table_get(table, slot, &entry);
	if (res != 0)
		return -ENOENT;
	if (table->refs[slot] > 0)
		return -EBUSY;

	struct mnet_fib_seg6_local_entry old = entry;

	res = mnet_fib_seg6_local_table_clear(table, slot);
	if (res != 0)
		return res;

	if (old.behavior == MNET_SEG6_LOCAL_END_X)
		mnet_fib_adj_table_unref(adj_table, old.adj_idx);
	return 0;
}

int mapi_seg6_encap_clear(void **modules, uint32_t slot)
{
	struct mnet_fib_seg6_encap_table *table = modules[MNET_WM_SEG6_ENCAP_TABLE];

	if (!mnet_fib_seg6_encap_table_get(table, slot))
		return -ENOENT;

	return mnet_fib_seg6_encap_table_clear(table, slot);
}

int mapi_route_del(void **modules, const struct mnet_fib_route_config_static *c)
{
	struct mnet_fib_lpm_hash_table *table = modules[MNET_WM_ROUTE_TABLE];
	struct mnet_fib_lko_table *lko_table = modules[MNET_WM_LKO_TABLE];

	if (c->prefix_length > 128)
		return -EINVAL;

	uint64_t hi, lo;
	mnet_ip6_mask(&hi, &lo, c->ip6, c->prefix_length);
	uint64_t meta = mnet_fib_lpm_gen_meta(c->fib_index, c->prefix_length);
	uint32_t key = mnet_fib_hash_gen(MNET_FIB_HASH_SEED, &meta, &hi, &lo);

	uint32_t lko_index;
	if (mnet_fib_lpm_search_in_bucket(table, &lko_index, key, meta, hi, lo) < 0)
		return -ENOENT;
	if (mnet_fib_lpm_remove_from_bucket(table, key, meta, hi, lo) != 0)
		return -ENOENT;

	mnet_fib_lko_table_unref(lko_table, lko_index);
	return 0;
}

static int apply_config(struct mlib_worker *worker)
{
	const struct mos_config *config = worker->config;
	if (!config)
		return 0; /* no boot config; tables come from mctrl */

	if (!worker->modules[MNET_WM_LKO_TABLE] || !worker->modules[MNET_WM_ADJ_TABLE] ||
	    !worker->modules[MNET_WM_ROUTE_TABLE] || !worker->modules[MNET_WM_IFACE_TABLE] ||
	    !worker->modules[MNET_WM_SEG6_LOCAL_TABLE] ||
	    !worker->modules[MNET_WM_SEG6_ENCAP_TABLE]) {
		MLIB_LOG_ERR("mnet tables are not allocated");
		return -EINVAL;
	}

	/* Config entry i goes in slot _IDX_FIRST + i; targets before what points at them */
	int res;
	for (uint32_t i = 0; i < config->n_interfaces; i++) {
		if ((res = mapi_iface_set(worker->modules, worker->pool, &config->interfaces[i])) <
		    0)
			return res;
	}
	for (uint32_t i = 0; i < config->n_static_adjs; i++) {
		if ((res = mapi_adj_set(worker->modules, mnet_fib_adj_table_IDX_FIRST + i,
					&config->static_adjs[i])) < 0)
			return res;
	}
	for (uint32_t i = 0; i < config->n_static_seg6_routes; i++) {
		if ((res = mapi_seg6_local_set(worker->modules,
					       mnet_fib_seg6_local_table_IDX_FIRST + i,
					       &config->static_seg6_routes[i])) < 0)
			return res;
	}
	for (uint32_t i = 0; i < config->n_static_seg6_encap_routes; i++) {
		if ((res = mapi_seg6_encap_set(worker->modules,
					       mnet_fib_seg6_encap_table_IDX_FIRST + i,
					       &config->static_seg6_encap_routes[i])) < 0)
			return res;
	}
	for (uint32_t i = 0; i < config->n_static_lkos; i++) {
		if ((res = mapi_lko_set(worker->modules, mnet_fib_lko_table_IDX_FIRST + i,
					&config->static_lkos[i])) < 0)
			return res;
	}
	for (uint32_t i = 0; i < config->n_static_routes; i++) {
		if ((res = mapi_route_add(worker->modules, &config->static_routes[i])) < 0)
			return res;
	}

	return 0;
}

MLIB_WORKER_INIT_FUNCTION(mapi_config) = {
	.init = apply_config,
	.name = "mapi_apply_config",
	.hook = MLIB_WORKER_INIT_HOOK_PRE_PASS,
};
