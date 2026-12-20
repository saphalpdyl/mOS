/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

/*
 * Punt backend ("driver"): Inspired heavily by moxy (or PMD) architecture, where the ccore is now
 * the "device", a gray box, whose implementation the driver does not need to know. It never touches
 * the head. The "device" never touches the tail.
 */

/* Port; this is what ccore uses to know which worker its polling */

#include "mos/mnet/control/punt.h"

#include "mos/mnet/interface.h"

struct mnet_punt_key {
	struct mlib_ring *tx_ring; /* From the dataplane's perspective, which ring buffer it sends
			      to/reclaims */
	struct mlib_ring *rx_ring;
	uint32_t worker_id;

	struct mlib_pool *pool;
};

static int port_close_rx(void *port, void *key)
{
	(void)port;

	struct mnet_punt_key *k = key;

	/* Return unused buffer back to the pool so they can be freed */
	struct mlib_ring *ring = k->rx_ring;
	uint64_t tail = MOS_RCU_LOAD(ring->tail);
	for (uint64_t i = ring->reclaim; i != tail; i++)
		mlib_pool_free(k->pool, ring->data[i & (ring->n_desc - 1)].buf_idx);

	mlib_ring_destroy(ring);
	free(k);

	return 0;
}

static int port_close_tx(void *port, void *key)
{
	(void)port;

	struct mnet_punt_key *k = key;
	mlib_ring_destroy(k->tx_ring);
	free(k);

	return 0;
}

static int global_close(void **port)
{
	free(*port);
	*port = NULL;

	return 0;
}

static int global_open(struct mnet_interface *iface, const char *args, void **port)
{
	(void)args;

	struct mnet_punt_data *p = aligned_alloc(MLIB_CACHE_LINE_SIZE, sizeof(*p));
	if (!p)
		return -ENOMEM;
	__builtin_memset(p, 0, sizeof(*p));

	memcpy(p->label, iface->name, sizeof(char) * 16);
	*port = p;

	iface->caps |= MNET_IF_CAP_RX | MNET_IF_CAP_TX;

	return 0;
}

static int port_open_tx(struct mnet_interface *iface, void *key, void *port)
{
	(void)port;
	(void)iface;

	struct mnet_punt_key *k = key;

	int res;
	if ((res = mlib_ring_init(k->tx_ring, 1024)) < 0) {
		MLIB_LOG_ERR("punt_backend: ring tx init failed: err=%d", res);
		return -EINVAL;
	}

	return 0;
}

static int port_open_rx(struct mnet_interface *iface, void *key, void *port)
{
	(void)port;
	(void)iface;

	struct mnet_punt_key *k = key;

	int res;
	if ((res = mlib_ring_init(k->rx_ring, 1024)) < 0) {
		MLIB_LOG_ERR("punt_backend: ring rx init failed: err=%d", res);
		return -EINVAL;
	}

	uint32_t idx_buf[32];
	uint32_t n_allocated = mlib_pool_alloc_batch(k->pool, idx_buf, 32);

	struct mlib_ring_desc descs[32];
	for (uint32_t i = 0; i < n_allocated; i++) {
		descs[i].buf_idx = idx_buf[i];
	}

	int n_added = mlib_ring_add(k->rx_ring, descs, n_allocated);

	return n_added;
}

static int global_start(struct mnet_interface *iface, void *port)
{
	(void)iface;
	(void)port;

	return 0;
}

/* Punting up to the control plane */
static uint32_t tx(void *port, void *key, const uint32_t *bufs, uint32_t n)
{
	(void)port;

	struct mnet_punt_key *k = key;

	if (n > MNET_PUNT_BURST_TX)
		n = MNET_PUNT_BURST_TX;

	struct mlib_ring_desc descs[MNET_PUNT_BURST_TX];
	for (uint32_t i = 0; i < n; i++) {
		descs[i].buf_idx = bufs[i];
		descs[i].metadata = 0;
	}

	/* Reclaim first: free what the ccore is done with, so add sees the space */
	uint32_t reclaim_idxs[MNET_PUNT_BURST_TX];
	uint32_t reclaimed = mlib_ring_reclaim(k->tx_ring, reclaim_idxs, MNET_PUNT_BURST_TX);
	int n_failures = mlib_pool_free_batch(k->pool, reclaim_idxs, reclaimed);
	if (n_failures > 0)
		MLIB_LOG_ERR("punt_backend: got failures=%d during reclaim", n_failures);
	mlib_ring_ack_reclaim(k->tx_ring, reclaimed - n_failures);

	int can_add = mlib_ring_add(k->tx_ring, descs, n);

	if (can_add < 0) {
		return 0;
	}

	return can_add;
}

