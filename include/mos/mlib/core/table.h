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
#include "mos/mlib/core/rcu.h"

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
		MOS_RCU(uint8_t) used[n_max];                                                  \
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
	/* Run only after a grace period */                                                    \
	int table_name##_reclaim(struct table_name *t);                                        \
	static __mos_always_inline __attribute__((unused)) struct object *table_name##_get(    \
		struct table_name *t, uint32_t slot)                                           \
	{                                                                                      \
		if (slot == table_name##_IDX_INVALID || slot >= n_max)                         \
			return NULL;                                                           \
                                                                                               \
		if (MOS_RCU_LOAD(t->used[slot]) != MLIB_GLT_SLOT_USED) {                       \
			/* Free or retired */                                                  \
			return NULL;                                                           \
		}                                                                              \
		struct object *o = &t->elts[slot];                                             \
		return o;                                                                      \
	}

/* WARN: This assumes a single write-multiple reader model */
/* set overwrites a used slot; clear on a free slot is a no-op.
 * Known race: overwriting a used slot can tear one reader's copy of elt (e.g. one packet's
 * rewrite). Fix with a move to a new slot or a seqlock if it ever matters. */
#define MLIB_GLT_DEFINE(table_name, object, n_max)                                    \
	int table_name##_set(struct table_name *t, uint32_t slot, struct object elt)  \
	{                                                                             \
		MOS_RCU_MARK_UNSAFE_OKAY();                                           \
                                                                                      \
		if (slot == table_name##_IDX_INVALID || slot >= n_max)                \
			return -EINVAL;                                               \
                                                                                      \
		uint8_t state = MOS_RCU_UNSAFE_LOAD(t->used[slot]);                   \
		if (state == MLIB_GLT_SLOT_RETIRED)                                   \
			return -EBUSY;                                                \
		if (state == MLIB_GLT_SLOT_FREE)                                      \
			t->n_elts++;                                                  \
                                                                                      \
		t->elts[slot] = elt;                                                  \
		MOS_RCU_STORE(t->used[slot], MLIB_GLT_SLOT_USED);                     \
		return 0;                                                             \
	}                                                                             \
                                                                                      \
	int table_name##_clear(struct table_name *t, uint32_t slot)                   \
	{                                                                             \
		MOS_RCU_MARK_UNSAFE_OKAY();                                           \
                                                                                      \
		if (slot == table_name##_IDX_INVALID || slot >= n_max)                \
			return -EINVAL;                                               \
                                                                                      \
		/* Free or already retired: nothing to do */                          \
		if (MOS_RCU_UNSAFE_LOAD(t->used[slot]) != MLIB_GLT_SLOT_USED)         \
			return 0;                                                     \
                                                                                      \
		if (t->refs[slot] > 0) {                                              \
			return -EBUSY;                                                \
		}                                                                     \
                                                                                      \
		/* Readers stop finding it now; reused only after reclaim */          \
		MOS_RCU_STORE(t->used[slot], MLIB_GLT_SLOT_RETIRED);                  \
		t->reclaim_q[t->n_reclaims++] = slot;                                 \
		t->n_elts--;                                                          \
		return 0;                                                             \
	}                                                                             \
                                                                                      \
	/* Used or retired: either way the slot can't be taken */                     \
	int table_name##_slot_used(struct table_name *t, uint32_t slot)               \
	{                                                                             \
		MOS_RCU_MARK_UNSAFE_OKAY();                                           \
		return slot < n_max &&                                                \
		       MOS_RCU_UNSAFE_LOAD(t->used[slot]) != MLIB_GLT_SLOT_FREE;      \
	}                                                                             \
                                                                                      \
	/* Only a used slot can be referenced */                                      \
	int table_name##_ref(struct table_name *t, uint32_t slot)                     \
	{                                                                             \
		MOS_RCU_MARK_UNSAFE_OKAY();                                           \
                                                                                      \
		if (slot == table_name##_IDX_INVALID || slot >= n_max)                \
			return -EINVAL;                                               \
                                                                                      \
		if (MOS_RCU_UNSAFE_LOAD(t->used[slot]) != MLIB_GLT_SLOT_USED)         \
			return -ENOENT;                                               \
                                                                                      \
		t->refs[slot]++;                                                      \
		return 0;                                                             \
	}                                                                             \
                                                                                      \
	int table_name##_unref(struct table_name *t, uint32_t slot)                   \
	{                                                                             \
		if (slot == table_name##_IDX_INVALID || slot >= n_max)                \
			return -EINVAL;                                               \
                                                                                      \
		if (t->refs[slot] == 0)                                               \
			return -EINVAL;                                               \
                                                                                      \
		t->refs[slot]--;                                                      \
		return 0;                                                             \
	}                                                                             \
                                                                                      \
	/* Only after a grace period: no dcore can still hold a retired slot */       \
	int table_name##_reclaim(struct table_name *t)                                \
	{                                                                             \
		for (uint32_t i = 0; i < t->n_reclaims; i++) {                        \
			/* A reader may load this flag: atomic, order irrelevant */   \
			MOS_RCU_STORE_RELAXED(t->used[t->reclaim_q[i]],               \
					      MLIB_GLT_SLOT_FREE);                    \
		}                                                                     \
		t->n_reclaims = 0;                                                    \
		return 0;                                                             \
	}

#endif // MOS_LIB_TABLE_H