/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_BUFFER_H
#define MOS_BUFFER_H

#include <errno.h>
#include <stdalign.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "mos/common.h"

#define MLIB_BUF_SCRATCH_SIZE  44
#define MLIB_BUF_DATA_SIZE     2048
#define MLIB_BUF_HEADROOM_SIZE 128

#define IFINDEX_UNSET UINT32_MAX

struct __attribute__((aligned(MLIB_CACHE_LINE_SIZE))) mlib_buffer {
	uint32_t data_off;
	uint32_t data_len;
	uint64_t rx_timestamp;
	uint32_t rx_if;
	uint8_t scratch[MLIB_BUF_SCRATCH_SIZE];

	/* CACHE_LINE_BOUNDARY */
	uint8_t data[MLIB_BUF_HEADROOM_SIZE + MLIB_BUF_DATA_SIZE];
};

_Static_assert(sizeof(struct mlib_buffer) == 2240,
	       "mlib_buffer size is not expected, something changed?");
_Static_assert(alignof(struct mlib_buffer) == MLIB_CACHE_LINE_SIZE,
	       "mlib_buffer is not aligned to MLIB_CACHE_LINE_SIZE, will thrash "
	       "the cache lines!");
_Static_assert(offsetof(struct mlib_buffer, data) == MLIB_CACHE_LINE_SIZE,
	       "data should start at the cache line boundary i.e "
	       "{MLIB_CACHE_LINE_SIZE}B after the "
	       "metadata");
_Static_assert(((offsetof(struct mlib_buffer, data) + MLIB_BUF_HEADROOM_SIZE) %
		MLIB_CACHE_LINE_SIZE) == 0,
	       "packet start (data + headroom) must be cache-line aligned");

/*
 * Initializes a buffer with default values
 */
static __mos_always_inline void mlib_buffer_init(struct mlib_buffer *buf, void *scratch_tmpl)
{
	buf->data_off = MLIB_BUF_HEADROOM_SIZE;
	buf->data_len = 0;
	buf->rx_if = IFINDEX_UNSET;

	if (!scratch_tmpl) {
		memset(buf->scratch, 0, MLIB_BUF_SCRATCH_SIZE);
		return;
	}

	memcpy(buf->scratch, scratch_tmpl, sizeof(buf->scratch));
}

/*
 * Returns pointer to data at current offset
 */
static __mos_always_inline void *mlib_buffer_get_data(const struct mlib_buffer *buf)
{
	return (void *)&buf->data[buf->data_off];
}

static __mos_always_inline void *mlib_buffer_get_data_with_offset(const struct mlib_buffer *buf,
								  uint32_t off)
{
	return (void *)&buf->data[buf->data_off + off];
}

/*
 * Returns pointer to scratch; casted to scratch struct by mnet
 */
static __mos_always_inline void *mlib_buffer_get_scratch(const struct mlib_buffer *buf)
{
	return (void *)&buf->scratch;
}

/*
 * Bring the data_offset by n; returns a pointer to the start of the prepended packet
 * Usage:
 *	struct ip6_hdr *hdr;
 *	hdr = mlib_buffer_prepend_bytes(buf, sizeof(*hdr));
 *	if (!hdr) {
 *		// Not enough space
 *	}
 *
 * NOTE: if called after _strip_bytes(), make sure to overwrite the prepended section completely
 */
static __mos_always_inline void *mlib_buffer_prepend_bytes(struct mlib_buffer *buf, size_t n)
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

/*
 * Same as mlib_buffer_prepend_bytes but automatically pushes the data behind to make
 * headroom space. Used as a slow path by encapsulation/tunnel nodes.
 */
void *mlib_buffer_prepend_bytes_with_move(struct mlib_buffer *buf, size_t n);

/*
 * Moves the offset ptr forward by n; does not remove data;
 */
static __mos_always_inline int mlib_buffer_strip_bytes(struct mlib_buffer *buf, size_t n)
{
	if (!buf || n > buf->data_len)
		return -EINVAL;

	buf->data_off += n;
	buf->data_len -= n;

	return 0;
}

#endif // MOS_BUFFER_H
