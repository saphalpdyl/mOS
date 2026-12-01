/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <stdio.h>
#include <string.h>

#include "mos/config.h"
#include "mos/io/pcap.h"
#include "mos/lib/core/buffer_pool.h"
#include "mos/lib/core/log.h"
#include "mos/lib/graph/frame.h"
#include "mos/lib/graph/node.h"
#include "mos/lib/graph/worker.h"

static uint32_t process_frame(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle,
			      mlib_frame_handle_t frame_handle)
{
	struct mlib_rte *rte = mlib_get_rte(this_node_rte_handle);
	struct mlib_frame *frame = mlib_get_frame(frame_handle);

	uint32_t processed_packets = 0;
	for (size_t i = 0; i < frame->count; i++) {
		const struct mlib_buffer *current_buf =
			mlib_pool_get_buffer(worker->pool, frame->bufs[i]);

		if (mio_pcap_write_record((FILE *)rte->data, current_buf) == 0) {
			processed_packets++;
		}
	}

	mlib_pool_free_batch(worker->pool, frame->bufs, frame->count);

	return processed_packets;
}

static int init(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle)
{
	struct mlib_rte *rte = mlib_get_rte(this_node_rte_handle);
	struct mos_config *config = worker->config;
	if (!config) {
		MLIB_LOG_ERR("failed to initialize config. no config");
		return -EINVAL;
	}

	struct mio_pcap_tx_config *pcap_tx_config = &config->pcap_tx;
	if (!pcap_tx_config->pcap_file_path)
		return -EINVAL;

	FILE *fptr = fopen(pcap_tx_config->pcap_file_path, "wb+");
	if (!fptr) {
		MLIB_LOG_ERR("failed to open pcap file as specified in config");
		return -EIO;
	}

	rte->data = fptr;

	struct mio_pcap_header hdr = {
		.magic_number = 0xA1B23C4D,
		.major_version = 4,
		.minor_version = 2,
		.is_timestamp_microsecond = 0,
	};

	if (mio_pcap_write_header(rte->data, &hdr) != 0) {
		if (fclose(fptr) != 0) {
			MLIB_LOG_ERR("pcap file could not be closed %s", strerror(errno));
			rte->data = NULL;
			return -EINVAL;
		}
		MLIB_LOG_ERR("failed to write header to the .pcap file: %s", strerror(errno));
		return -EIO;
	}

	return 0;
}

static int deinit(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle)
{

	(void)worker;

	struct mlib_rte *rte = mlib_get_rte(this_node_rte_handle);

	if (!rte->data) {
		MLIB_LOG_WARN("no fptr existed during deinit");
		return 0;
	}

	FILE *fptr = rte->data;

	if (fclose(fptr) != 0) {
		MLIB_LOG_ERR("pcap file could not be closed %s", strerror(errno));
		return -EINVAL;
	}

	rte->data = NULL;

	return 0;
}

MLIB_NODE_REGISTER(pcap_tx) = {
	.name = "interface-tx", // Generic name to register with
	.init = init,
	.deinit = deinit,
	.process_frame = process_frame,
	.type = MLIB_NODE_TYPE_INTERNAL,
};