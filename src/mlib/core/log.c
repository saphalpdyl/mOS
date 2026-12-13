/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/mlib/core/log.h"

#include <stdarg.h>
#include <stdio.h>

static const char *level_name(mlib_log_level_t level)
{
	if (level == MLIB_LOG_LEVEL_ERR)
		return "error";

	if (level == MLIB_LOG_LEVEL_WARN)
		return "warn";

	if (level == MLIB_LOG_LEVEL_INFO)
		return "info";

	return "debug";
}

void mlib_log_print(mlib_log_level_t level, const char *file, int line, const char *func,
		    const char *fmt, va_list args)
{
	FILE *out = stdout;
	if (level <= MLIB_LOG_LEVEL_WARN)
		out = stderr;

	fprintf(out, "%s: %s:%d: %s: ", level_name(level), file, line, func);
	vfprintf(out, fmt, args);

	fprintf(out, "\n");
}

#ifndef MLIB_LOG_OVERRIDE
void mlib_log_write(mlib_log_level_t level, const char *file, int line, const char *func,
		    const char *fmt, ...)
{
	va_list args;
	va_start(args, fmt);
	mlib_log_print(level, file, line, func, fmt, args);
	va_end(args);
}
#endif