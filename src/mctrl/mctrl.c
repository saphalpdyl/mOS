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
#include "mos/mctrl/net_stack.h"
#include "mos/mlib/core/log.h"
#include "mos/mlib/graph/worker.h"
#include "mos/mnet/control/ping.h"
#include "mos/mnet/control/punt.h"
#include "mos/mnet/control/punt_device.h"
#include "mos/mnet/crypto/ipsec.h"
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
#include "mos/mnet/ip6/ip6_neigh.h"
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
#define MCTRL_IFACE_ADDR_ADD_OP_LIMIT 6 /* Can only add 6 addrs at a time */

struct iface_add_addr_op_arg {
	struct mnet_interface *iface;
	mnet_ip6_t addrs[MCTRL_IFACE_ADDR_ADD_OP_LIMIT];
	uint32_t prefixes[MCTRL_IFACE_ADDR_ADD_OP_LIMIT];
	uint8_t n_addrs;
	uint8_t is_link_local;
};

_Static_assert(sizeof(struct iface_add_addr_op_arg) <= MCTRL_BARRIER_OP_ARGS_MAX_SIZE, "");

static void iface_add_addr_op(struct mctrl_instance *mi, void *a)
{
	(void)mi;

	struct iface_add_addr_op_arg *arg = a;
	struct mnet_interface *iface = arg->iface;

	uint32_t start_addr;
	if (arg->is_link_local) {
		/* VERIFY: Don't trust on the fact that the request handler verified since barrier
		 * ops is asynchronous */
		if (arg->n_addrs + iface->n_ip6_link_local_addrs > MNET_IFACEADDR_RANGE_LL_N)
			return;

		start_addr = MNET_IFACEADDR_RANGE_LL_START + iface->n_ip6_link_local_addrs;
		iface->n_ip6_link_local_addrs += arg->n_addrs;

	} else {
		if (arg->n_addrs + iface->n_ip6_global_addrs > MNET_IFACEADDR_RANGE_GLOBAL_N)
			return;

		start_addr = MNET_IFACEADDR_RANGE_GLOBAL_START + iface->n_ip6_global_addrs;
		iface->n_ip6_global_addrs += arg->n_addrs;
	}

	iface->n_ip6_addrs += arg->n_addrs;

	for (size_t i = 0; i < arg->n_addrs; i++) {
		memcpy(iface->ip6_addrs[start_addr + i], arg->addrs[i], sizeof(mnet_ip6_t));
		iface->prefixes[start_addr + i] = arg->prefixes[i];
	}
}

int iface_add_addr(struct mctrl_instance *mi, const mos_interface_add_addr *a)
{
	if (a->addrs_count == 0)
		return -EINVAL;

	for (pb_size_t i = 0; i < a->addrs_count; i++) {
		if (a->addrs[i].len > 128)
			return -EINVAL;
	}

	if (a->addrs_count > MCTRL_IFACE_ADDR_ADD_OP_LIMIT)
		return -E2BIG;

	int ifindex = iface_by_name(mi->glts_store.modules, a->name);
	if (ifindex < 0)
		return ifindex;

	struct mnet_interface_table *iface_table = mi->glts_store.modules[MNET_WM_IFACE_TABLE];
	MOS_ASSERT(iface_table != NULL);

	struct mnet_interface *iface = mnet_interface_table_get(iface_table, ifindex);
	if (!iface) {
		return -EINVAL;
	}

	/* Check if we have space */
	if (a->is_link_local) {
		if (a->addrs_count > (MNET_IFACEADDR_RANGE_LL_N - iface->n_ip6_link_local_addrs))
			return -ENOBUFS;
	} else {
		if (a->addrs_count > (MNET_IFACEADDR_RANGE_GLOBAL_N - iface->n_ip6_global_addrs))
			return -ENOBUFS;
	}

	struct mctrl_barrier_op_entry op = {
		.run = iface_add_addr_op,
	};
	struct iface_add_addr_op_arg *arg = (void *)op.args;

	arg->iface = iface;
	arg->n_addrs = a->addrs_count;
	arg->is_link_local = a->is_link_local ? 1 : 0;

	for (size_t i = 0; i < a->addrs_count; i++) {
		memcpy(arg->addrs[i], a->addrs[i].addr, sizeof(mnet_ip6_t));
		arg->prefixes[i] = a->addrs[i].len;
	}

	if (mctrl_barrier_op_push(&mi->barrier_ops, op) != 0) {
		return -1;
	}

	MOS_RCU_STORE_FENCED(mi->mctrl__atomic_global_dcores_barrier, 1);

	return 0;
}

