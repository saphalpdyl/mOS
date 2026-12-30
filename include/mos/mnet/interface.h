/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_INTERFACE_H
#define MOS_INTERFACE_H

#define MNET_MAX_INTERFACES 64

#define MNET_INTERFACE_TYPE_PORT 0x1
#define MNET_INTERFACE_TYPE_SUB	 0x2
#define MNET_INTERFACE_TYPE_TUN	 0x3
#define MNET_INTERFACE_TYPE_LO	 0x4

#define MNET_INTERFACE_FLAG_USED    0x1
#define MNET_INTERFACE_FLAG_RETIRED 0x2
#define MNET_INTERFACE_FLAG_ADV	    0x4
#define MNET_INTERFACE_FLAG_PENDING 0x8 /* Filled by mctrl; the barrier makes it USED */

/* Port capabilties for. eg. null driver is purely tx*/
#define MNET_IF_CAP_RX	  (1u << 0)
#define MNET_IF_CAP_TX	  (1u << 1)
#define MNET_IF_CAP_RX_MQ (1u << 2)
#define MNET_IF_CAP_TX_MQ (1u << 3)

/* interface addresses are limited. We define a range of indexes where the dataplane can expect
 * different types of addresses to be without scanning and checking each one in the hot path */
#define MNET_IFACEADDR_RANGE_LL_START 0 /* 0-th index */
#define MNET_IFACEADDR_RANGE_LL_N     4 /* first 4 addrs are link-local */
#define MNET_IFACEADDR_RANGE_GLOBAL_START \
	(MNET_IFACEADDR_RANGE_LL_START + MNET_IFACEADDR_RANGE_LL_N)
#define MNET_IFACEADDR_RANGE_GLOBAL_N 11

#define MNET_IFACEADDR_RANGE_TOTAL_N 15
#include "mos/mlib/core/log.h"

#include "ip6/ip6_hdr.h"

_Static_assert((MNET_IFACEADDR_RANGE_GLOBAL_N + MNET_IFACEADDR_RANGE_LL_N) ==
		       MNET_IFACEADDR_RANGE_TOTAL_N,
	       "These must match. interface addrs are on the stack");

/* Reserved ifindexes */
#define MNET_INTERFACE_RES_PUNT	      63
#define MNET_INTERFACE_RES_CPU_PORT   62
#define MNET_INTERFACE_RES_DEFAULT_LO 61 /* Lower bound, keep it the last reserved interface */

#include "mos/common.h"
#include "mos/mlib/core/buffer.h"
#include "mos/mlib/core/buffer_pool.h"
#include "mos/mlib/core/rcu.h"
#include "mos/mlib/graph/worker.h"
#include "mos/mnet/ethernet/mac.h"

#include "ip6/ip6.h"

struct mnet_interface;

/*
 * Copied word-for-word from @RFC 4861 Sec. 6.2.1 Router Configuration Variables
 *
 * Some variables might go unused because of lack of support or alternate implementation choices.
 *
 * IMPORTANT: Protocol constants are defined in ip6_neigh.h
 * IMPORTANT: default values generator in ip6_neigh.c
 */
struct mnet_interface_nd_prefix {
	mnet_ip6_t prefix_addr;
	uint32_t prefix_length;
	uint64_t adv_valid_lifetime_s;
	uint64_t adv_preferred_lifetime_s;
	uint8_t adv_on_link_flag;
	uint8_t adv_autonomous_flag;
};

struct mnet_interface_nd_config {
	uint8_t is_router;
	uint8_t adv_send_advertisements;
	uint32_t max_rtr_adv_interval_s;
	uint32_t min_rtr_adv_interval_s;
	uint8_t adv_managed_flag;
	uint8_t adv_other_config_flag;
	uint32_t adv_link_mtu;
	uint32_t adv_reachable_time;
	uint32_t adv_retrans_timer;
	uint32_t adv_cur_hop_limit;
	uint32_t adv_default_lifetime_s;
	struct mnet_interface_nd_prefix adv_prefix_list[MNET_IFACEADDR_RANGE_GLOBAL_N];
};

