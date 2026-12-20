/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/mnet/control/ping.h"

#include "mos/mlib/core/table.h"

MLIB_GLT_DEFINE(mnet_ping_request_table, mnet_ping_request_entry, MNET_PING_REQUEST_MAX_N,
		MLIB_GLT_TYPE_NO_SEMANTICS);