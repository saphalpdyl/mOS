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

/*
 * Returns 1 if the remaining slots are <= n_desc_clean_thres
 * Returns 0 on success
 * Returns -1 on failure
 */
int mlib_ring_add(struct mlib_ring *ring, struct mlib_ring_desc *desc, uint32_t n_add,
		  uint8_t *out_should_clean)
{
	uint64_t tail = MOS_RCU_LOAD(ring->tail);

	uint32_t free_slots = ring->n_desc - (tail - ring->clean);
	if (n_add < free_slots)
		free_slots = n_add;

	*out_should_clean = 0;

	/* There's less than clean_thres slots left */
	if (((tail + free_slots) - ring->clean) >= (ring->n_desc - ring->n_desc_clean_thres)) {
		*out_should_clean = 1;
	}

	/* Ring full */
	if ((tail - ring->clean) == ring->n_desc) {
		return -1;
	}

	for (uint32_t i = 0; i < free_slots; i++) {
		ring->data[(tail + i) & (ring->n_desc - 1)] = desc[i];
	}

	MOS_RCU_STORE(ring->tail, tail + free_slots);

	return (int)free_slots;
}

void mlib_ring_destroy(struct mlib_ring *ring)
{
	free(ring->data);
}

uint32_t mlib_ring_clean(struct mlib_ring *ring, uint32_t *out_clean, uint32_t max_can_clean)
{
	uint64_t head = MOS_RCU_LOAD(ring->head);

	uint32_t cleaned = 0;
	while (cleaned < max_can_clean && (ring->clean + cleaned) != head) {
		out_clean[cleaned] =
			ring->data[(ring->clean + cleaned) & (ring->n_desc - 1)].buf_idx;
		cleaned++;
	}

	return cleaned;
}
