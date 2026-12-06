/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_MAPI_H
#define MOS_MAPI_H

#include "mos/config.h"
#include "mos/mlib/graph/worker.h"

/* Write one object into the worker's mnet tables. 0 or a negative errno */
int mapi_iface_set(struct mlib_worker *worker, const struct mlib_interface_config *c);
int mapi_lko_set(struct mlib_worker *worker, uint32_t slot,
		 const struct mnet_fib_lko_config_static *c);
int mapi_adj_set(struct mlib_worker *worker, uint32_t slot,
		 const struct mnet_fib_adj_config_static *c);
int mapi_route_add(struct mlib_worker *worker, const struct mnet_fib_route_config_static *c);
int mapi_seg6_local_set(struct mlib_worker *worker, uint32_t slot,
			const struct mnet_fib_seg6_config_static *c);
int mapi_seg6_encap_set(struct mlib_worker *worker, uint32_t slot,
			const struct mnet_fib_seg6_encap_config_static *c);

#endif // MOS_MAPI_H
