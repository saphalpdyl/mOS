/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_LIFECYCLE_H
#define MOS_LIFECYCLE_H

#include <errno.h>

#include "mos/mlib/graph/worker.h"

struct mctrl_glts_store {
	void *modules[MLIB_WORKER_MAX_MODULES];
};

int mctrl_lifecycle_init(struct mctrl_glts_store *glts_store);
int mctrl_lifecycle_deinit(struct mctrl_glts_store *glts_store);

#endif // MOS_LIFECYCLE_H
