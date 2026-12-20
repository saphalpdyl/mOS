/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/mctrl/mctrl.h"

#include <errno.h>
#include <pb_decode.h>
#include <pb_encode.h>
#include <stdio.h>
#include <string.h>

#include "mos/common.h"
#include "mos/mapi/mapi.h"
#include "mos/mlib/core/log.h"
#include "mos/mlib/graph/worker.h"
#include "mos/mnet/control/ping.h"
#include "mos/mnet/control/punt.h"
#include "mos/mnet/control/punt_device.h"
#include "mos/mnet/endian.h"
#include "mos/mnet/ethernet/ethernet.h"
#include "mos/mnet/fib/adj.h"
#include "mos/mnet/fib/hash.h"
#include "mos/mnet/fib/lko.h"
#include "mos/mnet/fib/lpm.h"
#include "mos/mnet/interface.h"
#include "mos/mnet/ip6/icmp6.h"
#include "mos/mnet/ip6/ip6.h"
#include "mos/mnet/ip6/ip6_hdr.h"
#include "mos/mnet/mnet.h"
#include "mos/mnet/srv6/seg6.h"

#include "mos.pb.h"

#define LIST_PAGE 16 /* max_count of the reply lists in proto/mos.options */

int iface_by_name(void **modules, const char *name)
{
	struct mnet_interface_table *table = modules[MNET_WM_IFACE_TABLE];
	MOS_ASSERT(table != NULL);

	for (uint32_t ifindex = 0; ifindex < MNET_MAX_INTERFACES; ifindex++) {
		struct mnet_interface *iface = mnet_interface_table_get(table, ifindex);
		if (iface && strcmp(iface->name, name) == 0)
			return (int)ifindex;
	}

	return -ENOENT;
}

/* 0 when the table is full; retired slots are skipped like used ones */
uint32_t free_slot(const uint8_t *used, uint32_t n_max)
{
	for (uint32_t slot = 1; slot < n_max; slot++) {
		if (used[slot] == MLIB_GLT_SLOT_FREE)
			return slot;
	}

	return 0;
}

/* used[] is RCU-wrapped; mctrl is its only writer, so a plain read is safe */
#define FREE_SLOT(table, n_max)                                             \
	({                                                                  \
		MOS_RCU_MARK_UNSAFE_OKAY();                                 \
		free_slot(MOS_RCU_UNSAFE_LOAD_ARR((table)->used), (n_max)); \
	})

/* -1 for types that point at nothing */
int lko_target_module(uint32_t lko_type)
{
	switch (lko_type) {
	case MNET_FIB_LKO_ADJ:
		return MNET_WM_ADJ_TABLE;
	case MNET_FIB_LKO_LOCALSID:
	case MNET_FIB_LKO_LOCALSID_DECAP:
		return MNET_WM_SEG6_LOCAL_TABLE;
	case MNET_FIB_LKO_SR_POLICY:
		return MNET_WM_SEG6_ENCAP_TABLE;
	default:
		return -1;
	}
}

/* All ASCII digits: kept for indexes, so no name can look like one */
static int name_is_index(const char *name)
{
	if (name[0] == '\0')
		return 0;

	for (const char *c = name; *c; c++) {
		if (*c < '0' || *c > '9')
			return 0;
	}

	return 1;
}

/* The object's own key: a name or an index, never both. An index only reaches an existing
 * object, so only replace and del allow it. *slot is 0 for a name not used yet */
static int object_key(struct mctrl_instance *mi, uint8_t module, const char *name, uint32_t index,
		      int allow_index, uint32_t *slot)
{
	if ((name[0] != '\0') == (index != 0))
		return -EINVAL;

	if (index != 0) {
		if (!allow_index)
			return -EINVAL;
		/* Every object has a name, so a slot without one holds nothing */
		if (mctrl_slot_to_name(mi, module, index)[0] == '\0')
			return -ENOENT;
		*slot = index;
		return 0;
	}

	if (name_is_index(name))
		return -EINVAL;

	*slot = mctrl_name_to_slot(mi, module, name);
	return 0;
}

/* set: -EEXIST for an existing name. replace: an existing name or index keeps its slot.
 * A new name is recorded only once mapi accepted it */

