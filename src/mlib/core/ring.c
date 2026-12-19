/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/mlib/core/ring.h"

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>

#include "mos/mlib/core/log.h"
#include "mos/mlib/core/rcu.h"

uint32_t mlib_ring_fetch(struct mlib_ring *ring, struct mlib_ring_desc *out_items,
			 uint32_t max_items)
{
	uint64_t head = MOS_RCU_LOAD(ring->head);
	uint64_t tail = MOS_RCU_LOAD(ring->tail);

	uint32_t processed = 0;
	/* Until we reach max_items or we empty the buffer */
	while (processed < max_items && (head + processed) < tail) {
		out_items[processed] = ring->data[(head + processed) & (ring->n_desc - 1)];
		processed++;
	}

	return processed;
}

/* Adds up to n_add at tail; returns how many were added, or -1 if the ring is full */
int mlib_ring_add(struct mlib_ring *ring, struct mlib_ring_desc *desc, uint32_t n_add)
{
	uint64_t tail = MOS_RCU_LOAD(ring->tail);

	/* Ring full */
	if ((tail - ring->reclaim) == ring->n_desc) {
		return -1;
	}

	uint32_t n_to_add = ring->n_desc - (tail - ring->reclaim);
	if (n_add < n_to_add)
		n_to_add = n_add;

	for (uint32_t i = 0; i < n_to_add; i++) {
		ring->data[(tail + i) & (ring->n_desc - 1)] = desc[i];
	}

	MOS_RCU_STORE(ring->tail, tail + n_to_add);

	return (int)n_to_add;
}

void mlib_ring_destroy(struct mlib_ring *ring)
{
	free(ring->data);
}

uint32_t mlib_ring_reclaim(struct mlib_ring *ring, uint32_t *out_reclaim, uint32_t max_can_reclaim)
{
	uint64_t head = MOS_RCU_LOAD(ring->head);

	uint32_t reclaimed = 0;
	while (reclaimed < max_can_reclaim && (ring->reclaim + reclaimed) != head) {
		out_reclaim[reclaimed] =
			ring->data[(ring->reclaim + reclaimed) & (ring->n_desc - 1)].buf_idx;
		reclaimed++;
	}

	return reclaimed;
}
