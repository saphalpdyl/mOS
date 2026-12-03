/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#define _GNU_SOURCE

#include "mos/net/interface_tx.h"

#include <stdio.h>
#include <stdlib.h>

#include "mos/common.h"
#include "mos/lib/core/log.h"
#include "mos/lib/graph/frame.h"
#include "mos/lib/graph/node.h"
#include "mos/lib/graph/worker.h"
#include "mos/net/interface.h"
#include "mos/net/mnet.h"

enum {
	NODE_NEXT_DROP,
};

struct interface_tx_data {
	struct mnet_interface *iface;
};

static uint32_t process_frame(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle,

			      mlib_frame_handle_t frame_handle)
{
	struct mlib_frame *frame = mlib_get_frame(frame_handle);
	struct mlib_rte *rte = mlib_get_rte(this_node_rte_handle);
	struct interface_tx_data *data = rte->data;
	uint32_t sent = data->iface->backend->tx(data->iface->port, worker->pool, frame->bufs,
						 frame->count);
	uint32_t n_left = frame->count - sent;

	/* Unsucessful packets are dropped  */
	if (__mos_unlikely(n_left)) {
		uint16_t nexts[MLIB_FRAME_MAX_SIZE];
		for (size_t i = 0; i < n_left; i++) {
			nexts[i] = NODE_NEXT_DROP;
		}

		mlib_worker_node_send_to_nexts(worker, this_node_rte_handle, frame->bufs + sent,
					       nexts, n_left);
	}

	return frame->count;
}

static int init(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle)
{
	(void)worker;
	(void)this_node_rte_handle;

	return 0;
}

static int deinit(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle)
{
	(void)worker;
	struct mlib_rte *rte = mlib_get_rte(this_node_rte_handle);
	free(rte->data);
	rte->data = NULL;

	return 0;
}

static int interface_registration_instances(struct mlib_worker *worker,
					    mlib_node_handle_t this_node_handle)
{
	struct mnet_interface_pool *iface_pool = worker->modules[MNET_WM_IFACE_TABLE];
	if (!iface_pool) {
		MLIB_LOG_ERR("interface pool is NULL");
		return -EINVAL;
	}

	const struct mlib_node *node = mlib_get_node(this_node_handle);
	if (!node) {
		return -EINVAL;
	}

	/* TODO: change this to a more concrete impl */
	for (uint32_t idx = 0; idx < iface_pool->n_total - iface_pool->n_free; idx++) {
		struct mnet_interface *iface = &iface_pool->elts[idx];
		if (iface->type != MNET_INTERFACE_TYPE_PORT || !(iface->caps & MNET_IF_CAP_TX)) {
			continue;
		}

		if (!iface->backend) {
			MLIB_LOG_ERR("iface->backend cannot be NULL");
			return -1;
		}

		if (worker->n_rtes == MLIB_WORKER_MAX_RTES) {
			MLIB_LOG_ERR("no rte slot left for %s%s", node->name, iface->name);
			return -ENOSPC;
		}

		struct interface_tx_data *data = malloc(sizeof(struct interface_tx_data));
		if (!data)
			return -ENOMEM;

		data->iface = iface;

		/* Create the rte here */
		char *rte_name;
		if (asprintf(&rte_name, "%s%s", node->name, iface->name) < 0) {
			free(data);
			return -ENOMEM;
		}

		struct mlib_rte rte = {
			.this_node_reg = this_node_handle,
			.data = data,
			.name = rte_name,
		};
		worker->rtes[worker->n_rtes] = rte;
		worker->n_rtes++;
	}

	return 0;
}

int mnet_if_tx_edges_init(struct mlib_worker *worker, mlib_rte_handle_t self,
			  struct tx_edge_map *map, uint16_t drop_edge)
{
	if (!worker || self == MLIB_RTE_HANDLE_NONE || !map)
		return -EINVAL;

	struct mnet_interface_pool *iface_pool = worker->modules[MNET_WM_IFACE_TABLE];
	if (!iface_pool) {
		MLIB_LOG_ERR("interface pool is NULL");
		return -EINVAL;
	}

	tx_edge_map_init(map, drop_edge);

	/* Same in-use range the instances callback walks */
	for (uint32_t idx = 0; idx < iface_pool->n_total - iface_pool->n_free; idx++) {
		const struct mnet_interface *iface = mnet_interface_pool_get(iface_pool, idx);
		if (iface->type != MNET_INTERFACE_TYPE_PORT || !(iface->caps & MNET_IF_CAP_TX))
			continue;

		if (iface->ifindex >= MNET_MAX_INTERFACES) {
			MLIB_LOG_ERR("ifindex %u out of range for the tx edge map", iface->ifindex);
			return -ERANGE;
		}

		char name[sizeof(MNET_INTERFACE_TX_PREFIX) + sizeof(iface->name)];
		snprintf(name, sizeof(name), MNET_INTERFACE_TX_PREFIX "%.*s",
			 (int)sizeof(iface->name), iface->name);

		mlib_rte_handle_t inst = mlib_worker_find_rte_by_name(worker, name);
		if (inst == MLIB_RTE_HANDLE_NONE) {
			MLIB_LOG_ERR("no tx instance '%s' for a port interface", name);
			return -ENOENT;
		}

		int edge = mlib_rte_add_next(self, inst);
		if (edge < 0) {
			MLIB_LOG_ERR("can't add edge to '%s': %d", name, edge);
			return edge;
		}

		tx_edge_map_set(map, iface->ifindex, (uint16_t)edge);
	}

	return 0;
}

MLIB_NODE_REGISTER(interface_tx) = {
	.name = MNET_INTERFACE_TX_PREFIX,
	.init = init,
	.deinit = deinit,
	.process_frame = process_frame,
	.type = MLIB_NODE_TYPE_DYNAMIC_INTERNAL,
	.instances = interface_registration_instances,
	.nexts =
		{
			[NODE_NEXT_DROP] = "drop",
		},
};