int adj_set(struct mctrl_instance *mi, const mos_adj *a, int replace, uint32_t *out_slot)
{
	void **modules = mi->glts_store.modules;
	struct mnet_fib_adj_table *table = modules[MNET_WM_ADJ_TABLE];
	MOS_ASSERT(table != NULL);

	uint32_t slot;
	int res = object_key(mi, MNET_WM_ADJ_TABLE, a->name, a->index, replace, &slot);
	if (res < 0)
		return res;

	int ifindex = iface_by_name(modules, a->iface_name);
	if (ifindex < 0)
		return ifindex;

	int is_new = slot == 0;
	if (!is_new && !replace)
		return -EEXIST;
	if (is_new && (slot = FREE_SLOT(table, MNET_FIB_ADJ_MAX_N)) == 0)
		return -ENOSPC;

	struct mnet_fib_adj_config_static c = {
		.ether_type =
			mos_htons(a->ether_type ? (uint16_t)a->ether_type : MNET_ETHER_TYPE_IP6),
		.tx_if = (uint32_t)ifindex,
		.is_static_da = a->is_static_da,
	};
	memcpy(c.far_da, a->far_da, sizeof(c.far_da));

	res = replace ? mapi_adj_replace(modules, slot, &c) : mapi_adj_set(modules, slot, &c);
	if (res < 0)
		return res;

	if (is_new && (res = mctrl_name_set(mi, MNET_WM_ADJ_TABLE, slot, a->name)) < 0) {
		mapi_adj_clear(modules, slot);
		return res;
	}

	*out_slot = slot;
	return 0;
}

int lko_set(struct mctrl_instance *mi, const mos_lko *l, int replace, uint32_t *out_slot)
{
	void **modules = mi->glts_store.modules;
	struct mnet_fib_lko_table *table = modules[MNET_WM_LKO_TABLE];
	MOS_ASSERT(table != NULL);

	uint32_t slot;
	int res = object_key(mi, MNET_WM_LKO_TABLE, l->name, l->index, replace, &slot);
	if (res < 0)
		return res;

	uint32_t target = 0;
	int target_module = lko_target_module((uint32_t)l->type);
	if (target_module >= 0) {
		target = mctrl_name_to_slot(mi, (uint8_t)target_module, l->target_name);
		if (target == 0)
			return -ENOENT;
	}

	int is_new = slot == 0;
	if (!is_new && !replace)
		return -EEXIST;
	if (is_new && (slot = FREE_SLOT(table, MNET_FIB_LKO_MAX_N)) == 0)
		return -ENOSPC;

	struct mnet_fib_lko_config_static c = {
		.index = target,
		.next_type = (uint32_t)l->type,
	};

	res = replace ? mapi_lko_replace(modules, slot, &c) : mapi_lko_set(modules, slot, &c);
	if (res < 0)
		return res;

	if (is_new && (res = mctrl_name_set(mi, MNET_WM_LKO_TABLE, slot, l->name)) < 0) {
		mapi_lko_clear(modules, slot);
		return res;
	}

	*out_slot = slot;
	return 0;
}

int seg6_local_set(struct mctrl_instance *mi, const mos_seg6_local *s, int replace,
		   uint32_t *out_slot)
{
	void **modules = mi->glts_store.modules;
	struct mnet_fib_seg6_local_table *table = modules[MNET_WM_SEG6_LOCAL_TABLE];
	MOS_ASSERT(table != NULL);

	uint32_t slot;
	int res = object_key(mi, MNET_WM_SEG6_LOCAL_TABLE, s->name, s->index, replace, &slot);
	if (res < 0)
		return res;

	uint32_t adj = 0;
	if (s->behavior == mos_seg6_local_behavior_SEG6_LOCAL_END_X) {
		adj = mctrl_name_to_slot(mi, MNET_WM_ADJ_TABLE, s->adj_name);
		if (adj == 0)
			return -ENOENT;
	}

	int is_new = slot == 0;
	if (!is_new && !replace)
		return -EEXIST;
	if (is_new && (slot = FREE_SLOT(table, MNET_FIB_SEG6_MAX_N)) == 0)
		return -ENOSPC;

	struct mnet_fib_seg6_config_static c = {
		.adj_index = adj,
		.vrf_index = s->vrf_index,
		.behavior = (uint8_t)s->behavior,
	};

	res = replace ? mapi_seg6_local_replace(modules, slot, &c)
		      : mapi_seg6_local_set(modules, slot, &c);
	if (res < 0)
		return res;

	if (is_new && (res = mctrl_name_set(mi, MNET_WM_SEG6_LOCAL_TABLE, slot, s->name)) < 0) {
		mapi_seg6_local_clear(modules, slot);
		return res;
	}

	*out_slot = slot;
	return 0;
}

