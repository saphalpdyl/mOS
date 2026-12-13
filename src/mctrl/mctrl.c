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

#include "mos/mapi/mapi.h"
#include "mos/mlib/core/log.h"
#include "mos/mnet/endian.h"
#include "mos/mnet/ethernet/ethernet.h"
#include "mos/mnet/fib/adj.h"
#include "mos/mnet/fib/lko.h"
#include "mos/mnet/fib/lpm.h"
#include "mos/mnet/interface.h"
#include "mos/mnet/ip6/ip6_hdr.h"
#include "mos/mnet/mnet.h"
#include "mos/mnet/srv6/seg6.h"

#include "mos.pb.h"

#define LIST_PAGE 16 /* max_count of the reply lists in proto/mos.options */

static int iface_by_name(void **modules, const char *name)
{
	struct mnet_interface_table *table = modules[MNET_WM_IFACE_TABLE];

	for (uint32_t ifindex = 0; ifindex < MNET_MAX_INTERFACES; ifindex++) {
		struct mnet_interface *iface = mnet_interface_table_get(table, ifindex);
		if (iface && strcmp(iface->name, name) == 0)
			return (int)ifindex;
	}

	return -ENOENT;
}

/* 0 when the table is full */
static uint32_t free_slot(const uint8_t *used, uint32_t n_max)
{
	for (uint32_t slot = 1; slot < n_max; slot++) {
		if (!used[slot])
			return slot;
	}

	return 0;
}

/* -1 for types that point at nothing */
static int lko_target_module(uint32_t lko_type)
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

/* An existing name keeps its slot; a new name is recorded only once mapi accepted it */

static int adj_set(struct mctrl_instance *mi, const mos_adj *a, uint32_t *out_slot)
{
	void **modules = mi->glts_store.modules;
	struct mnet_fib_adj_table *table = modules[MNET_WM_ADJ_TABLE];

	if (a->name[0] == '\0')
		return -EINVAL;

	int ifindex = iface_by_name(modules, a->iface_name);
	if (ifindex < 0)
		return ifindex;

	uint32_t slot = mctrl_name_to_slot(mi, MNET_WM_ADJ_TABLE, a->name);
	int is_new = slot == 0;
	if (is_new && (slot = free_slot(table->used, MNET_FIB_ADJ_MAX_N)) == 0)
		return -ENOSPC;

	struct mnet_fib_adj_config_static c = {
		.ether_type =
			mos_htons(a->ether_type ? (uint16_t)a->ether_type : MNET_ETHER_TYPE_IP6),
		.tx_if = (uint32_t)ifindex,
		.is_static_da = a->is_static_da,
	};
	memcpy(c.far_da, a->far_da, sizeof(c.far_da));

	int res = mapi_adj_set(modules, slot, &c);
	if (res < 0)
		return res;

	if (is_new && (res = mctrl_name_set(mi, MNET_WM_ADJ_TABLE, slot, a->name)) < 0) {
		mapi_adj_clear(modules, slot);
		return res;
	}

	*out_slot = slot;
	return 0;
}

static int lko_set(struct mctrl_instance *mi, const mos_lko *l, uint32_t *out_slot)
{
	void **modules = mi->glts_store.modules;
	struct mnet_fib_lko_table *table = modules[MNET_WM_LKO_TABLE];

	if (l->name[0] == '\0')
		return -EINVAL;

	uint32_t target = 0;
	int target_module = lko_target_module((uint32_t)l->type);
	if (target_module >= 0) {
		target = mctrl_name_to_slot(mi, (uint8_t)target_module, l->target_name);
		if (target == 0)
			return -ENOENT;
	}

	uint32_t slot = mctrl_name_to_slot(mi, MNET_WM_LKO_TABLE, l->name);
	int is_new = slot == 0;
	if (is_new && (slot = free_slot(table->used, MNET_FIB_LKO_MAX_N)) == 0)
		return -ENOSPC;

	struct mnet_fib_lko_config_static c = {
		.index = target,
		.next_type = (uint32_t)l->type,
	};

	int res = mapi_lko_set(modules, slot, &c);
	if (res < 0)
		return res;

	if (is_new && (res = mctrl_name_set(mi, MNET_WM_LKO_TABLE, slot, l->name)) < 0) {
		mapi_lko_clear(modules, slot);
		return res;
	}

	*out_slot = slot;
	return 0;
}

