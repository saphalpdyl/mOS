/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/lib/core/buffer.h"

#include <errno.h>
#include <string.h>

int mlib_buffer_strip_bytes(struct mlib_buffer *buf, size_t n)
{
	if (!buf || n > buf->data_len)
		return -EINVAL;

	buf->data_off += n;
	buf->data_len -= n;

	return 0;
}

void *mlib_buffer_prepend_bytes(struct mlib_buffer *buf, size_t n)
{
	if (!buf || n > buf->data_off)
		return NULL;

	buf->data_off -= n;
	buf->data_len += n;

#ifndef NDEBUG
	/*
	 * Poisoning the prepended section to make sure that stale data does not make
	 * tests pass by luck
	 */
	memset(&buf->data[buf->data_off], 0xA5, n);
#endif

	return &buf->data[buf->data_off];
}

void *mlib_buffer_prepend_bytes_with_move(struct mlib_buffer *buf, size_t n)
{
	if (!buf)
		return NULL;

	if (n > buf->data_off) {
		size_t needed = (n - buf->data_off) + 32;
		if ((buf->data_off + buf->data_len + needed) >
		    (MLIB_BUF_HEADROOM_SIZE + MLIB_BUF_DATA_SIZE)) {
			return NULL;
		}

		memmove(&buf->data[buf->data_off] + needed, &buf->data[buf->data_off],
			buf->data_len);
		buf->data_off += needed;
	}

	buf->data_off -= n;
	buf->data_len += n;

#ifndef NDEBUG
	/*
	 * Poisoning the prepended section to make sure that stale data does not make
	 * tests pass by luck
	 */
	memset(&buf->data[buf->data_off], 0xA5, n);
#endif

	return &buf->data[buf->data_off];
}
