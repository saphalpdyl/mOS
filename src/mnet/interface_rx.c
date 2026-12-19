/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <stdio.h>
#include <stdlib.h>

#include "mos/common.h"
#include "mos/mlib/core/buffer_pool.h"
#include "mos/mlib/core/log.h"
#include "mos/mlib/core/probe.h"
#include "mos/mlib/graph/frame.h"
#include "mos/mlib/graph/node.h"
#include "mos/mlib/graph/worker.h"
#include "mos/mnet/interface.h"
#include "mos/mnet/mnet.h"

enum {
	NODE_NEXT_DROP,
	NODE_NEXT_ETHERNET_INPUT,
};

static uint32_t process_frame(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle,

			      mlib_frame_handle_t frame_handle)
{
	(void)frame_handle;

	struct mlib_rte *rte = mlib_get_rte(this_node_rte_handle);
	struct interface_rx_data *data = rte->data;

	uint32_t bufs[MLIB_FRAME_MAX_SIZE];
	uint16_t nexts[MLIB_FRAME_MAX_SIZE];

	MLIB_PROBE_BEGIN(MLIB_PROBE_RX_FETCH);
	uint32_t n_received =
		data->iface->backend->rx(data->iface->port, data->key, bufs, MLIB_FRAME_MAX_SIZE);
	MLIB_PROBE_END(MLIB_PROBE_RX_FETCH, n_received);
	if (n_received == 0)
		return 0;

	uint64_t timestamp = __builtin_ia32_rdtsc();

	/* The backend doesn't know which interface its port is */
	for (uint32_t i = 0; i < n_received; i++) {
		mlib_pool_get_buffer(worker->pool, bufs[i])->rx_if = data->iface->ifindex;
		mlib_pool_get_buffer(worker->pool, bufs[i])->rx_timestamp = timestamp;
		nexts[i] = data->default_next;
	}

	mlib_worker_node_send_to_nexts(worker, this_node_rte_handle, bufs, nexts, n_received);
	return n_received;
}

static int init(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle)
{
	(void)worker;
	struct mlib_rte *rte = mlib_get_rte(this_node_rte_handle);
	struct interface_rx_data *data = rte->data;

	data->iface->backend->init_key_for_worker(data->iface, &data->key, worker->worker_id,
						  worker->global_worker_data->n_workers, worker);
	data->iface->backend->port_open_rx(data->iface, data->key, data->iface->port);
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
		/* ethernet-input is the default; backends can override it. One example being
		 * punt-rx -> punt-dispatch */
		data->default_next = NODE_NEXT_ETHERNET_INPUT;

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
