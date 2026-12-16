/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_LIB_TABLE_H
#define MOS_LIB_TABLE_H

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "mos/common.h"

#define MLIB_GLT_SLOT_FREE    0 /* No read; yes write */
#define MLIB_GLT_SLOT_USED    1 /* Yes read; no write */
#define MLIB_GLT_SLOT_RETIRED 2 /* No read; no write (used for RCU)*/

/*
 *
 * Usage:
 *	.h: MLIB_GLT_DECLARE(mnet_fib_adj_table, mnet_fib_adj, MNET_FIB_ADJ_MAX_N)
 *	.c: MLIB_GLT_DEFINE(mnet_fib_adj_table, mnet_fib_adj, MNET_FIB_ADJ_MAX_N)
 */
#define MLIB_GLT_DECLARE(table_name, object, n_max)                                            \
	static const uint32_t table_name##_IDX_INVALID __attribute__((unused)) = 0;            \
	static const uint32_t table_name##_IDX_FIRST __attribute__((unused)) = 1;              \
                                                                                               \
	struct table_name {                                                                    \
		struct object elts[n_max];                                                     \
		uint8_t used[n_max];                                                           \
		uint32_t reclaim_q[n_max];                                                     \
		uint32_t refs[n_max];                                                          \
		uint32_t n_elts;                                                               \
		uint32_t n_reclaims;                                                           \
	};                                                                                     \
	int table_name##_set(struct table_name *t, uint32_t slot, struct object elt);          \
	int table_name##_clear(struct table_name *t, uint32_t slot);                           \
	int table_name##_slot_used(struct table_name *t, uint32_t slot);                       \
	int table_name##_ref(struct table_name *t, uint32_t slot);                             \
	int table_name##_unref(struct table_name *t, uint32_t slot);                           \
                                                                                               \
	/* Run only during the grace period; no atomics here */                                \
	int table_name##_reclaim(struct table_name *t);                                        \
	static __mos_always_inline __attribute__((unused)) struct object *table_name##_get(    \
		struct table_name *t, uint32_t slot)                                           \
	{                                                                                      \
		if (slot == table_name##_IDX_INVALID || slot >= n_max)                         \
			return NULL;                                                           \
                                                                                               \
		if (__atomic_load_n(&t->used[slot], __ATOMIC_ACQUIRE) != MLIB_GLT_SLOT_USED) { \
			/* Unused slot */                                                      \
			return NULL;                                                           \
		}                                                                              \
		struct object *o = &t->elts[slot];                                             \
		return o;                                                                      \
	}

/* WARN: This assumes a single write-multiple reader model */
/* set overwrites a used slot; clear on a free slot is a no-op */
#define MLIB_GLT_DEFINE(table_name, object, n_max)                                         \
	int table_name##_set(struct table_name *t, uint32_t slot, struct object elt)       \
	{                                                                                  \
		if (slot == table_name##_IDX_INVALID || slot >= n_max)                     \
			return -EINVAL;                                                    \
                                                                                           \
		if (t->used[slot] == MLIB_GLT_SLOT_FREE)                                   \
			t->n_elts++;                                                       \
		else if (t->used[slot] == MLIB_GLT_SLOT_RETIRED)                           \
			return -EBUSY;                                                     \
                                                                                           \
		t->elts[slot] = elt;                                                       \
		__atomic_store_n(&t->used[slot], MLIB_GLT_SLOT_USED, __ATOMIC_RELEASE);    \
		return 0;                                                                  \
	}                                                                                  \
                                                                                           \
	int table_name##_clear(struct table_name *t, uint32_t slot)                        \
	{                                                                                  \
		if (slot == table_name##_IDX_INVALID || slot >= n_max)                     \
			return -EINVAL;                                                    \
                                                                                           \
		if (!t->used[slot])                                                        \
			return 0;                                                          \
                                                                                           \
		if (t->refs[slot] > 0) {                                                   \
			return -EBUSY;                                                     \
		}                                                                          \
                                                                                           \
		__atomic_store_n(&t->used[slot], MLIB_GLT_SLOT_RETIRED, __ATOMIC_RELEASE); \
		t->n_reclaims++;                                                           \
		t->n_elts--;                                                               \
		return 0;                                                                  \
	}                                                                                  \
                                                                                           \
	int table_name##_slot_used(struct table_name *t, uint32_t slot)                    \
	{                                                                                  \
		return slot < n_max && t->used[slot];                                      \
	}                                                                                  \
                                                                                           \
	/* Only a used slot can be referenced */                                           \
	int table_name##_ref(struct table_name *t, uint32_t slot)                          \
	{                                                                                  \
		if (slot == table_name##_IDX_INVALID || slot >= n_max)                     \
			return -EINVAL;                                                    \
                                                                                           \
		if (!t->used[slot])                                                        \
			return -ENOENT;                                                    \
                                                                                           \
		t->refs[slot]++;                                                           \
		return 0;                                                                  \
	}                                                                                  \
                                                                                           \
	int table_name##_unref(struct table_name *t, uint32_t slot)                        \
	{                                                                                  \
		if (slot == table_name##_IDX_INVALID || slot >= n_max)                     \
			return -EINVAL;                                                    \
                                                                                           \
		if (t->refs[slot] == 0)                                                    \
			return -EINVAL;                                                    \
                                                                                           \
		t->refs[slot]--;                                                           \
		return 0;                                                                  \
	}                                                                                  \
	int table_name##_reclaim(struct table_name *t)                                     \
	{                                                                                  \
		for (size_t i = 0; i < t->n_reclaims; i++) {                               \
			uint32_t slot = t->reclaim_q[i];                                   \
			if (t->used[i] == MLIB_GLT_SLOT_RETIRED) {                         \
				/* Mark free */                                            \
				t->used[i] = MLIB_GLT_SLOT_FREE;                           \
			}                                                                  \
		}                                                                          \
	}

#endif // MOS_LIB_TABLE_H