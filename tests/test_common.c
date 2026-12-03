/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "test_common.h"

#include <string.h>

int failures;

struct mlib_rte *find_rte_by_name(struct mlib_worker *worker, const char *name)
{
	for (uint32_t i = 0; i < worker->n_rtes; i++) {
		if (strcmp(worker->rtes[i].name, name) == 0)
			return &worker->rtes[i];
	}

	return MLIB_RTE_HANDLE_NONE;
}
