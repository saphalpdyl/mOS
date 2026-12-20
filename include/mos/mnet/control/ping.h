/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_PING_H
#define MOS_PING_H

#include <stdint.h>

#include "mos/mlib/core/table.h"

#define MNET_PING_REQUEST_MAX_N 16

struct mnet_ping_request_entry {
	uint8_t done;
	uint8_t ready_for_next;
	uint16_t identifier; /* ccore scans this to find it. */
	uint32_t rtt_ns;
	uint64_t started_at; /* Entry is cleaned automatically if no reply comes back. Each request
				entry has a corresponding reply entry */
};

MLIB_GLT_DECLARE(mnet_ping_request_table, mnet_ping_request_entry, MNET_PING_REQUEST_MAX_N,
		 MLIB_GLT_TYPE_NO_SEMANTICS);

#endif // MOS_PING_H
