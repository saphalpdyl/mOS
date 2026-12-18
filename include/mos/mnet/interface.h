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

/* Port capabilties for. eg. null driver is purely tx*/
#define MNET_IF_CAP_RX	  (1u << 0)
#define MNET_IF_CAP_TX	  (1u << 1)
#define MNET_IF_CAP_RX_MQ (1u << 2)
#define MNET_IF_CAP_TX_MQ (1u << 3)

#include "mos/common.h"
#include "mos/mlib/core/buffer.h"
#include "mos/mlib/core/buffer_pool.h"
#include "mos/mlib/core/rcu.h"
#include "mos/mlib/graph/worker.h"
#include "mos/mnet/ethernet/mac.h"

#include "ip6/ip6.h"

struct mnet_interface;

struct mlib_interface_config {
	const char *name;
	uint8_t type; /* MNET_INTERFACE_TYPE_* */
	uint32_t ifindex;
	uint32_t mtu;

	mnet_ether_mac_t mac;

	mnet_ip6_t *ip6_addrs;
	uint8_t *prefixes;
	uint32_t n_ip6_addrs;

	/* TYPE_PORT only */
	const char *backend;
	const char *backend_args;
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

	mnet_ip6_t *ip6_addrs;
	uint8_t *prefixes;
	uint32_t n_ip6_addrs;

	uint8_t type;
	/* Only present for TYPE_PORT interfaces */
	const struct mnet_interface_backend *backend;
	void *port;    /* backend-private, from global_opens */
	uint32_t caps; /* MNET_IF_CAP_* from global_open */
	uint8_t builtin;
};

struct __attribute__((aligned(MLIB_CACHE_LINE_SIZE))) mnet_interface_static_node {
	struct mlib_interface_config config;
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

/* Copies iface into slot ifindex. -EINVAL out of range, -EEXIST if the slot is used */
int mnet_interface_table_set(struct mnet_interface_table *table, uint32_t ifindex,
			     const struct mnet_interface *iface);
/* Closes the port, if any, and frees the slot */
int mnet_interface_table_clear(struct mnet_interface_table *table, uint32_t ifindex);

void mnet_interface_table_reclaim(struct mnet_interface_table *table);

int mnet_interface_global_open_all(void **modules, const struct mlib_interface_config *configs,
				   uint32_t n_configs);

#endif // MOS_INTERFACE_H