struct __attribute__((aligned(MLIB_CACHE_LINE_SIZE))) mnet_interface_config {
	const char *name;
	uint8_t type; /* MNET_INTERFACE_TYPE_* */
	uint32_t ifindex;
	uint32_t mtu;

	mnet_ether_mac_t mac;

	mnet_ip6_t *ip6_addrs;
	uint8_t *prefixes;
	uint32_t n_ip6_addrs;

	uint8_t is_adv; /* Marks advertising interface for ND */

	/* TYPE_PORT only */
	const char *backend;
	const char *backend_args;

	uint8_t is_override_nd_config_default;
	struct mnet_interface_nd_config nd_config;
};

struct __attribute__((aligned(64))) mnet_interface_backend {
	char name[16];
	/* Returns how many of bufs it took; it owns (and frees) those */
	uint32_t (*tx)(void *port, void *key, const uint32_t *bufs, uint32_t n);
	/* Fills up to max fresh buffers into bufs; returns how many. Caller sets rx_if */
	uint32_t (*rx)(void *port, void *key, uint32_t *bufs, uint32_t max);

	/*
	 * args: backend-specific "key=value,..." string; iface may be written back (e.g. MAC).
	 * pool: buffers the port may hold for its whole life (e.g. NIC rx rings)
	 */
	int (*port_open_tx)(struct mnet_interface *iface, void *key, void *port);
	int (*port_open_rx)(struct mnet_interface *iface, void *key, void *port);
	int (*port_close_tx)(void *port, void *key);
	int (*port_close_rx)(void *port, void *key);
	int (*init_key_for_worker)(struct mnet_interface *iface, void **key, uint32_t worker_id,
				   uint32_t n_workers, struct mlib_worker *worker);

	int (*global_open)(struct mnet_interface *iface, const char *args, void **port);
	int (*global_start)(struct mnet_interface *iface, void *port);
	int (*global_close)(void **port);
};

struct __attribute__((aligned(MLIB_CACHE_LINE_SIZE))) mnet_interface {
	MOS_RCU(uint8_t) flags;
	char name[16];
	uint32_t ifindex;
	uint32_t mtu;

	mnet_ether_mac_t mac;

	mnet_ip6_t ip6_addrs[MNET_IFACEADDR_RANGE_TOTAL_N];
	uint8_t prefixes[MNET_IFACEADDR_RANGE_TOTAL_N];
	uint32_t n_ip6_addrs;
	uint32_t n_ip6_link_local_addrs;
	uint32_t n_ip6_global_addrs;

	/* IPSec specific things */
	uint32_t outbound_SA_slot;
	uint32_t inbound_SA_slots[4];

	struct mnet_ip6_header precomputed_ip6_tun_hdr;

	uint8_t type;
	/* Only present for TYPE_PORT interfaces */
	const struct mnet_interface_backend *backend;
	void *port;    /* backend-private, from global_opens */
	uint32_t caps; /* MNET_IF_CAP_* from global_open */
	uint8_t builtin;

	__mos_cacheline_boundary(0);
	/* Cold line */
	struct mnet_interface_nd_config nd_config;
};

static __mos_always_inline mnet_ip6_t *
mnet_interface_link_local_addr_get(struct mnet_interface *iface, uint16_t index)
{
	if (!iface || index >= iface->n_ip6_link_local_addrs) {
		return NULL;
	}

	return &iface->ip6_addrs[MNET_IFACEADDR_RANGE_LL_START + index];
}

static __mos_always_inline mnet_ip6_t *mnet_interface_global_addr_get(struct mnet_interface *iface,
								      uint16_t index)
{
	if (!iface || index >= iface->n_ip6_global_addrs) {
		return NULL;
	}

	return &iface->ip6_addrs[MNET_IFACEADDR_RANGE_GLOBAL_START + index];
}

/*
 * Converts mlib_interface_configs contigious (assumed) array of addrs in classified
 * link-local/global indexes, each with its prefix length (128 if prefixes is NULL). Heavy
 * computation; do not use in hot path
 *
 * Returns: number of successfully categorized and added addresses
 */
