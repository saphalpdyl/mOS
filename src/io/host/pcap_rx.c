/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mos/config.h"
#include "mos/io/pcap.h"
#include "mos/lib/core/buffer_pool.h"
#include "mos/lib/core/log.h"
#include "mos/lib/graph/node.h"
#include "mos/lib/graph/worker.h"

enum { NODE_NEXT_DROP, NODE_NEXT_ETHERNET_INPUT };

struct pcap_rx_data {
	FILE *fptr;
	uint32_t ifindex;
};

static uint32_t process_frame(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle,
			      mlib_frame_handle_t frame_handle)
{
	// input nodes don't have a frame_handle
	(void)frame_handle;

	struct mlib_rte *rte = mlib_get_rte(this_node_rte_handle);

	if (!rte->data) {
		return 0;
	}

	struct pcap_rx_data *data = rte->data;

	uint32_t n_sent = 0;
	for (uint32_t pkt_idx = 0; pkt_idx < MLIB_FRAME_MAX_SIZE; pkt_idx++) {
		int buf_idx = mlib_pool_alloc(worker->pool);
		if (buf_idx < 0) {
			break;
		}
		struct mio_pcap_pkt_record rec;

		int res = mio_pcap_read_record(data->fptr,
					       mlib_pool_get_buffer(worker->pool, buf_idx), &rec);

		if (__mos_unlikely(res != 0)) {
			mlib_pool_free(worker->pool, buf_idx);
			/* Just a packet size that the system doesn't support; non-fatal */
			if (res == -EMSGSIZE) {
				continue;
			}

			break;
		}

		if (data->ifindex != IFINDEX_UNSET) {
			mlib_pool_get_buffer(worker->pool, buf_idx)->rx_if = data->ifindex;
		}

		if (__mos_unlikely(mlib_worker_node_send(worker, this_node_rte_handle,
							 NODE_NEXT_ETHERNET_INPUT, buf_idx) != 0)) {
			mlib_pool_free(worker->pool, buf_idx);
			break;
		}

		n_sent++;
	}

	return n_sent;
}

static int init(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle)
{
	struct mlib_rte *rte = mlib_get_rte(this_node_rte_handle);
	struct mos_config *config = worker->config;
	if (!config) {
		MLIB_LOG_ERR("failed to initialize config. no config");
		return -EINVAL;
	}

	struct mio_pcap_rx_config *pcap_rx_config = &config->pcap_rx;
	if (!pcap_rx_config->pcap_file_path)
		return -EINVAL;

	if (pcap_rx_config->ifindex >= config->n_interfaces) {
		MLIB_LOG_ERR("ifindex in pcap_rx is greater than the registered interfaces");
		return -EINVAL;
	}

	FILE *fptr = fopen(pcap_rx_config->pcap_file_path, "r");
	if (!fptr) {
		MLIB_LOG_ERR("failed to open pcap file as specified in config");
		return -EINVAL;
	}

	struct mio_pcap_header hdr;
	if (mio_pcap_parse_header(fptr, &hdr) != 0) {
		MLIB_LOG_ERR("failed to read the header from file %s",
			     pcap_rx_config->pcap_file_path);
		if (fclose(fptr) != 0) {
			MLIB_LOG_ERR("failed to close pcap file");
			rte->data = NULL;
			return -EIO;
		}
		return -EINVAL;
	}

	struct pcap_rx_data *data = malloc(sizeof(struct pcap_rx_data));
	if (!data) {
		if (fclose(fptr) != 0) {
			MLIB_LOG_ERR("failed to close pcap file while malloc failed for data");
			rte->data = NULL;
			return -EIO;
		}
		return -ENOMEM;
	}

	data->fptr = fptr;
	data->ifindex = pcap_rx_config->ifindex;
	rte->data = data;

	return 0;
}

static int deinit(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle)
{
	(void)worker;

	struct mlib_rte *rte = mlib_get_rte(this_node_rte_handle);

	if (!rte->data) {
		MLIB_LOG_WARN("no data struct found during deinit");
		return 0;
	}

	struct pcap_rx_data *data = rte->data;

	if (fclose(data->fptr) != 0) {
		MLIB_LOG_ERR("pcap file could not be closed %s", strerror(errno));
		return -EINVAL;
	}

	free(rte->data);
	rte->data = NULL;

	return 0;
}

MLIB_NODE_REGISTER(pcap_rx) = {
	.name = "pcap-rx",
	.nexts = {[NODE_NEXT_DROP] = "drop", [NODE_NEXT_ETHERNET_INPUT] = "ethernet-input"},
	.type = MLIB_NODE_TYPE_INPUT,
	.process_frame = process_frame,
	.init = init,
	.deinit = deinit,
};
