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

/* Port capabilties for. eg. null driver is purely tx*/
#define MNET_IF_CAP_RX (1u << 0)
#define MNET_IF_CAP_TX (1u << 1)

#include "mos/lib/core/buffer.h"
#include "mos/lib/core/buffer_pool.h"
#include "mos/lib/core/pool.h"
#include "mos/net/ethernet/mac.h"

#include "ip6/ip6.h"

struct mnet_interface;

struct __attribute__((aligned(64))) mnet_interface_backend {
	char name[16];
	/* Returns how many of bufs it took; it owns (and frees) those */
	uint32_t (*tx)(void *port, struct mlib_pool *pool, const uint32_t *bufs, uint32_t n);
	/* Fills up to max fresh buffers into bufs; returns how many. Caller sets rx_if */
	uint32_t (*rx)(void *port, struct mlib_pool *pool, uint32_t *bufs, uint32_t max);
	/*
	 * args: backend-specific "key=value,..." string; iface may be written back (e.g. MAC).
	 * pool: buffers the port may hold for its whole life (e.g. NIC rx rings)
	 */
	int (*port_open)(struct mnet_interface *iface, const char *args, struct mlib_pool *pool,
			 void **port);
	int (*port_close)(void *port);
};

struct __attribute__((aligned(MLIB_CACHE_LINE_SIZE))) mnet_interface {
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
	void *port;    /* backend-private, from port_open */
	uint32_t caps; /* MNET_IF_CAP_* from port_open */
};

#define MNET_REGISTER_INTERFACE_BACKEND(name)                                \
	__attribute__((section("mnet_interface_backends"),                   \
		       __used__)) static const struct mnet_interface_backend \
		mnet_interface_backend_##name

/*
 * Zero-based: pool index == ifindex
 * TODO: move off the pool into a static array[MNET_MAX_INTERFACES] indexed by ifindex,
 * with a valid flag per slot (allows gaps). Fill it from the GLT setup, not from config.
 */
MLIB_POOL_DECLARE(mnet_interface_pool, struct mnet_interface, IFINDEX_UNSET)

#endif // MOS_INTERFACE_H
