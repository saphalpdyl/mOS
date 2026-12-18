/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_ATOMIC_RING_H
#define MOS_ATOMIC_RING_H

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>

#include "mos/common.h"
#include "mos/mlib/core/rcu.h"

#include "log.h"

/*
 * Describes a data structure logically identical to NIC's TX/RX descriptor rings. Same logic, same
 * handling, the consumers/producers are just cores instead of hardware. Used for the punt to ccore
 * path, and later punt towards the external control plane (Linux/FRR) through the CPU port.
 *
 * tail - head = how many slots is the consumer yet to fetch
 * head - clean = how many slots are to be freed
 * tail - clean = how many slots are in use total
 */
struct __attribute__((aligned(8))) mlib_ring_desc {
	uint32_t buf_idx;
	uint32_t metadata;
};

_Static_assert(sizeof(struct mlib_ring_desc) <= 8,
	       "Let's try to keep it under 8 bytes for atomic operations");

struct __attribute__((aligned(MLIB_CACHE_LINE_SIZE))) mlib_ring {
	struct mlib_ring_desc *data;
	uint32_t n_desc;
	uint32_t n_desc_clean_thres;

	__mos_cacheline_boundary(0); /* Consumer cache line */

	MOS_RCU(uint64_t) head;

	__mos_cacheline_boundary(1); /* Producer cache line */

	MOS_RCU(uint64_t) tail;
	uint64_t clean; /* Ever only consumed by one */
};

static __mos_always_inline int mlib_ring_init(struct mlib_ring *ring, uint32_t n_desc,
					      uint32_t n_desc_clean_thres)
{
	MOS_RCU_MARK_UNSAFE_OKAY();

	MOS_RCU_UNSAFE_STORE(ring->head, 0);
	MOS_RCU_UNSAFE_STORE(ring->tail, 0);

	if (!(n_desc > 0 && ((n_desc & (n_desc - 1)) == 0))) {
		MLIB_LOG_ERR("wrong descriptor size; it must be a power of two");
		return -EINVAL;
	}

	ring->n_desc = n_desc;
	ring->n_desc_clean_thres = n_desc_clean_thres;
	ring->clean = 0;

	ring->data = calloc(n_desc, sizeof(struct mlib_ring_desc));

	if (!ring->data)
		return -ENOMEM;

	return 0;
}

uint32_t mlib_ring_fetch(struct mlib_ring *ring, struct mlib_ring_desc *out_items,
			 uint32_t max_items);

/* Assumes SPSC i.e head hasn't move between fetch and ack */
static __mos_always_inline int mlib_ring_ack_fetch(struct mlib_ring *ring, uint32_t processed)
{
	uint64_t head = MOS_RCU_LOAD(ring->head);

#ifndef NDEBUG
	uint64_t tail = MOS_RCU_LOAD(ring->tail);

	if ((head + processed) > tail) {
		MLIB_LOG_ERR("head + processed can't be greater than tail.");
		return -EINVAL;
	}
#endif

	MOS_RCU_STORE(ring->head, head + processed);
	return 0;
}

/* Called by the producer */
uint32_t mlib_ring_clean(struct mlib_ring *ring, uint32_t *out_clean, uint32_t max_can_clean);

static __mos_always_inline void mlib_ring_ack_clean(struct mlib_ring *ring, uint32_t cleaned)
{
#ifndef NDEBUG
	if (ring->clean + cleaned > MOS_RCU_LOAD(ring->head)) {
		MLIB_LOG_ERR("cannot clean ahead of head");
		return;
	}
#endif
	ring->clean += cleaned;
}

int mlib_ring_add(struct mlib_ring *ring, struct mlib_ring_desc *desc, uint32_t n_add,
		  uint8_t *out_should_clean);

void mlib_ring_destroy(struct mlib_ring *ring);

#endif // MOS_ATOMIC_RING_H
