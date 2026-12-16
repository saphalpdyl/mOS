/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/mnet/fib/lko.h"

#include "mos/mlib/core/table.h"

MLIB_GLT_DEFINE(mnet_fib_lko_table, mnet_fib_lko, MNET_FIB_LKO_MAX_N, MLIB_GLT_TYPE_ATOMIC)