static __mos_always_inline int mnet_interface_addrs_setup_from_config(struct mnet_interface *iface,
								      mnet_ip6_t *source,
								      const uint8_t *prefixes,
								      uint32_t n_addrs)
{
	uint32_t n_ip6_addrs = 0;
	for (size_t i = 0; i < n_addrs; i++) {
		if (mnet_ip6_is_unspecified(source[i])) {
			MLIB_LOG_ERR("Unspecified address found");
			continue;
		}

		if (mnet_ip6_is_link_local(source[i]) &&
		    iface->n_ip6_link_local_addrs < MNET_IFACEADDR_RANGE_LL_N) {
			uint32_t slot =
				MNET_IFACEADDR_RANGE_LL_START + iface->n_ip6_link_local_addrs;
			memcpy(&iface->ip6_addrs[slot], source[i], sizeof(mnet_ip6_t));
			iface->prefixes[slot] = prefixes ? prefixes[i] : 128;
			iface->n_ip6_link_local_addrs++;

			n_ip6_addrs++;
			continue;
		}

		/* unicast */
		if (iface->n_ip6_global_addrs < MNET_IFACEADDR_RANGE_GLOBAL_N) {
			uint32_t slot =
				MNET_IFACEADDR_RANGE_GLOBAL_START + iface->n_ip6_global_addrs;
			memcpy(&iface->ip6_addrs[slot], source[i], sizeof(mnet_ip6_t));
			iface->prefixes[slot] = prefixes ? prefixes[i] : 128;
			iface->n_ip6_global_addrs++;

			n_ip6_addrs++;
			continue;
		}

		MLIB_LOG_WARN("Weird address found, not adding");
	}

	return n_ip6_addrs;
}

struct __attribute__((aligned(MLIB_CACHE_LINE_SIZE))) mnet_interface_static_node {
	struct mnet_interface_config config;
	uint8_t allow_delete;
};

#define MNET_INTERFACE_STATIC_NODE_DECLARE(name)                                 \
	__attribute__((section("mnet_interface_static_nodes"),                   \
		       __used__)) static const struct mnet_interface_static_node \
		mnet_interface_static_##name

#define MNET_REGISTER_INTERFACE_BACKEND(name)                                \
	__attribute__((section("mnet_interface_backends"),                   \
		       __used__)) static const struct mnet_interface_backend \
		mnet_interface_backend_##name

/* Indexed by ifindex; zeroed means every slot is free */
struct mnet_interface_table {
	struct mnet_interface ifaces[MNET_MAX_INTERFACES];

	/* The array is expected to have gaps; n_interfaces should not be used to loop through */
	uint16_t n_interfaces;

	struct mnet_interface retired_ifaces[MNET_MAX_INTERFACES];
	uint16_t n_retired_ifaces;
};

/* NULL if ifindex is out of range or the slot is free */
static __mos_always_inline struct mnet_interface *
mnet_interface_table_get(struct mnet_interface_table *table, uint32_t ifindex)
{
	if (ifindex >= MNET_MAX_INTERFACES)
		return NULL;

	struct mnet_interface *iface = &table->ifaces[ifindex];
	uint8_t iface_flags = MOS_RCU_LOAD(iface->flags);

	if ((!(iface_flags & MNET_INTERFACE_FLAG_USED)) ||
	    (iface_flags & MNET_INTERFACE_FLAG_RETIRED))
		return NULL;

	return iface;
}

/* RTE data for interface-rx node; used by punt-hook see @ punt.c*/
struct interface_rx_data {
	struct mnet_interface *iface;
	uint16_t default_next;
	void *key;
};

/* Copies iface into slot ifindex. -EINVAL out of range, -EEXIST if the slot is used */
int mnet_interface_table_set(struct mnet_interface_table *table, uint32_t ifindex,
			     const struct mnet_interface *iface);
/* Closes the port, if any, and frees the slot */
int mnet_interface_table_clear(struct mnet_interface_table *table, uint32_t ifindex);

void mnet_interface_table_reclaim(struct mnet_interface_table *table);

int mnet_interface_global_open_all(void **modules, const struct mnet_interface_config *configs,
				   uint32_t n_configs);

#endif // MOS_INTERFACE_H
