/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_MNET_H
#define MOS_MNET_H

#include "mos/common.h"
#include "mos/mlib/graph/worker.h"

#define MNET_WORKER_MAX_QUEUES 16

/* These define globally recognized indices to access global modules referenced in worker->modules
 */
enum MNET_WORKER_MODULE {
	/* ATOMIC */
	MNET_WM_LKO_TABLE,

	/* DOUBLE BUFFER */
	MNET_WM_ADJ_TABLE,

	/* BARRIER */
	MNET_WM_IFACE_TABLE, /* Doesn't use a macro */

	/* ATOMIC */
	MNET_WM_SEG6_LOCAL_TABLE,

	/* DOUBLE BUFFER */
	MNET_WM_SEG6_ENCAP_TABLE,

	/* ATOMIC */
	MNET_WM_ROUTE_TABLE, /* Doesn't use a macro */

	/* NO SEMANTICS */
	MNET_WM_PING_REQUEST_TABLE,

	/* NO SEMANTICS */
	MNET_WM_NEIGH_CACHE_TABLE,

	/* DOUBLE BUFFER*/
	MNET_WM_IPSEC_SAD_K_TABLE,

	/* NO SEMANTICS */
	MNET_WM_IPSEC_SAD_C_TABLE,

	MNET_WM_MAX_N, /* Keep this at the bottom */
};

#endif // MOS_MNET_H