int seg6_encap_set(struct mctrl_instance *mi, const mos_seg6_encap *e, int replace,
		   uint32_t *out_slot)
{
	void **modules = mi->glts_store.modules;
	struct mnet_fib_seg6_encap_table *table = modules[MNET_WM_SEG6_ENCAP_TABLE];
	MOS_ASSERT(table != NULL);

	uint32_t slot;
	int res = object_key(mi, MNET_WM_SEG6_ENCAP_TABLE, e->name, e->index, replace, &slot);
	if (res < 0)
		return res;

	int is_new = slot == 0;
	if (!is_new && !replace)
		return -EEXIST;
	if (is_new && (slot = FREE_SLOT(table, MNET_FIB_SEG6_MAX_N)) == 0)
		return -ENOSPC;

	mnet_ip6_t sids[8];
	for (pb_size_t i = 0; i < e->sids_count; i++)
		memcpy(sids[i], e->sids[i], sizeof(mnet_ip6_t));

	struct mnet_fib_seg6_encap_config_static c = {
		.behavior = (uint8_t)e->behavior,
		.sids = sids,
		.n_sids = e->sids_count,
	};
	memcpy(c.encap_sa, e->encap_sa, sizeof(c.encap_sa));

	res = replace ? mapi_seg6_encap_replace(modules, slot, &c)
		      : mapi_seg6_encap_set(modules, slot, &c);
	if (res < 0)
		return res;

	if (is_new && (res = mctrl_name_set(mi, MNET_WM_SEG6_ENCAP_TABLE, slot, e->name)) < 0) {
		mapi_seg6_encap_clear(modules, slot);
		return res;
	}

	*out_slot = slot;
	return 0;
}

int route_from_msg(struct mctrl_instance *mi, const mos_route *r, int with_lko,
		   struct mnet_fib_route_config_static *c)
{
	if (!r->has_prefix || r->prefix.len > 128)
		return -EINVAL;

	memset(c, 0, sizeof(*c));
	memcpy(c->ip6, r->prefix.addr, sizeof(c->ip6));
	c->prefix_length = (uint8_t)r->prefix.len;
	c->fib_index = r->fib_index;

	if (with_lko) {
		c->lko_index = mctrl_name_to_slot(mi, MNET_WM_LKO_TABLE, r->lko_name);
		if (c->lko_index == 0)
			return -ENOENT;
	}

	return 0;
}

int route_add(struct mctrl_instance *mi, const mos_route *r)
{
	struct mnet_fib_route_config_static c;
	int res = route_from_msg(mi, r, 1, &c);
	if (res < 0)
		return res;

	return mapi_route_add(mi->glts_store.modules, &c);
}

int route_del(struct mctrl_instance *mi, const mos_route *r)
{
	struct mnet_fib_route_config_static c;
	int res = route_from_msg(mi, r, 0, &c);
	if (res < 0)
		return res;

	return mapi_route_del(mi->glts_store.modules, &c);
}

/* Longest prefix match for r's address in r's FIB, like ip6-lookup: active prefix lengths
 * are longest first, so the first hit is the route a packet to that address takes */