static int seg6_local_set(struct mctrl_instance *mi, const mos_seg6_local *s, uint32_t *out_slot)
{
	void **modules = mi->glts_store.modules;
	struct mnet_fib_seg6_local_table *table = modules[MNET_WM_SEG6_LOCAL_TABLE];

	if (s->name[0] == '\0')
		return -EINVAL;

	uint32_t adj = 0;
	if (s->behavior == mos_seg6_local_behavior_SEG6_LOCAL_END_X) {
		adj = mctrl_name_to_slot(mi, MNET_WM_ADJ_TABLE, s->adj_name);
		if (adj == 0)
			return -ENOENT;
	}

	uint32_t slot = mctrl_name_to_slot(mi, MNET_WM_SEG6_LOCAL_TABLE, s->name);
	int is_new = slot == 0;
	if (is_new && (slot = free_slot(table->used, MNET_FIB_SEG6_MAX_N)) == 0)
		return -ENOSPC;

	struct mnet_fib_seg6_config_static c = {
		.adj_index = adj,
		.vrf_index = s->vrf_index,
		.behavior = (uint8_t)s->behavior,
	};

	int res = mapi_seg6_local_set(modules, slot, &c);
	if (res < 0)
		return res;

	if (is_new && (res = mctrl_name_set(mi, MNET_WM_SEG6_LOCAL_TABLE, slot, s->name)) < 0) {
		mapi_seg6_local_clear(modules, slot);
		return res;
	}

	*out_slot = slot;
	return 0;
}

static int seg6_encap_set(struct mctrl_instance *mi, const mos_seg6_encap *e, uint32_t *out_slot)
{
	void **modules = mi->glts_store.modules;
	struct mnet_fib_seg6_encap_table *table = modules[MNET_WM_SEG6_ENCAP_TABLE];

	if (e->name[0] == '\0')
		return -EINVAL;

	uint32_t slot = mctrl_name_to_slot(mi, MNET_WM_SEG6_ENCAP_TABLE, e->name);
	int is_new = slot == 0;
	if (is_new && (slot = free_slot(table->used, MNET_FIB_SEG6_MAX_N)) == 0)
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

	int res = mapi_seg6_encap_set(modules, slot, &c);
	if (res < 0)
		return res;

	if (is_new && (res = mctrl_name_set(mi, MNET_WM_SEG6_ENCAP_TABLE, slot, e->name)) < 0) {
		mapi_seg6_encap_clear(modules, slot);
		return res;
	}

	*out_slot = slot;
	return 0;
}

