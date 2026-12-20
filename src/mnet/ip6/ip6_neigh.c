/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/mnet/ip6/ip6_neigh.h"

#include "mos/mlib/core/table.h"

MLIB_GLT_DEFINE(mnet_neigh_cache_table, mnet_neigh_cache_entry, MNET_NEIGH_CACHE_MAX_N,
		MLIB_GLT_TYPE_NO_SEMANTICS)
