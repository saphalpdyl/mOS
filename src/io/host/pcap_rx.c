/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <stdio.h>
#include <string.h>

#include "mos/config.h"
#include "mos/io/pcap.h"
#include "mos/lib/graph/node.h"
#include "mos/lib/graph/worker.h"

enum { NODE_NEXT_DROP };

static uint32_t process_frame(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle,
			      mlib_frame_handle_t frame_handle)
{
	(void)frame_handle;
	(void)worker;
	(void)this_node_rte_handle;

	return 0;
}

static int init(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle)
{
	struct mlib_rte *rte = mlib_get_rte(this_node_rte_handle);
	struct mos_config *config = worker->config;
	if (!config) {
		fprintf(stderr, "pcap_rx: failed to initialize config. no config\n");
		return -EINVAL;
	}

	struct mio_pcap_rx_config *pcap_rx_config = &config->pcap_rx;
	if (!pcap_rx_config->pcap_file_path)
		return -EINVAL;

	FILE *fptr = fopen(pcap_rx_config->pcap_file_path, "r");
	if (!fptr) {
		fprintf(stderr, "pcap_rx: failed to open pcap file as specified in config\n");
		return -EINVAL;
	}

	// TODO: Ideally, this should be defined by some struct instead of a bare void* defining
	// FILE*
	rte->data = fptr;
	return 0;
}

static int deinit(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle)
{
	(void)worker;

	struct mlib_rte *rte = mlib_get_rte(this_node_rte_handle);

	if (!rte->data) {
		fprintf(stdout, "pcap_rx: WARN: no fptr existed during deinit\n");
		return 0;
	}

	FILE *fptr = rte->data;

	if (fclose(fptr) != 0) {
		fprintf(stderr, "pcap_rx: pcap file could not be closed %s\n", strerror(errno));
		return -EINVAL;
	}

	return 0;
}

MLIB_NODE_REGISTER(pcap_rx) = {
	.name = "pcap-rx",
	.nexts = {[NODE_NEXT_DROP] = "drop"},
	.type = MLIB_NODE_TYPE_INPUT,
	.process_frame = process_frame,
	.init = init,
	.deinit = deinit,
};