int route_show(struct mctrl_instance *mi, const mos_route *r, mos_reply *rep)
{
	mos_route_list *out = &rep->result.routes;
	rep->which_result = mos_reply_routes_tag;

	struct mnet_fib_lpm_hash_table *table = mi->glts_store.modules[MNET_WM_ROUTE_TABLE];
	MOS_ASSERT(table != NULL);

	if (!r->has_prefix)
		return -EINVAL;

	struct mnet_fib_lpm_hash_table_active_prefix *active = MOS_RCU_LOAD(table->active_prefix);

	for (uint8_t i = 0; i < active->n_active_prefixes; i++) {
		uint8_t len = active->active_prefixes[i];

		uint64_t hi, lo;
		mnet_ip6_mask(&hi, &lo, r->prefix.addr, len);
		uint64_t meta = mnet_fib_lpm_gen_meta(r->fib_index, len);
		uint32_t key = mnet_fib_hash_gen(MNET_FIB_HASH_SEED, &meta, &hi, &lo);

		uint32_t lko_index;
		if (mnet_fib_lpm_search_in_bucket(table, &lko_index, key, meta, hi, lo) < 0)
			continue;

		mos_route *o = &out->routes[out->routes_count++];
		o->fib_index = r->fib_index;
		o->has_prefix = true;
		memcpy(o->prefix.addr, &hi, 8);
		memcpy(o->prefix.addr + 8, &lo, 8);
		o->prefix.len = len;
		o->lko_index = lko_index;
		snprintf(o->lko_name, sizeof(o->lko_name), "%s",
			 mctrl_slot_to_name(mi, MNET_WM_LKO_TABLE, lko_index));
		return 0;
	}

	return -ENOENT;
}

/* Deletes by name or index: the name goes only after mapi removed the object */
int named_del(struct mctrl_instance *mi, uint8_t module, const mos_key *key,
	      int (*clear)(void **modules, uint32_t slot))
{
	uint32_t slot;
	int res = object_key(mi, module, key->name, key->index, 1, &slot);
	if (res < 0)
		return res;
	if (slot == 0)
		return -ENOENT;

	res = clear(mi->glts_store.modules, slot);
	if (res < 0)
		return res;

	mctrl_name_clear(mi, module, slot);
	return 0;
}

/* cursor: next slot (bucket, for routes) to look at; next_cursor 0 is the last page */

void list_ifaces(struct mctrl_instance *mi, uint32_t cursor, mos_reply *rep)
{
	mos_iface_list *out = &rep->result.ifaces;
	rep->which_result = mos_reply_ifaces_tag;

	struct mnet_interface_table *table = mi->glts_store.modules[MNET_WM_IFACE_TABLE];
	MOS_ASSERT(table != NULL);

	uint32_t ifindex = cursor;
	for (; ifindex < MNET_MAX_INTERFACES && out->ifaces_count < LIST_PAGE; ifindex++) {
		struct mnet_interface *iface = mnet_interface_table_get(table, ifindex);
		if (!iface)
			continue;

		mos_interface *o = &out->ifaces[out->ifaces_count++];
		snprintf(o->name, sizeof(o->name), "%s", iface->name);
		o->index = ifindex;
		o->type = (mos_interface_type)iface->type;
		o->mtu = iface->mtu;
		memcpy(o->mac, iface->mac, sizeof(o->mac));

		for (uint32_t i = 0; i < iface->n_ip6_link_local_addrs && o->addrs_count < 16;
		     i++) {
			mos_ip6_prefix *p = &o->addrs[o->addrs_count++];

			mnet_ip6_t *addr = mnet_interface_link_local_addr_get(iface, i);
			if (!addr) {
				MLIB_LOG_ERR("mctrl: could not fetch link local addr");
				continue;
			}

			memcpy(p->addr, addr, sizeof(p->addr));
			p->len = iface->prefixes ? iface->prefixes[i] : 128;
		}

		for (uint32_t i = 0; i < iface->n_ip6_global_addrs && o->addrs_count < 16; i++) {
			mos_ip6_prefix *p = &o->addrs[o->addrs_count++];

			mnet_ip6_t *addr = mnet_interface_global_addr_get(iface, i);
			if (!addr) {
				MLIB_LOG_ERR("mctrl: could not fetch global addr");
				continue;
			}

			memcpy(p->addr, addr, sizeof(p->addr));
			p->len = iface->prefixes ? iface->prefixes[i] : 128;
		}

		if (iface->backend)
			snprintf(o->backend, sizeof(o->backend), "%s", iface->backend->name);
	}

	out->next_cursor = ifindex < MNET_MAX_INTERFACES ? ifindex : 0;
}

