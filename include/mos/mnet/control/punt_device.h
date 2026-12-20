/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_PUNT_DEVICE_H
#define MOS_PUNT_DEVICE_H

#include "mos/mlib/core/rcu.h"
#include "mos/mlib/core/ring.h"

/*
 * Punt-device is the control core. Following the NIC architecture, ccore is acting as the device.
 * I can't and won't make up a better name.
 */

/*
 *
 * Transfer ownership of the buffer from the dcore to the ccore. After this point, the ccore is free
 * to mutate the buffer however it likes. tx() transfers the ownership back to the dcore.
 *
 */
static __mos_always_inline uint32_t mnet_punt_dev_rx(struct mlib_ring *ring,
						     struct mlib_ring_desc *out_descs)
{
	return mlib_ring_fetch(ring, out_descs, 256);
}

static __mos_always_inline uint32_t mnet_punt_dev_rx_one(struct mlib_ring *ring,
							 struct mlib_ring_desc *out_desc)
{
	return mlib_ring_fetch(ring, out_desc, 1);
}

/* Assumes that the pkts processed are contigous. Remember that pkts that were unused (due to
 * cancellation or whatever) have to marked to drop. Mark with MNET_GENERAL_FLAG_PKT_DROP in
 * scratch
 *
 * Make sure that the packet is consumable as expected of packet in the forwarding path.
 *
 * References to any buffers/descriptors after tx() must be cleaned up.
 */
static __mos_always_inline int mnet_punt_dev_tx(struct mlib_ring *ring, uint32_t n_fetched)
{
	return mlib_ring_ack_fetch(ring, n_fetched);
}

#endif // MOS_PUNT_DEVICE_H
