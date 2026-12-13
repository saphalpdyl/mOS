/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_LOG_H
#define MOS_LOG_H

#include <stdarg.h>

typedef enum {
	MLIB_LOG_LEVEL_ERR = 0,
	MLIB_LOG_LEVEL_WARN = 1,
	MLIB_LOG_LEVEL_INFO = 2,
	MLIB_LOG_LEVEL_DEBUG = 3,
} mlib_log_level_t;

#ifndef MLIB_LOG_MAX_LEVEL
#ifdef NDEBUG
#define MLIB_LOG_MAX_LEVEL MLIB_LOG_LEVEL_INFO
#else
#define MLIB_LOG_MAX_LEVEL MLIB_LOG_LEVEL_DEBUG
#endif
#endif

__attribute__((format(printf, 5, 0))) void mlib_log_print(mlib_log_level_t level, const char *file,
							  int line, const char *func,
							  const char *fmt, va_list args);

/*
 * Implementation OVERRIDED in d-cores
 *
 * Example usecase: d-cores loops cannot print to serial console. So this check allows the logs to
 * be silent based on a condition defined by the platform.
 */
__attribute__((format(printf, 5, 6))) void mlib_log_write(mlib_log_level_t level, const char *file,
							  int line, const char *func,
							  const char *fmt, ...);

#define MLIB_LOG(level, fmt, ...)                                                  \
	do {                                                                       \
		if ((level) <= MLIB_LOG_MAX_LEVEL) {                               \
			mlib_log_write((level), __FILE_NAME__, __LINE__, __func__, \
				       (fmt), ##__VA_ARGS__);                      \
		}                                                                  \
	} while (0)

#define MLIB_LOG_ERR(fmt, ...)	 MLIB_LOG(MLIB_LOG_LEVEL_ERR, fmt, ##__VA_ARGS__)
#define MLIB_LOG_WARN(fmt, ...)	 MLIB_LOG(MLIB_LOG_LEVEL_WARN, fmt, ##__VA_ARGS__)
#define MLIB_LOG_INFO(fmt, ...)	 MLIB_LOG(MLIB_LOG_LEVEL_INFO, fmt, ##__VA_ARGS__)
#define MLIB_LOG_DEBUG(fmt, ...) MLIB_LOG(MLIB_LOG_LEVEL_DEBUG, fmt, ##__VA_ARGS__)

#endif // MOS_LOG_H