void list_adjs(struct mctrl_instance *mi, uint32_t cursor, mos_reply *rep)
{
	mos_adj_list *out = &rep->result.adjs;
	rep->which_result = mos_reply_adjs_tag;

	void **modules = mi->glts_store.modules;
	struct mnet_fib_adj_table *table = modules[MNET_WM_ADJ_TABLE];
	struct mnet_interface_table *ifaces = modules[MNET_WM_IFACE_TABLE];
	MOS_ASSERT(table != NULL);
	MOS_ASSERT(ifaces != NULL);
	static const mnet_ether_mac_t no_mac = {0};

	uint32_t slot = cursor ? cursor : 1;
	for (; slot < MNET_FIB_ADJ_MAX_N && out->adjs_count < LIST_PAGE; slot++) {
		struct mnet_fib_adj *adj = mnet_fib_adj_table_get(table, slot);
		if (!adj)
			continue;

		mos_adj *o = &out->adjs[out->adjs_count++];
		snprintf(o->name, sizeof(o->name), "%s",
			 mctrl_slot_to_name(mi, MNET_WM_ADJ_TABLE, slot));
		o->index = slot;
		o->iface_index = adj->tx_if;

		struct mnet_interface *iface = mnet_interface_table_get(ifaces, adj->tx_if);
		if (iface)
			snprintf(o->iface_name, sizeof(o->iface_name), "%s", iface->name);

		o->ether_type = mos_ntohs(adj->rewrite.ether_type);
		o->is_static_da = memcmp(adj->dst_mac, no_mac, sizeof(no_mac)) != 0;
		memcpy(o->far_da, adj->dst_mac, sizeof(o->far_da));
	}

	out->next_cursor = slot < MNET_FIB_ADJ_MAX_N ? slot : 0;
}

void list_lkos(struct mctrl_instance *mi, uint32_t cursor, mos_reply *rep)
{
	mos_lko_list *out = &rep->result.lkos;
	rep->which_result = mos_reply_lkos_tag;

	struct mnet_fib_lko_table *table = mi->glts_store.modules[MNET_WM_LKO_TABLE];
	MOS_ASSERT(table != NULL);

	uint32_t slot = cursor ? cursor : 1;
	for (; slot < MNET_FIB_LKO_MAX_N && out->lkos_count < LIST_PAGE; slot++) {
		struct mnet_fib_lko lko;
		int res = mnet_fib_lko_table_get(table, slot, &lko);
		if (res != 0)
			continue;

		mos_lko *o = &out->lkos[out->lkos_count++];
		snprintf(o->name, sizeof(o->name), "%s",
			 mctrl_slot_to_name(mi, MNET_WM_LKO_TABLE, slot));
		o->index = slot;
		o->type = (mos_lko_type)lko.next_type;

		int target_module = lko_target_module(lko.next_type);
		if (target_module >= 0) {
			o->target_index = lko.index;
			snprintf(o->target_name, sizeof(o->target_name), "%s",
				 mctrl_slot_to_name(mi, (uint8_t)target_module, lko.index));
		}
	}

	out->next_cursor = slot < MNET_FIB_LKO_MAX_N ? slot : 0;
}

void list_routes(struct mctrl_instance *mi, uint32_t cursor, mos_reply *rep)
{
	mos_route_list *out = &rep->result.routes;
	rep->which_result = mos_reply_routes_tag;

	/* mctrl is the route table's only writer: its own reads need no ordering */
	MOS_RCU_MARK_UNSAFE_OKAY();

	struct mnet_fib_lpm_hash_table *table = mi->glts_store.modules[MNET_WM_ROUTE_TABLE];
	MOS_ASSERT(table != NULL);

	uint32_t b = cursor;
	for (; b < MNET_LPM_HASH_BUCKET_N; b++) {
		mnet_fib_lpm_hash_bucket_t *bucket = &table->buckets[b];

		uint32_t n = 0;
		for (int i = 0; i < MNET_LPM_HASH_BUCKET_SIZE; i++)
			n += MOS_RCU_UNSAFE_LOAD(bucket->tags[i]) != 0;

		/* Whole buckets only, so the cursor never points into one */
		if (out->routes_count + n > LIST_PAGE)
			break;

		for (int i = 0; i < MNET_LPM_HASH_BUCKET_SIZE; i++) {
			if (MOS_RCU_UNSAFE_LOAD(bucket->tags[i]) == 0)
				continue;

			struct mnet_fib_lpm_hash_value *e = &bucket->entries[i];
			mos_route *o = &out->routes[out->routes_count++];
			o->fib_index = (uint32_t)(e->meta >> 32) & 0x7fffffff;
			o->has_prefix = true;
			memcpy(o->prefix.addr, &e->addr_hi, 8);
			memcpy(o->prefix.addr + 8, &e->addr_lo, 8);
			o->prefix.len = (uint8_t)e->meta;
			o->lko_index = MOS_RCU_UNSAFE_LOAD(e->lko_idx);
			snprintf(o->lko_name, sizeof(o->lko_name), "%s",
				 mctrl_slot_to_name(mi, MNET_WM_LKO_TABLE, o->lko_index));
		}
	}

	out->next_cursor = b < MNET_LPM_HASH_BUCKET_N ? b : 0;
}

