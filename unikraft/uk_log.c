/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <stdarg.h>
#include <stdint.h>
#include <uk/lcpu.h>

#include "mos/mlib/core/log.h"

extern struct mctrl_instance instance;

void mlib_log_write(mlib_log_level_t level, const char *file, int line, const char *func,
		    const char *fmt, ...)
{
	uint64_t idx = uk_pcpuvar_current_get(uk_pcpuvar_cpu_idx);
	if (idx == 0) {
		va_list args;
		va_start(args, fmt);
		mlib_log_print(level, file, line, func, fmt, args);
		va_end(args);
		return;
	}
}
