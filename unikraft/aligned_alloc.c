/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <stddef.h>
#include <stdlib.h>

void *aligned_alloc(size_t __alignment, size_t __size)
{
	void *p;

	if (__alignment < sizeof(void *))
		__alignment = sizeof(void *);

	if (posix_memalign(&p, __alignment, __size) != 0)
		return NULL;

	return p;
}