/* Recieving pkts from the control plane */
static uint32_t rx(void *port, void *key, uint32_t *bufs, uint32_t max)
{
	(void)port;

	struct mnet_punt_key *k = key;

	/* This is how many was acked by ccore, so its our and we replace it with new buffers*/
	uint32_t n_reclaimed = mlib_ring_reclaim(k->rx_ring, bufs, max);

	struct mlib_ring_desc desc[MNET_PUNT_BURST_RX];
	uint32_t i;
	for (i = 0; i < n_reclaimed; i++) {
		int buf_idx = mlib_pool_alloc(k->pool);
		if (buf_idx < 0) {
			break;
		}

		desc[i].buf_idx = buf_idx;
	}

	mlib_ring_ack_reclaim(k->rx_ring, i);
	mlib_ring_add(k->rx_ring, desc, i);

	return n_reclaimed;
}

static int init_key_for_worker(struct mnet_interface *iface, void **key, uint32_t worker_id,
			       uint32_t n_workers, struct mlib_worker *worker)
{
	(void)n_workers;

	struct mnet_punt_data *p = iface->port;
	p->n_workers = n_workers;

	struct mnet_punt_key *k = calloc(1, sizeof(struct mnet_punt_key));
	if (!k)
		return -ENOMEM;

	if (worker_id >= MNET_PUNT_WORKER_MAX) {
		MLIB_LOG_ERR("punt_backend: worker_id exceeds max dcores.");
		return -EINVAL;
	}

	k->tx_ring = &p->tx_rings[worker_id];
	k->rx_ring = &p->rx_rings[worker_id];
	k->worker_id = worker_id;
	k->pool = worker->pool;

	*key = k;
	return 0;
}

MNET_INTERFACE_STATIC_NODE_DECLARE(punt) = {
	.config =
		{
			.name = "punt",
			.backend = "punt",
			.backend_args = "punt_to=ccore",
			.ifindex = MNET_INTERFACE_RES_PUNT,
			.mtu = 9000,
			.type = MNET_INTERFACE_TYPE_PORT,
		},
	.allow_delete = 0,
};

/* This connects the special interface-rx@punt -> punt-dispatch
 * Special case override.
 */
static int punt_rx_override_hook(struct mlib_worker *worker)
{
	struct mlib_rte *rte_punt_rx = mlib_worker_find_rte_by_name(worker, "interface-rx@punt");
	struct mlib_rte *rte_punt_dispatch = mlib_worker_find_rte_by_name(worker, "punt-dispatch");

	if (rte_punt_rx == MLIB_RTE_HANDLE_NONE || rte_punt_dispatch == MLIB_RTE_HANDLE_NONE) {
		MLIB_LOG_ERR("punt-hook: failed to get punt-rx or punt-dispatch by rte name");
		return -1;
	}

	int res;
	if ((res = mlib_rte_add_next(mlib_worker_create_rte_handle(rte_punt_rx),
				     mlib_worker_create_rte_handle(rte_punt_dispatch))) < 0) {
		MLIB_LOG_ERR(
			"punt-hook: failed to add edge between punt-rx & punt-dispatch: err=%d",
			res);
		return res;
	}

	struct interface_rx_data *rx_data = (void *)rte_punt_rx->data;
	rx_data->default_next = res;

	return 0;
}

MLIB_WORKER_INIT_FUNCTION(punt_rx_override) = {
	.name = "punt-rx-override",
	.hook = MLIB_WORKER_INIT_HOOK_POST_LINK_PASS,
	.init = punt_rx_override_hook,
};

MNET_REGISTER_INTERFACE_BACKEND(punt) = {
	.name = "punt",
	.port_open_rx = port_open_rx,
	.port_open_tx = port_open_tx,
	.rx = rx,
	.tx = tx,
	.port_close_rx = port_close_rx,
	.port_close_tx = port_close_tx,
	.global_open = global_open,
	.global_start = global_start,
	.global_close = global_close,
	.init_key_for_worker = init_key_for_worker,
};