void list_seg6_locals(struct mctrl_instance *mi, uint32_t cursor, mos_reply *rep)
{
	mos_seg6_local_list *out = &rep->result.seg6_locals;
	rep->which_result = mos_reply_seg6_locals_tag;

	struct mnet_fib_seg6_local_table *table = mi->glts_store.modules[MNET_WM_SEG6_LOCAL_TABLE];
	MOS_ASSERT(table != NULL);

	uint32_t slot = cursor ? cursor : 1;
	for (; slot < MNET_FIB_SEG6_MAX_N && out->seg6_locals_count < LIST_PAGE; slot++) {
		struct mnet_fib_seg6_local_entry s;
		int res = mnet_fib_seg6_local_table_get(table, slot, &s);
		if (res != 0)
			continue;

		mos_seg6_local *o = &out->seg6_locals[out->seg6_locals_count++];
		snprintf(o->name, sizeof(o->name), "%s",
			 mctrl_slot_to_name(mi, MNET_WM_SEG6_LOCAL_TABLE, slot));
		o->index = slot;
		o->behavior = (mos_seg6_local_behavior)s.behavior;
		o->vrf_index = s.vrf_idx;

		if (s.behavior == MNET_SEG6_LOCAL_END_X) {
			o->adj_index = s.adj_idx;
			snprintf(o->adj_name, sizeof(o->adj_name), "%s",
				 mctrl_slot_to_name(mi, MNET_WM_ADJ_TABLE, s.adj_idx));
		}
	}

	out->next_cursor = slot < MNET_FIB_SEG6_MAX_N ? slot : 0;
}

/* Source and SIDs are read back out of the prebuilt rewrite header */
void list_seg6_encaps(struct mctrl_instance *mi, uint32_t cursor, mos_reply *rep)
{
	mos_seg6_encap_list *out = &rep->result.seg6_encaps;
	rep->which_result = mos_reply_seg6_encaps_tag;

	struct mnet_fib_seg6_encap_table *table = mi->glts_store.modules[MNET_WM_SEG6_ENCAP_TABLE];
	MOS_ASSERT(table != NULL);

	uint32_t slot = cursor ? cursor : 1;
	for (; slot < MNET_FIB_SEG6_MAX_N && out->seg6_encaps_count < LIST_PAGE; slot++) {
		struct mnet_fib_seg6_encap_entry *e = mnet_fib_seg6_encap_table_get(table, slot);
		if (!e)
			continue;

		mos_seg6_encap *o = &out->seg6_encaps[out->seg6_encaps_count++];
		snprintf(o->name, sizeof(o->name), "%s",
			 mctrl_slot_to_name(mi, MNET_WM_SEG6_ENCAP_TABLE, slot));
		o->index = slot;
		o->behavior = (mos_seg6_encap_behavior)e->behavior;

		struct mnet_ip6_header ip6;
		memcpy(&ip6, e->rewrite_hdr, sizeof(ip6));
		memcpy(o->encap_sa, ip6.sa, sizeof(o->encap_sa));

		/* SID 0 is the outer DA; the SRH holds the rest, last SID first */
		const uint8_t *segments = e->rewrite_hdr + sizeof(struct mnet_ip6_header) +
					  sizeof(struct mnet_ip6_hdr_ext_srh);
		for (uint32_t i = 0; i < e->n_sids && i < 8; i++) {
			const uint8_t *sid = i == 0 ? ip6.da : segments + (e->n_sids - 1 - i) * 16;
			memcpy(o->sids[o->sids_count++], sid, 16);
		}
	}

	out->next_cursor = slot < MNET_FIB_SEG6_MAX_N ? slot : 0;
}

