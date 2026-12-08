/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/mnet/mnet.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "mos/common.h"
#include "mos/mlib/core/buffer_pool.h"
#include "mos/mlib/core/log.h"
#include "mos/mlib/graph/worker.h"
#include "mos/mnet/fib/adj.h"
#include "mos/mnet/fib/lko.h"
#include "mos/mnet/fib/lpm.h"
#include "mos/mnet/interface.h"
#include "mos/mnet/scratch/scratch.h"
#include "mos/mnet/srv6/seg6.h"

static int set_pool_scratch(struct mlib_worker *worker)
{
	if (!worker->pool) {
		MLIB_LOG_ERR("worker pool is not allocated");
		return -EINVAL;
	}

	/* adj_idx and lko_idx consider 0 as a value, pool stores this template and copy's it when
	 * initing a buffer*/
	struct mnet_scratch *scr = malloc(MLIB_BUF_SCRATCH_SIZE);
	memset(scr, 0, sizeof(struct mnet_scratch));
	scr->adj_idx = mnet_fib_adj_table_IDX_INVALID;
	scr->seg6_idx = mnet_fib_seg6_local_table_IDX_INVALID;
	worker->pool->scratch_tmpl = scr;

	return 0;
}

MLIB_WORKER_INIT_FUNCTION(mnet_scratch_template_set) = {
	.name = "mnet_scratch_template_set",
	.init = set_pool_scratch,
	.hook = MLIB_WORKER_INIT_HOOK_PRE_PASS,
};
