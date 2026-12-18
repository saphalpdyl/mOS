/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_NET_INTERFACE_TX_H
#define MOS_NET_INTERFACE_TX_H

#include <stdint.h>

#include "mos/common.h"
#include "mos/config.h"
#include "mos/mlib/graph/worker.h"
#include "mos/mnet/interface.h"

#define MNET_INTERFACE_TX_PREFIX "interface-tx@"

/* tx_if -> local edge of the owning node */
MLIB_EDGE_MAP_DECLARE(tx_edge_map, MNET_MAX_INTERFACES)

int mnet_if_tx_edges_init(struct mlib_worker *worker, mlib_rte_handle_t self,
			  struct tx_edge_map *map, uint16_t drop_edge);

#endif /* MOS_NET_INTERFACE_TX_H */
