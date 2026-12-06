/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/mio/argparse.h"

#include <errno.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

char *mio_arg_get(const char *args, const char *key)
{
	size_t key_len = strlen(key);

	for (const char *p = args; p && *p;) {
		const char *end = strchr(p, ',');
		size_t len = end ? (size_t)(end - p) : strlen(p);

		if (len > key_len && strncmp(p, key, key_len) == 0 && p[key_len] == '=') {
			size_t val_len = len - key_len - 1;
			char *val = malloc(val_len + 1);
			if (!val)
				return NULL;
			memcpy(val, p + key_len + 1, val_len);
			val[val_len] = '\0';
			return val;
		}

		p = end ? end + 1 : NULL;
	}

	return NULL;
}

uint32_t mio_str_to_u32(const char *s)
{
	/* Digits only: strtoul would accept spaces, '+' and wrap "-1" */
	if (!s || *s < '0' || *s > '9')
		return UINT32_MAX;

	char *end;
	errno = 0;
	unsigned long v = strtoul(s, &end, 10);
	if (errno || *end != '\0' || v >= UINT32_MAX)
		return UINT32_MAX;

	return (uint32_t)v;
}

int32_t mio_str_to_i32(const char *s)
{
	if (!s || !(*s == '-' || (*s >= '0' && *s <= '9')))
		return INT32_MIN;

	char *end;
	errno = 0;
	long v = strtol(s, &end, 10);
	if (errno || end == s || *end != '\0' || v <= INT32_MIN || v > INT32_MAX)
		return INT32_MIN;

	return (int32_t)v;
}