static int route_from_msg(struct mctrl_instance *mi, const mos_route *r, int with_lko,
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

static int route_add(struct mctrl_instance *mi, const mos_route *r)
{
	struct mnet_fib_route_config_static c;
	int res = route_from_msg(mi, r, 1, &c);
	if (res < 0)
		return res;

	return mapi_route_add(mi->glts_store.modules, &c);
}

static int route_del(struct mctrl_instance *mi, const mos_route *r)
{
	struct mnet_fib_route_config_static c;
	int res = route_from_msg(mi, r, 0, &c);
	if (res < 0)
		return res;

	return mapi_route_del(mi->glts_store.modules, &c);
}

/* Deletes: the name goes only after mapi removed the object */
static int named_del(struct mctrl_instance *mi, uint8_t module, const char *name,
		     int (*clear)(void **modules, uint32_t slot))
{
	uint32_t slot = mctrl_name_to_slot(mi, module, name);
	if (slot == 0)
		return -ENOENT;

	int res = clear(mi->glts_store.modules, slot);
	if (res < 0)
		return res;

	mctrl_name_clear(mi, module, slot);
	return 0;
}

/* cursor: next slot (bucket, for routes) to look at; next_cursor 0 is the last page */

static void list_ifaces(struct mctrl_instance *mi, uint32_t cursor, mos_reply *rep)
{
	struct mnet_interface_table *table = mi->glts_store.modules[MNET_WM_IFACE_TABLE];

	uint32_t ifindex = cursor;
	for (; ifindex < MNET_MAX_INTERFACES && rep->ifaces_count < LIST_PAGE; ifindex++) {
		struct mnet_interface *iface = mnet_interface_table_get(table, ifindex);
		if (!iface)
			continue;

		mos_interface *o = &rep->ifaces[rep->ifaces_count++];
		snprintf(o->name, sizeof(o->name), "%s", iface->name);
		o->index = ifindex;
		o->type = (mos_interface_type)iface->type;
		o->mtu = iface->mtu;
		memcpy(o->mac, iface->mac, sizeof(o->mac));

		for (uint32_t i = 0; i < iface->n_ip6_addrs && o->addrs_count < 8; i++) {
			mos_ip6_prefix *p = &o->addrs[o->addrs_count++];
			memcpy(p->addr, iface->ip6_addrs[i], sizeof(p->addr));
			p->len = iface->prefixes ? iface->prefixes[i] : 128;
		}

		if (iface->backend)
			snprintf(o->backend, sizeof(o->backend), "%s", iface->backend->name);
	}

	rep->next_cursor = ifindex < MNET_MAX_INTERFACES ? ifindex : 0;
}

static void list_adjs(struct mctrl_instance *mi, uint32_t cursor, mos_reply *rep)
{
	void **modules = mi->glts_store.modules;
	struct mnet_fib_adj_table *table = modules[MNET_WM_ADJ_TABLE];
	struct mnet_interface_table *ifaces = modules[MNET_WM_IFACE_TABLE];
	static const mnet_ether_mac_t no_mac = {0};

	uint32_t slot = cursor ? cursor : 1;
	for (; slot < MNET_FIB_ADJ_MAX_N && rep->adjs_count < LIST_PAGE; slot++) {
		struct mnet_fib_adj *adj = mnet_fib_adj_table_get(table, slot);
		if (!adj)
			continue;

		mos_adj *o = &rep->adjs[rep->adjs_count++];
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

	rep->next_cursor = slot < MNET_FIB_ADJ_MAX_N ? slot : 0;
}

static void list_lkos(struct mctrl_instance *mi, uint32_t cursor, mos_reply *rep)
{
	struct mnet_fib_lko_table *table = mi->glts_store.modules[MNET_WM_LKO_TABLE];

	uint32_t slot = cursor ? cursor : 1;
	for (; slot < MNET_FIB_LKO_MAX_N && rep->lkos_count < LIST_PAGE; slot++) {
		struct mnet_fib_lko *lko = mnet_fib_lko_table_get(table, slot);
		if (!lko)
			continue;

		mos_lko *o = &rep->lkos[rep->lkos_count++];
		snprintf(o->name, sizeof(o->name), "%s",
			 mctrl_slot_to_name(mi, MNET_WM_LKO_TABLE, slot));
		o->index = slot;
		o->type = (mos_lko_type)lko->next_type;

		int target_module = lko_target_module(lko->next_type);
		if (target_module >= 0) {
			o->target_index = lko->index;
			snprintf(o->target_name, sizeof(o->target_name), "%s",
				 mctrl_slot_to_name(mi, (uint8_t)target_module, lko->index));
		}
	}

	rep->next_cursor = slot < MNET_FIB_LKO_MAX_N ? slot : 0;
}

static void list_routes(struct mctrl_instance *mi, uint32_t cursor, mos_reply *rep)
{
	struct mnet_fib_lpm_hash_table *table = mi->glts_store.modules[MNET_WM_ROUTE_TABLE];

	uint32_t b = cursor;
	for (; b < MNET_LPM_HASH_BUCKET_N; b++) {
		mnet_fib_lpm_hash_bucket_t *bucket = &table->buckets[b];

		uint32_t n = 0;
		for (int i = 0; i < MNET_LPM_HASH_BUCKET_SIZE; i++)
			n += bucket->tags[i] != 0;

		/* Whole buckets only, so the cursor never points into one */
		if (rep->routes_count + n > LIST_PAGE)
			break;

		for (int i = 0; i < MNET_LPM_HASH_BUCKET_SIZE; i++) {
			if (bucket->tags[i] == 0)
				continue;

			struct mnet_fib_lpm_hash_value *e = &bucket->entries[i];
			mos_route *o = &rep->routes[rep->routes_count++];
			o->fib_index = (uint32_t)(e->meta >> 32) & 0x7fffffff;
			o->has_prefix = true;
			memcpy(o->prefix.addr, &e->addr_hi, 8);
			memcpy(o->prefix.addr + 8, &e->addr_lo, 8);
			o->prefix.len = (uint8_t)e->meta;
			o->lko_index = e->lko_idx;
			snprintf(o->lko_name, sizeof(o->lko_name), "%s",
				 mctrl_slot_to_name(mi, MNET_WM_LKO_TABLE, e->lko_idx));
		}
	}

	rep->next_cursor = b < MNET_LPM_HASH_BUCKET_N ? b : 0;
}

static void list_seg6_locals(struct mctrl_instance *mi, uint32_t cursor, mos_reply *rep)
{
	struct mnet_fib_seg6_local_table *table = mi->glts_store.modules[MNET_WM_SEG6_LOCAL_TABLE];

	uint32_t slot = cursor ? cursor : 1;
	for (; slot < MNET_FIB_SEG6_MAX_N && rep->seg6_locals_count < LIST_PAGE; slot++) {
		struct mnet_fib_seg6_local_entry *s = mnet_fib_seg6_local_table_get(table, slot);
		if (!s)
			continue;

		mos_seg6_local *o = &rep->seg6_locals[rep->seg6_locals_count++];
		snprintf(o->name, sizeof(o->name), "%s",
			 mctrl_slot_to_name(mi, MNET_WM_SEG6_LOCAL_TABLE, slot));
		o->index = slot;
		o->behavior = (mos_seg6_local_behavior)s->behavior;
		o->vrf_index = s->vrf_idx;

		if (s->behavior == MNET_SEG6_LOCAL_END_X) {
			o->adj_index = s->adj_idx;
			snprintf(o->adj_name, sizeof(o->adj_name), "%s",
				 mctrl_slot_to_name(mi, MNET_WM_ADJ_TABLE, s->adj_idx));
		}
	}

	rep->next_cursor = slot < MNET_FIB_SEG6_MAX_N ? slot : 0;
}

/* Source and SIDs are read back out of the prebuilt rewrite header */
static void list_seg6_encaps(struct mctrl_instance *mi, uint32_t cursor, mos_reply *rep)
{
	struct mnet_fib_seg6_encap_table *table = mi->glts_store.modules[MNET_WM_SEG6_ENCAP_TABLE];

	uint32_t slot = cursor ? cursor : 1;
	for (; slot < MNET_FIB_SEG6_MAX_N && rep->seg6_encaps_count < LIST_PAGE; slot++) {
		struct mnet_fib_seg6_encap_entry *e = mnet_fib_seg6_encap_table_get(table, slot);
		if (!e)
			continue;

		mos_seg6_encap *o = &rep->seg6_encaps[rep->seg6_encaps_count++];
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

	rep->next_cursor = slot < MNET_FIB_SEG6_MAX_N ? slot : 0;
}

static int list(struct mctrl_instance *mi, const mos_list *l, mos_reply *rep)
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

/* Implements mctrl.c; For the unikernel, the main is defined in unikraft/main.c*/
int mctrl_handle_request(struct mctrl_instance *instance, uint8_t *buf, uint32_t len,
			 uint8_t *reply, uint32_t reply_len)
{
	if (!instance || !reply)
		return -EINVAL;

	/* Static: too big for the stack, and requests are handled one at a time */
	static mos_request req;
	static mos_reply rep;
	req = (mos_request)mos_request_init_zero;
	rep = (mos_reply)mos_reply_init_zero;

	pb_istream_t is = pb_istream_from_buffer(buf, len);
	if (!pb_decode(&is, mos_request_fields, &req)) {
		return -EBADMSG;
	}

	int res;
	switch (req.which_op) {
	case mos_request_adj_set_tag:
		res = adj_set(instance, &req.op.adj_set, &rep.index);
		break;
	case mos_request_adj_del_tag:
		res = named_del(instance, MNET_WM_ADJ_TABLE, req.op.adj_del, mapi_adj_clear);
		break;
	case mos_request_lko_set_tag:
		res = lko_set(instance, &req.op.lko_set, &rep.index);
		break;
	case mos_request_lko_del_tag:
		res = named_del(instance, MNET_WM_LKO_TABLE, req.op.lko_del, mapi_lko_clear);
		break;
	case mos_request_route_add_tag:
		res = route_add(instance, &req.op.route_add);
		break;
	case mos_request_route_del_tag:
		res = route_del(instance, &req.op.route_del);
		break;
	case mos_request_seg6_local_set_tag:
		res = seg6_local_set(instance, &req.op.seg6_local_set, &rep.index);
		break;
	case mos_request_seg6_local_del_tag:
		res = named_del(instance, MNET_WM_SEG6_LOCAL_TABLE, req.op.seg6_local_del,
				mapi_seg6_local_clear);
		break;
	case mos_request_seg6_encap_set_tag:
		res = seg6_encap_set(instance, &req.op.seg6_encap_set, &rep.index);
		break;
	case mos_request_seg6_encap_del_tag:
		res = named_del(instance, MNET_WM_SEG6_ENCAP_TABLE, req.op.seg6_encap_del,
				mapi_seg6_encap_clear);
		break;
	case mos_request_list_tag:
		res = list(instance, &req.op.list, &rep);
		break;
	case mos_request_dcores_start_tag:
		MLIB_LOG_INFO("mctrl: start request received. starting dcores...");
		__atomic_store_n(&instance->mctrl__atomic_global_dcores_start, 1, __ATOMIC_RELEASE);
		res = 0;
		break;

	default:
		/* iface set/del: a port added at runtime would never be polled yet */
		res = -EOPNOTSUPP;
	}

	rep.id = req.id;
	rep.err = res;

	pb_ostream_t os = pb_ostream_from_buffer(reply, reply_len);
	if (!pb_encode(&os, mos_reply_fields, &rep)) {
		return -EBADMSG;
	}

	return (int)os.bytes_written;
}