struct iface_slot_op_arg {
	uint32_t ifindex;
};

_Static_assert(sizeof(struct iface_slot_op_arg) <= MCTRL_BARRIER_OP_ARGS_MAX_SIZE, "");

/* Live or still queued */
static int iface_name_taken(struct mnet_interface_table *table, const char *name)
{
	for (uint32_t i = 0; i < MNET_MAX_INTERFACES; i++) {
		uint8_t flags = MOS_RCU_LOAD(table->ifaces[i].flags);
		if ((flags & (MNET_INTERFACE_FLAG_USED | MNET_INTERFACE_FLAG_PENDING)) &&
		    strcmp(table->ifaces[i].name, name) == 0)
			return 1;
	}

	return 0;
}

static int barrier_op_queue(struct mctrl_instance *mi, void (*run)(struct mctrl_instance *, void *),
			    uint32_t ifindex)
{
	struct mctrl_barrier_op_entry op = {
		.run = run,
	};
	struct iface_slot_op_arg *arg = (void *)op.args;
	arg->ifindex = ifindex;

	if (mctrl_barrier_op_push(&mi->barrier_ops, op) != 0)
		return -EBUSY;

	MOS_RCU_STORE_FENCED(mi->mctrl__atomic_global_dcores_barrier, 1);
	return 0;
}

static void iface_set_op(struct mctrl_instance *mi, void *a)
{
	struct iface_slot_op_arg *arg = a;
	struct mnet_interface_table *table = mi->glts_store.modules[MNET_WM_IFACE_TABLE];
	struct mnet_interface *iface = &table->ifaces[arg->ifindex];

	uint8_t flags = MOS_RCU_LOAD(iface->flags);
	if (!(flags & MNET_INTERFACE_FLAG_PENDING))
		return;

	flags = (flags & ~MNET_INTERFACE_FLAG_PENDING) | MNET_INTERFACE_FLAG_USED;
	MOS_RCU_STORE(iface->flags, flags);
	table->n_interfaces++;
}

/* Non-port types only: a port also needs its backend opened and RX/TX nodes on every worker */
/* Any interface's global address; control plane only */
static int ip6_addr_is_mine(struct mnet_interface_table *table, const mnet_ip6_t addr)
{
	for (uint32_t ifindex = 0; ifindex < MNET_MAX_INTERFACES; ifindex++) {
		struct mnet_interface *iface = mnet_interface_table_get(table, ifindex);
		if (!iface)
			continue;

		for (uint32_t k = 0; k < iface->n_ip6_global_addrs; k++) {
			mnet_ip6_t *a = mnet_interface_global_addr_get(iface, k);
			if (a && memcmp(*a, addr, sizeof(mnet_ip6_t)) == 0)
				return 1;
		}
	}

	return 0;
}

/* TUN outer header: esp-encrypt copies it and only fills payload_len */
static int tun_hdr_build(struct mnet_interface_table *table, const mos_interface *i,
			 struct mnet_ip6_header *hdr)
{
	if (i->tun_src.size != sizeof(mnet_ip6_t) || i->tun_dst.size != sizeof(mnet_ip6_t))
		return -EINVAL;
	if (!ip6_addr_is_mine(table, i->tun_src.bytes) || ip6_addr_is_mine(table, i->tun_dst.bytes))
		return -EINVAL;

	memset(hdr, 0, sizeof(*hdr));
	hdr->labels = mos_htonl(6u << 28);
	hdr->next_hdr = MNET_IP_PROTO_ESP;
	hdr->hop_limit = 64;
	memcpy(hdr->sa, i->tun_src.bytes, sizeof(mnet_ip6_t));
	memcpy(hdr->da, i->tun_dst.bytes, sizeof(mnet_ip6_t));
	return 0;
}

