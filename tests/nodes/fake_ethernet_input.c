/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <stdint.h>

#include "mos/common.h"
#include "mos/lib/graph/frame.h"
#include "mos/lib/graph/worker.h"

enum {
	NODE_NEXT_INTERFACE_TX,
};

static uint32_t process_frame(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle,
			      mlib_frame_handle_t frame_handle)
{
	/* Sends everything to interface-tx */
	struct mlib_frame *frame = mlib_get_frame(frame_handle);

	uint16_t nexts[MLIB_FRAME_MAX_SIZE];
	for (uint32_t i = 0; i < frame->count; i++) {
		nexts[i] = NODE_NEXT_INTERFACE_TX;
	}

	return mlib_worker_node_send_to_nexts(worker, this_node_rte_handle, frame->bufs, nexts,
					      frame->count);
}

MLIB_NODE_REGISTER(fake_ethernet_input) = {.name = "ethernet-input",
					   .type = MLIB_NODE_TYPE_INTERNAL,
					   .process_frame = process_frame,
					   .nexts = {[NODE_NEXT_INTERFACE_TX] = "interface-tx"}};