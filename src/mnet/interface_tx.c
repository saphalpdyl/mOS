/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#define _GNU_SOURCE

#include "mos/mnet/interface_tx.h"

#include <stdio.h>
#include <stdlib.h>

#include "mos/common.h"
#include "mos/mlib/core/log.h"
#include "mos/mlib/core/probe.h"
#include "mos/mlib/graph/frame.h"
#include "mos/mlib/graph/node.h"
#include "mos/mlib/graph/worker.h"
#include "mos/mnet/interface.h"
#include "mos/mnet/mnet.h"

enum {
	NODE_NEXT_DROP,
};

struct interface_tx_data {
	struct mnet_interface *iface;
	uint16_t default_next;
	void *key;
};

static uint32_t process_frame(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle,

			      mlib_frame_handle_t frame_handle)
{
	struct mlib_frame *frame = mlib_frame_pool_get(worker->frame_pool, frame_handle);
	struct mlib_rte *rte = mlib_get_rte(this_node_rte_handle);
	struct interface_tx_data *data = rte->data;
	MLIB_PROBE_BEGIN(MLIB_PROBE_TX_SEND);
	uint32_t sent =
		data->iface->backend->tx(data->iface->port, data->key, frame->bufs, frame->count);
	MLIB_PROBE_END(MLIB_PROBE_TX_SEND, sent);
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

	struct mlib_rte *rte = mlib_get_rte(this_node_rte_handle);
	struct interface_tx_data *data = rte->data;

	data->iface->backend->init_key_for_worker(data->iface, &data->key, worker->worker_id,
						  worker->global_worker_data->n_workers, worker);
	data->iface->backend->port_open_tx(data->iface, data->key, data->iface->port);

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
	struct mnet_interface_table *iface_table = worker->modules[MNET_WM_IFACE_TABLE];
	if (!iface_table) {
		MLIB_LOG_ERR("interface table is NULL");
		return -EINVAL;
	}

	const struct mlib_node *node = mlib_get_node(this_node_handle);
	if (!node) {
		return -EINVAL;
	}

	for (uint32_t ifindex = 0; ifindex < MNET_MAX_INTERFACES; ifindex++) {
		struct mnet_interface *iface = mnet_interface_table_get(iface_table, ifindex);
		if (!iface)
			continue;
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
			.standalone = iface->builtin,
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

	struct mnet_interface_table *iface_table = worker->modules[MNET_WM_IFACE_TABLE];
	if (!iface_table) {
		MLIB_LOG_ERR("interface table is NULL");
		return -EINVAL;
	}

	tx_edge_map_init(map, drop_edge);

	for (uint32_t ifindex = 0; ifindex < MNET_MAX_INTERFACES; ifindex++) {
		const struct mnet_interface *iface = mnet_interface_table_get(iface_table, ifindex);
		if (!iface)
			continue;
		if (iface->type != MNET_INTERFACE_TYPE_PORT || !(iface->caps & MNET_IF_CAP_TX))
			continue;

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