int iface_set(struct mctrl_instance *mi, const mos_interface *i, uint32_t *out_slot)
{
	struct mnet_interface_table *table = mi->glts_store.modules[MNET_WM_IFACE_TABLE];
	MOS_ASSERT(table != NULL);

	if (i->type == mos_interface_type_INTERFACE_TYPE_PORT)
		return -EOPNOTSUPP;
	if (i->type == mos_interface_type_INTERFACE_TYPE_UNSPEC || i->backend[0] ||
	    i->backend_args[0])
		return -EINVAL;

	int is_tun = i->type == mos_interface_type_INTERFACE_TYPE_TUN;
	if (!is_tun && (i->tun_src.size || i->tun_dst.size))
		return -EINVAL;

	struct mnet_ip6_header tun_hdr;
	if (is_tun) {
		int err = tun_hdr_build(table, i, &tun_hdr);
		if (err < 0)
			return err;
	}

	size_t name_len = strnlen(i->name, sizeof(i->name));
	if (name_len == 0 || name_len >= sizeof(table->ifaces[0].name))
		return -EINVAL;
	if (iface_name_taken(table, i->name))
		return -EEXIST;

	mnet_ip6_t addrs[MNET_IFACEADDR_RANGE_TOTAL_N];
	uint8_t prefixes[MNET_IFACEADDR_RANGE_TOTAL_N];
	uint32_t n_ll = 0, n_global = 0;

	if (i->addrs_count > MNET_IFACEADDR_RANGE_TOTAL_N)
		return -ENOBUFS;

	for (pb_size_t k = 0; k < i->addrs_count; k++) {
		memcpy(addrs[k], i->addrs[k].addr, sizeof(mnet_ip6_t));
		if (i->addrs[k].len > 128 || mnet_ip6_is_unspecified(addrs[k]))
			return -EINVAL;

		prefixes[k] = (uint8_t)i->addrs[k].len;
		if (mnet_ip6_is_link_local(addrs[k]))
			n_ll++;
		else
			n_global++;
	}

	if (n_ll > MNET_IFACEADDR_RANGE_LL_N || n_global > MNET_IFACEADDR_RANGE_GLOBAL_N)
		return -ENOBUFS;

	/* Reserved ifindexes start at MNET_INTERFACE_RES_DEFAULT_LO */
	uint32_t slot;
	for (slot = 0; slot < MNET_INTERFACE_RES_DEFAULT_LO; slot++) {
		if (MOS_RCU_LOAD(table->ifaces[slot].flags) == 0)
			break;
	}
	if (slot == MNET_INTERFACE_RES_DEFAULT_LO)
		return -ENOSPC;

	/* The push below must not fail once the slot is filled */
	if (mctrl_barrier_op_count(&mi->barrier_ops) == MCTRL_BARRIER_OP_MAX_N)
		return -EBUSY;

	/* Not USED yet, so no dcore reads it */
	struct mnet_interface *iface = &table->ifaces[slot];
	memset(iface, 0, sizeof(*iface));
	memcpy(iface->name, i->name, name_len); /* checked < sizeof(name); zeroed above */
	iface->ifindex = slot;
	iface->type = (uint8_t)i->type;
	iface->mtu = i->mtu ? i->mtu : 1500;
	memcpy(iface->mac, i->mac, sizeof(iface->mac));
	iface->n_ip6_addrs =
		mnet_interface_addrs_setup_from_config(iface, addrs, prefixes, i->addrs_count);
	if (is_tun)
		iface->precomputed_ip6_tun_hdr = tun_hdr;
	MOS_RCU_STORE(iface->flags, MNET_INTERFACE_FLAG_PENDING);

	int res = barrier_op_queue(mi, iface_set_op, slot);
	if (res != 0)
		return res;

	*out_slot = slot;
	return 0;
}

static void iface_del_op(struct mctrl_instance *mi, void *a)
{
	struct iface_slot_op_arg *arg = a;
	struct mnet_interface_table *table = mi->glts_store.modules[MNET_WM_IFACE_TABLE];
	struct mnet_interface *iface = &table->ifaces[arg->ifindex];

	/* A second del of the same name was queued before the first ran */
	if (!(MOS_RCU_LOAD(iface->flags) & MNET_INTERFACE_FLAG_USED))
		return;

	/* Every dcore is parked, so nothing still points into the slot */
	memset(iface, 0, sizeof(*iface));
	table->n_interfaces--;
}

