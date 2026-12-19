/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_PUNT_H
#define MOS_PUNT_H

#include "mos/mlib/core/log.h"
#include "mos/mlib/core/ring.h"
#include "mos/mnet/interface.h"

#define MNET_PUNT_BURST_TX   256
#define MNET_PUNT_BURST_RX   256
#define MNET_PUNT_WORKER_MAX 16

struct mnet_punt_data {
	char label[16];
	struct mlib_ring tx_rings[MNET_PUNT_WORKER_MAX];
	struct mlib_ring rx_rings[MNET_PUNT_WORKER_MAX];

	uint32_t n_workers;
};

#endif // MOS_PUNT_H