int list(struct mctrl_instance *mi, const mos_list *l, mos_reply *rep)
{
	switch (l->type) {
	case mos_object_type_OBJECT_INTERFACE:
		list_ifaces(mi, l->cursor, rep);
		return 0;
	case mos_object_type_OBJECT_ADJ:
		list_adjs(mi, l->cursor, rep);
		return 0;
	case mos_object_type_OBJECT_LKO:
		list_lkos(mi, l->cursor, rep);
		return 0;
	case mos_object_type_OBJECT_ROUTE:
		list_routes(mi, l->cursor, rep);
		return 0;
	case mos_object_type_OBJECT_SEG6_LOCAL:
		list_seg6_locals(mi, l->cursor, rep);
		return 0;
	case mos_object_type_OBJECT_SEG6_ENCAP:
		list_seg6_encaps(mi, l->cursor, rep);
		return 0;
	default:
		return -EINVAL;
	}
}

int route_add_batch(struct mctrl_instance *mi, const mos_route_batch *r, uint32_t *count)
{
	*count = 0;

	int res;
	for (pb_size_t i = 0; i < r->routes_count; i++) {
		if ((res = route_add(mi, &r->routes[i])) != 0) {
			return res;
		}
		(*count)++;
	}

	return 0;
}

/* Field by field without locks: each value is clean, they may be nanoseconds apart */
int dcores_get_runtime(struct mctrl_instance *mi, mos_reply *rep)
{
	mos_dcore_runtime_list *out = &rep->result.dcores;
	rep->which_result = mos_reply_dcores_tag;

	for (uint32_t cpu = 0; cpu < MCTRL_DCORE_MAX && out->dcores_count < MCTRL_DCORE_MAX;
	     cpu++) {
		struct mlib_worker_counters *c = &mi->dcore_counters[cpu];
		if (!MOS_RCU_LOAD(c->in_use))
			continue;

		mos_dcore_runtime *o = &out->dcores[out->dcores_count++];
		o->cpu = cpu;
		o->loop_counter = MOS_RCU_LOAD(c->worker_loop_counter);
		o->offline = MOS_RCU_LOAD(c->offline);
	}

	return 0;
}

/* No source in the request: the first global address of the first port */
static int ping_default_sa(struct mnet_interface_table *table, mnet_ip6_t out)
{
	for (uint32_t ifindex = 0; ifindex < MNET_MAX_INTERFACES; ifindex++) {
		struct mnet_interface *iface = mnet_interface_table_get(table, ifindex);
		if (!iface || iface->type != MNET_INTERFACE_TYPE_PORT || iface->builtin)
			continue;

		mnet_ip6_t *addr = mnet_interface_global_addr_get(iface, 0);
		if (addr) {
			memcpy(out, addr, sizeof(mnet_ip6_t));
			return 0;
		}
	}

	return -EADDRNOTAVAIL;
}