int iface_del(struct mctrl_instance *mi, const char *name)
{
	void **modules = mi->glts_store.modules;
	struct mnet_interface_table *table = modules[MNET_WM_IFACE_TABLE];
	struct mnet_fib_adj_table *adjs = modules[MNET_WM_ADJ_TABLE];
	MOS_ASSERT(table != NULL);
	MOS_ASSERT(adjs != NULL);

	int ifindex = iface_by_name(modules, name);
	if (ifindex < 0)
		return ifindex;

	struct mnet_interface *iface = mnet_interface_table_get(table, (uint32_t)ifindex);
	if (iface->type == MNET_INTERFACE_TYPE_PORT)
		return -EOPNOTSUPP;
	if (iface->builtin || ifindex >= MNET_INTERFACE_RES_DEFAULT_LO)
		return -EPERM;

	for (uint32_t slot = 1; slot < MNET_FIB_ADJ_MAX_N; slot++) {
		struct mnet_fib_adj *adj = mnet_fib_adj_table_get(adjs, slot);
		if (adj && adj->tx_if == (uint32_t)ifindex)
			return -EBUSY;
	}

	/* Unprotect first: its SAs would point at a reused ifindex */
	const struct mctrl_tun_protect *prot = &mi->tun_protect[ifindex];
	if (prot->sa_out || prot->n_in)
		return -EBUSY;

	return barrier_op_queue(mi, iface_del_op, (uint32_t)ifindex);
}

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
	if (is_new && (slot = FREE_SLOT(table, MNET_FIB_ADJ_RES_FIRST)) == 0)
		return -ENOSPC;

	struct mnet_fib_adj_config_static c = {
		.ether_type = a->ether_type ? (uint16_t)a->ether_type : MNET_ETHER_TYPE_IP6,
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
	if (is_new && (slot = FREE_SLOT(table, MNET_FIB_LKO_RES_FIRST)) == 0)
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
	if (is_new && (slot = FREE_SLOT(table, MNET_FIB_SEG6_RES_FIRST)) == 0)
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
	if (is_new && (slot = FREE_SLOT(table, MNET_FIB_SEG6_RES_FIRST)) == 0)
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

/* -EEXIST for an existing name. The slot fixes the SPI (BASE + slot), so mOS picks both */
int ipsec_sa_add(struct mctrl_instance *mi, const mos_ipsec_sa_add *a, uint32_t *out_slot)
{
	void **modules = mi->glts_store.modules;
	struct mnet_ipsec_sad_k_table *k_table = modules[MNET_WM_IPSEC_SAD_K_TABLE];
	MOS_ASSERT(k_table != NULL);

	uint32_t slot;
	int res = object_key(mi, MNET_WM_IPSEC_SAD_K_TABLE, a->name, 0, 0, &slot);
	if (res < 0)
		return res;
	if (slot != 0)
		return -EEXIST;
	if ((slot = FREE_SLOT(k_table, MNET_IPSEC_SA_MAX_N)) == 0)
		return -ENOSPC;

	/* Inbound SPIs are ours (BASE + slot); outbound ones are the peer's */
	if (!a->outbound && a->spi != 0)
		return -EINVAL;

	struct mnet_ipsec_sad_config_static c = {
		.spi = a->outbound ? a->spi : MNET_IPSEC_SA_SPI_BASE + slot,
		.is_outbound = a->outbound,
	};
	memcpy(c.key, a->key, sizeof(c.key));
	memcpy(c.salt, a->salt, sizeof(c.salt));

	res = mapi_ipsec_sas_set(modules, slot, &c);
	memset(c.key, 0, sizeof(c.key));
	if (res < 0)
		return res;

	if ((res = mctrl_name_set(mi, MNET_WM_IPSEC_SAD_K_TABLE, slot, a->name)) < 0) {
		mnet_ipsec_sad_k_table_clear(k_table, slot);
		return res;
	}

	mi->ipsec_sa_meta[slot] = (struct mctrl_ipsec_sa_meta){.outbound = a->outbound};
	*out_slot = slot;
	return 0;
}

_Static_assert(MCTRL_IPSEC_SA_MAX_N == MNET_IPSEC_SA_MAX_N, "ipsec_sa_meta covers every K slot");
_Static_assert(sizeof(((struct mnet_interface *)0)->inbound_SA_slots) ==
		       MCTRL_TUN_SA_IN_MAX * sizeof(uint32_t),
	       "mctrl_tun_protect mirrors the interface's inbound slots");

struct tun_protect_op_arg {
	uint32_t ifindex;
	struct mctrl_tun_protect old;
	struct mctrl_tun_protect new;
};

_Static_assert(sizeof(struct tun_protect_op_arg) <= MCTRL_BARRIER_OP_ARGS_MAX_SIZE, "");

/* dcores are parked: K entries are written in place (the copy _get returns) */
static void sa_set_tun(struct mnet_ipsec_sad_k_table *k_table, uint32_t slot, uint32_t ifindex,
		       uint8_t bound)
{
	struct mnet_ipsec_sad_k_entry *k = mnet_ipsec_sad_k_table_get(k_table, slot);
	if (!k)
		return;
	k->tun_ifindex = ifindex;
	k->is_bound = bound;
}

static void tun_protect_op(struct mctrl_instance *mi, void *a)
{
	struct tun_protect_op_arg *arg = a;
	struct mnet_interface_table *table = mi->glts_store.modules[MNET_WM_IFACE_TABLE];
	struct mnet_ipsec_sad_k_table *k_table = mi->glts_store.modules[MNET_WM_IPSEC_SAD_K_TABLE];
	struct mnet_interface *iface = &table->ifaces[arg->ifindex];

	/* Unbind the old set first, so an SA kept in the new set ends up bound */
	if (arg->old.sa_out)
		sa_set_tun(k_table, arg->old.sa_out, 0, 0);
	for (uint32_t k = 0; k < arg->old.n_in; k++)
		sa_set_tun(k_table, arg->old.sa_in[k], 0, 0);

	iface->outbound_SA_slot = arg->new.sa_out;
	if (arg->new.sa_out)
		sa_set_tun(k_table, arg->new.sa_out, arg->ifindex, 1);

	memset(iface->inbound_SA_slots, 0, sizeof(iface->inbound_SA_slots));
	for (uint32_t k = 0; k < arg->new.n_in; k++) {
		iface->inbound_SA_slots[k] = arg->new.sa_in[k];
		sa_set_tun(k_table, arg->new.sa_in[k], arg->ifindex, 1);
	}
}

/* An SA named here, in the right direction, not protecting another tun */
static int protect_sa_slot(struct mctrl_instance *mi, const char *name, int outbound,
			   uint32_t ifindex, uint32_t *slot)
{
	*slot = mctrl_name_to_slot(mi, MNET_WM_IPSEC_SAD_K_TABLE, name);
	if (*slot == 0)
		return -ENOENT;

	const struct mctrl_ipsec_sa_meta *m = &mi->ipsec_sa_meta[*slot];
	if (m->outbound != outbound)
		return -EINVAL;
	if (m->bound && m->tun != ifindex)
		return -EBUSY;
	return 0;
}

/* Replaces the tun's whole protection. Refs pin the SAs; the barrier op publishes the rest */
int ipsec_tun_protect(struct mctrl_instance *mi, const mos_ipsec_tun_protect *p)
{
	void **modules = mi->glts_store.modules;
	struct mnet_interface_table *table = modules[MNET_WM_IFACE_TABLE];
	struct mnet_ipsec_sad_k_table *k_table = modules[MNET_WM_IPSEC_SAD_K_TABLE];
	MOS_ASSERT(table != NULL);
	MOS_ASSERT(k_table != NULL);

	int ifindex = iface_by_name(modules, p->tun_name);
	if (ifindex < 0)
		return ifindex;
	if (mnet_interface_table_get(table, (uint32_t)ifindex)->type != MNET_INTERFACE_TYPE_TUN)
		return -EINVAL;

	struct mctrl_tun_protect new = {0};
	int res;
	if (p->sa_out[0] &&
	    (res = protect_sa_slot(mi, p->sa_out, 1, (uint32_t)ifindex, &new.sa_out)) < 0)
		return res;

	for (pb_size_t k = 0; k < p->sa_in_count; k++) {
		if ((res = protect_sa_slot(mi, p->sa_in[k], 0, (uint32_t)ifindex,
					   &new.sa_in[new.n_in])) < 0)
			return res;
		for (uint32_t j = 0; j < new.n_in; j++) {
			if (new.sa_in[j] == new.sa_in[new.n_in])
				return -EINVAL;
		}
		new.n_in++;
	}

	/* The push below must not fail once refs and meta changed */
	if (mctrl_barrier_op_count(&mi->barrier_ops) == MCTRL_BARRIER_OP_MAX_N)
		return -EBUSY;

	struct tun_protect_op_arg arg = {.ifindex = (uint32_t)ifindex, .old = mi->tun_protect[ifindex],
					 .new = new};

	if (arg.old.sa_out) {
		mnet_ipsec_sad_k_table_unref(k_table, arg.old.sa_out);
		mi->ipsec_sa_meta[arg.old.sa_out].bound = 0;
	}
	for (uint32_t k = 0; k < arg.old.n_in; k++) {
		mnet_ipsec_sad_k_table_unref(k_table, arg.old.sa_in[k]);
		mi->ipsec_sa_meta[arg.old.sa_in[k]].bound = 0;
	}

	if (new.sa_out) {
		mnet_ipsec_sad_k_table_ref(k_table, new.sa_out);
		mi->ipsec_sa_meta[new.sa_out].bound = 1;
		mi->ipsec_sa_meta[new.sa_out].tun = (uint32_t)ifindex;
	}
	for (uint32_t k = 0; k < new.n_in; k++) {
		mnet_ipsec_sad_k_table_ref(k_table, new.sa_in[k]);
		mi->ipsec_sa_meta[new.sa_in[k]].bound = 1;
		mi->ipsec_sa_meta[new.sa_in[k]].tun = (uint32_t)ifindex;
	}

	mi->tun_protect[ifindex] = new;

	struct mctrl_barrier_op_entry op = {.run = tun_protect_op};
	memcpy(op.args, &arg, sizeof(arg));
	mctrl_barrier_op_push(&mi->barrier_ops, op);
	MOS_RCU_STORE_FENCED(mi->mctrl__atomic_global_dcores_barrier, 1);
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
			p->len = iface->prefixes[MNET_IFACEADDR_RANGE_LL_START + i];
		}

		for (uint32_t i = 0; i < iface->n_ip6_global_addrs && o->addrs_count < 16; i++) {
			mos_ip6_prefix *p = &o->addrs[o->addrs_count++];

			mnet_ip6_t *addr = mnet_interface_global_addr_get(iface, i);
			if (!addr) {
				MLIB_LOG_ERR("mctrl: could not fetch global addr");
				continue;
			}

			memcpy(p->addr, addr, sizeof(p->addr));
			p->len = iface->prefixes[MNET_IFACEADDR_RANGE_GLOBAL_START + i];
		}

		if (iface->backend)
			snprintf(o->backend, sizeof(o->backend), "%s", iface->backend->name);

		if (iface->type == MNET_INTERFACE_TYPE_TUN) {
			o->tun_src.size = o->tun_dst.size = sizeof(mnet_ip6_t);
			memcpy(o->tun_src.bytes, iface->precomputed_ip6_tun_hdr.sa, sizeof(mnet_ip6_t));
			memcpy(o->tun_dst.bytes, iface->precomputed_ip6_tun_hdr.da, sizeof(mnet_ip6_t));
		}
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

void list_neighs(struct mctrl_instance *mi, uint32_t cursor, mos_reply *rep)
{
	mos_neigh_list *out = &rep->result.neighs;
	rep->which_result = mos_reply_neighs_tag;

	struct mnet_neigh_cache_table *table = mi->glts_store.modules[MNET_WM_NEIGH_CACHE_TABLE];
	struct mnet_interface_table *ifaces = mi->glts_store.modules[MNET_WM_IFACE_TABLE];
	MOS_ASSERT(table != NULL);
	MOS_ASSERT(ifaces != NULL);

	uint32_t slot = cursor ? cursor : mnet_neigh_cache_table_IDX_FIRST;
	for (; slot < MNET_NEIGH_CACHE_MAX_N && out->neighs_count < LIST_PAGE; slot++) {
		struct mnet_neigh_cache_entry *e = mnet_neigh_cache_table_get(table, slot);
		if (!e)
			continue;

		mos_neigh *o = &out->neighs[out->neighs_count++];
		o->index = slot;
		o->iface_index = e->ifindex;

		struct mnet_interface *iface = mnet_interface_table_get(ifaces, e->ifindex);
		if (iface)
			snprintf(o->iface_name, sizeof(o->iface_name), "%s", iface->name);

		memcpy(o->addr, e->neigh_addr, sizeof(o->addr));
		memcpy(o->mac, e->neigh_mac, sizeof(o->mac));
		o->state = (mos_neigh_state)e->state;
		o->is_router = e->is_router;
		o->adj_index = e->adj_idx;
		snprintf(o->adj_name, sizeof(o->adj_name), "%s",
			 mctrl_slot_to_name(mi, MNET_WM_ADJ_TABLE, e->adj_idx));
	}

	out->next_cursor = slot < MNET_NEIGH_CACHE_MAX_N ? slot : 0;
}

/* SPI and counters only; keys and salts stay in the dataplane */
void list_ipsec_sas(struct mctrl_instance *mi, uint32_t cursor, mos_reply *rep)
{
	mos_ipsec_sa_list *out = &rep->result.ipsec_sas;
	rep->which_result = mos_reply_ipsec_sas_tag;

	struct mnet_ipsec_sad_k_table *k_table = mi->glts_store.modules[MNET_WM_IPSEC_SAD_K_TABLE];
	struct mnet_ipsec_sad_c_table *c_table = mi->glts_store.modules[MNET_WM_IPSEC_SAD_C_TABLE];
	MOS_ASSERT(k_table != NULL);
	MOS_ASSERT(c_table != NULL);

	uint32_t slot = cursor ? cursor : mnet_ipsec_sad_k_table_IDX_FIRST;
	for (; slot < MNET_IPSEC_SA_MAX_N && out->ipsec_sas_count < LIST_PAGE; slot++) {
		struct mnet_ipsec_sad_k_entry *k = mnet_ipsec_sad_k_table_get(k_table, slot);
		if (!k)
			continue;

		mos_ipsec_sa *o = &out->ipsec_sas[out->ipsec_sas_count++];
		o->index = slot;
		o->spi = mos_ntohl(k->spi);
		snprintf(o->name, sizeof(o->name), "%s",
			 mctrl_slot_to_name(mi, MNET_WM_IPSEC_SAD_K_TABLE, slot));

		const struct mctrl_ipsec_sa_meta *m = &mi->ipsec_sa_meta[slot];
		o->outbound = m->outbound;
		if (m->bound) {
			struct mnet_interface_table *ifaces =
				mi->glts_store.modules[MNET_WM_IFACE_TABLE];
			struct mnet_interface *tun = mnet_interface_table_get(ifaces, m->tun);
			if (tun)
				snprintf(o->tun_name, sizeof(o->tun_name), "%s", tun->name);
		}

		struct mnet_ipsec_sad_c_entry *c = mnet_ipsec_sad_c_table_get(c_table, slot);
		if (c) {
			o->seq_number = MOS_RCU_LOAD(c->seq_number);
			o->anti_replay_window = MOS_RCU_LOAD(c->anti_replay_window);
		}
	}

	out->next_cursor = slot < MNET_IPSEC_SA_MAX_N ? slot : 0;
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
	case mos_object_type_OBJECT_NEIGH:
		list_neighs(mi, l->cursor, rep);
		return 0;
	case mos_object_type_OBJECT_IPSEC_SA:
		list_ipsec_sas(mi, l->cursor, rep);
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

static void el_add(mos_el_state *out, const struct mctrl_event *evt, int queued, uint64_t now)
{
	if (out->events_count >= sizeof(out->events) / sizeof(out->events[0]))
		return;

	mos_el_event *o = &out->events[out->events_count++];
	snprintf(o->name, sizeof(o->name), "%s", evt->name);
	o->queued = queued;
	if (!queued)
		o->due_in_ms = ((int64_t)evt->deadline - (int64_t)now) / 1000000;
}

int el_get_state(struct mctrl_instance *mi, mos_reply *rep)
{
	struct mctrl_event_loop *l = &mi->master_loop;
	mos_el_state *out = &rep->result.el;
	rep->which_result = mos_reply_el_tag;

	uint64_t now = MOS_TIME_NOW_NS();
	out->n_timers = l->n__timer_q;
	out->n_processed = l->n_events_processed;

	for (uint32_t i = 0; i < l->n__timer_q; i++)
		el_add(out, l->_timer_q[i], 0, now);

	/* Cancelled entries stay in the ring as NULL */
	for (uint32_t pos = l->_q.head; pos != l->_q.tail; pos++) {
		struct mctrl_event *evt = *mctrl_event_q_get_item_at(&l->_q, pos);
		if (!evt)
			continue;
		out->n_queued++;
		el_add(out, evt, 1, now);
	}

	return 0;
}
