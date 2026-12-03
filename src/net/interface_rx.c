/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#define _GNU_SOURCE

#include <stdio.h>
#include <stdlib.h>

#include "mos/common.h"
#include "mos/lib/core/buffer_pool.h"
#include "mos/lib/core/log.h"
#include "mos/lib/graph/frame.h"
#include "mos/lib/graph/node.h"
#include "mos/lib/graph/worker.h"
#include "mos/net/interface.h"
#include "mos/net/mnet.h"

enum {
	NODE_NEXT_DROP,
	NODE_NEXT_ETHERNET_INPUT,
};

struct interface_rx_data {
	struct mnet_interface *iface;
};

static uint32_t process_frame(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle,

			      mlib_frame_handle_t frame_handle)
{
	(void)frame_handle;

	struct mlib_rte *rte = mlib_get_rte(this_node_rte_handle);
	struct interface_rx_data *data = rte->data;

	uint32_t bufs[MLIB_FRAME_MAX_SIZE];
	uint16_t nexts[MLIB_FRAME_MAX_SIZE];

	uint32_t n_received = data->iface->backend->rx(data->iface->port, worker->pool, bufs,
						       MLIB_FRAME_MAX_SIZE);
	if (n_received == 0)
		return 0;

	/* The backend doesn't know which interface its port is */
	for (uint32_t i = 0; i < n_received; i++) {
		mlib_pool_get_buffer(worker->pool, bufs[i])->rx_if = data->iface->ifindex;
		nexts[i] = NODE_NEXT_ETHERNET_INPUT;
	}

	mlib_worker_node_send_to_nexts(worker, this_node_rte_handle, bufs, nexts, n_received);
	return n_received;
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
		/* Only ports opened for rx get polled */
		if (iface->type != MNET_INTERFACE_TYPE_PORT || !(iface->caps & MNET_IF_CAP_RX)) {
			continue;
		}

		if (!iface->backend || !iface->backend->rx) {
			MLIB_LOG_ERR("%s: rx capable but its backend has no rx", iface->name);
			return -EINVAL;
		}

		if (worker->n_rtes == MLIB_WORKER_MAX_RTES) {
			MLIB_LOG_ERR("no rte slot left for %s%s", node->name, iface->name);
			return -ENOSPC;
		}

		struct interface_rx_data *data = malloc(sizeof(struct interface_rx_data));
		if (!data)
			return -ENOMEM;

		data->iface = iface;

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
		worker->rtes[worker->n_rtes++] = rte;
	}

	return 0;
}

MLIB_NODE_REGISTER(interface_rx) = {
	.name = "interface-rx@",
	.init = init,
	.deinit = deinit,
	.process_frame = process_frame,
	.type = MLIB_NODE_TYPE_DYNAMIC_INPUT,
	.instances = interface_registration_instances,
	.nexts =
		{
			[NODE_NEXT_DROP] = "drop",
			[NODE_NEXT_ETHERNET_INPUT] = "ethernet-input",
		},
};