/* Injects one Echo Request to p->da through worker 0's punt inject (rx) ring */
int ping_route(struct mctrl_instance *instance, const mos_ping_session_request *p, mos_reply *rep)
{
	rep->which_result = mos_reply_ping_result_tag;

	struct mnet_interface_table *iface_table =
		instance->glts_store.modules[MNET_WM_IFACE_TABLE];
	MOS_ASSERT(iface_table != NULL);

	struct mnet_ping_request_table *ping_request_table =
		instance->glts_store.modules[MNET_WM_PING_REQUEST_TABLE];

	/* punt is the static interface at the last ifindex (punt.c) */
	struct mnet_interface *iface =
		mnet_interface_table_get(iface_table, MNET_INTERFACE_RES_PUNT);
	MOS_ASSERT(iface != NULL);

	mnet_ip6_t sa;
	if (memcmp(p->sa, MNET_IP6_UNSPECIFIED_ADDR, sizeof(sa)) != 0) {
		memcpy(sa, p->sa, sizeof(sa));
	} else {
		if (ping_default_sa(iface_table, sa) != 0) {
			return -EADDRNOTAVAIL;
		}
	}

	/* rx_rings[w] is posted by worker_id w, with buffers from that worker's pool */
	struct mlib_worker *worker = NULL;
	for (uint32_t cpu = 0; cpu < MCTRL_DCORE_MAX; cpu++) {
		if (instance->workers[cpu] && instance->workers[cpu]->worker_id == 0) {
			worker = instance->workers[cpu];
			break;
		}
	}
	if (!worker)
		return -ENODEV;

	struct mnet_punt_data *data = iface->port;
	struct mlib_ring *ring = &data->rx_rings[worker->worker_id];

	/* mnet_punt_dev_rx fetches up to 256; only the first is used, the rest stay posted */
	struct mlib_ring_desc descs[256];
	if (mnet_punt_dev_rx(ring, descs) < 1) {
		MLIB_LOG_ERR("mctrl: no posted buffer to write the echo request into");
		return -ENOBUFS;
	}

	struct mlib_buffer *buf = mlib_pool_get_buffer(worker->pool, descs[0].buf_idx);
	mnet_ip6_t da;
	memcpy(da, p->da, sizeof(da));

	int res;

	uint16_t identifier;

	if (p->previous_session < 0) { /* New Session */
		/* Create the ping session entry */
		struct mnet_ping_request_entry ping_req_entry = {0};
		ping_req_entry.started_at = MOS_TIME_NOW_NS();

		uint32_t found_slot;
		if ((res = mnet_ping_request_table_append(ping_request_table, ping_req_entry,
							  &found_slot)) != 0) {
			rep->err = res;
			return res;
		}

		struct mnet_ping_request_entry *added_entry =
			mnet_ping_request_table_get(ping_request_table, found_slot);
		MOS_ASSERT(added_entry != NULL);

		/* Store identifier in session table */
		added_entry->identifier = found_slot;
		/* Send back the session ID to caller */
		rep->result.ping_result.id = found_slot;

		identifier = found_slot;
	} else { /* Reusing old session */
		struct mnet_ping_request_entry *ping_req_entry =
			mnet_ping_request_table_get(ping_request_table, p->previous_session);

		if (!ping_req_entry) {
			rep->err = -EINVAL;
			return -EINVAL;
		}

		/* Don't send another ping without collecting the results first */
		/* Poll sets ready_for_next = 1 when it returns successfully */
		if (ping_req_entry->ready_for_next == 0) {
			rep->err = -EBUSY;
			return -EBUSY;
		}

		ping_req_entry->identifier = (uint16_t)p->previous_session;
		ping_req_entry->ready_for_next = 0;
		ping_req_entry->done = 0;
		ping_req_entry->rtt_ns = 0;
		rep->result.ping_result.id = (uint16_t)p->previous_session;

		identifier = p->previous_session;
	}

	mnet_create_icmp6_echo_packet(buf, &da, 0, identifier);

	struct mnet_ip6_header *ip6_hdr = mlib_buffer_get_data(buf);
	memcpy(ip6_hdr->sa, sa, sizeof(mnet_ip6_t));

	/* Publishes the buffer back to the dcore; 0 on success */
	if (mnet_punt_dev_tx(ring, 1) != 0) {
		/* It's okay not to remove the ping sessions; the control plane usually retries or
		 * the session expires */
		MLIB_LOG_ERR("mctrl: couldn't ack the fetched buffer");
		return -EIO;
	}

	return 0;
}

int ping_poll(struct mctrl_instance *instance, const mos_ping_poll_request *p, mos_reply *rep)
{
	rep->which_result = mos_reply_ping_poll_reply_tag;
	rep->result.ping_poll_reply.identifier = p->identifier;

	struct mnet_ping_request_table *ping_request_table =
		instance->glts_store.modules[MNET_WM_PING_REQUEST_TABLE];
	MOS_ASSERT(ping_request_table != NULL);

	/* Session identifier is the table index itself */
	struct mnet_ping_request_entry *entry =
		mnet_ping_request_table_get(ping_request_table, p->identifier);

	if (!entry) {
		rep->err = -EINVAL;
		return -EINVAL;
	}

	rep->result.ping_poll_reply.done = entry->done;
	rep->result.ping_poll_reply.rtt_ns = entry->rtt_ns;

	entry->done = 0;
	entry->ready_for_next = 1;
	entry->rtt_ns = 0;
	return 0;
}
