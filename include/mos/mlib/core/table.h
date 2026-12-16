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

#define MLIB_GLT_SLOT_STATE_MASK 0x1
#define MLIB_GLT_SLOT_FREE	 0 /* No read; yes write */
#define MLIB_GLT_SLOT_USED	 1 /* Yes read; no write */
#define MLIB_GLT_GET_STATE(s)	 ((s) & MLIB_GLT_SLOT_STATE_MASK)

#define MLIB_GLT_SLOT_RETIRED 2 /* No read; no write (used for RCU)*/
#define MLIB_GLT_SLOT_FLIPPED 4 /* Yes read; no write */

#define MLIB_GLT_TYPE_ATOMIC	 0
#define MLIB_GLT_TYPE_DBL_BUFFER 1
#define MLIB_GLT_TYPE_BARRIER	 2

// #########################################################################################
#define MLIB_GLT_FIELDS_(a, b) a##b
#define MLIB_GLT_FIELDS(b)     MLIB_GLT_FIELDS_(_MLIB_GLT_STRUCT_FIELDS, b)

#define _MLIB_GLT_STRUCT_FIELDS_DEFAULT(object, n_max) object elts[n_max]

#define _MLIB_GLT_STRUCT_FIELDS0(object, n_max) MOS_RCU(object) elts[n_max]
#define _MLIB_GLT_STRUCT_FIELDS2(object, n_max) _MLIB_GLT_STRUCT_FIELDS_DEFAULT(object, n_max)
#define _MLIB_GLT_STRUCT_FIELDS1(object, n_max) \
	object elts[n_max];                     \
	object shadow_elts[n_max];              \
	uint8_t flipped_elts[n_max];            \
	uint32_t n_flipped_elts;

// #########################################################################################
#define MLIB_GLT_REPLACE_HANDLER_(a, b) a##b
#define MLIB_GLT_REPLACE_HANDLER(b)	MLIB_GLT_REPLACE_HANDLER_(_MLIB_GLT_REPLACE_HANDLER, b)

#define _MLIB_GLT_REPLACE_HANDLER0(t_ptr, o_val, v_val, slot_val) \
	do {                                                      \
		MOS_RCU_STORE_ANY((o_val), &(v_val));             \
	} while (0)
#define _MLIB_GLT_REPLACE_HANDLER2(t_ptr, o_val, v_val, slot_val) \
	do {                                                      \
		(o_val) = (v_val);                                \
	} while (0)
#define _MLIB_GLT_REPLACE_HANDLER1(t_ptr, o_val, v_val, slot_val)          \
	do { /* Write to shadow slot; No RCU */                            \
		(t_ptr)->shadow_elts[(slot_val)] = (v_val);                \
		MOS_RCU_STORE(((o_val).flipped), 1);                       \
		(t_ptr)->flipped_elts[(t_ptr)->n_flipped_elts] = (slot_val); \
		(t_ptr)->n_flipped_elts++;                                 \
	} while (0)

// #########################################################################################
#define MLIB_GLT_SET_HANDLER_(a, b) a##b
#define MLIB_GLT_SET_HANDLER(b)	    MLIB_GLT_SET_HANDLER_(_MLIB_GLT_SET_HANDLER, b)

#define _MLIB_GLT_SET_HANDLER0(t_ptr, o_val, slot_val) \
	MOS_RCU_STORE_ANY((t_ptr)->elts[(slot_val)], &(o_val))
#define _MLIB_GLT_SET_HANDLER1(t_ptr, o_val, slot_val) (t_ptr)->elts[(slot_val)] = (o_val)
#define _MLIB_GLT_SET_HANDLER2(t_ptr, o_val, slot_val) (t_ptr)->elts[(slot_val)] = (o_val)

// #########################################################################################
#define _MLIB_GLT_GET_SIGNATURE_(a, b) a##b
#define MLIB_GLT_GET_SIGNATURE(b)      _MLIB_GLT_GET_SIGNATURE_(_MLIB_GLT_GET_SIGNATURE, b)

#define _MLIB_GLT_GET_SIGNATURE_DEFAULT(object, table_name, n_max)                          \
	static __mos_always_inline __attribute__((unused)) struct object *table_name##_get( \
		struct table_name *t, uint32_t slot)                                        \
	{                                                                                   \
		if (slot == table_name##_IDX_INVALID || slot >= n_max)                      \
			return NULL;                                                        \
                                                                                            \
		if (MOS_RCU_LOAD(t->used[slot]) != MLIB_GLT_SLOT_USED) {                    \
			/* Free or retired */                                               \
			return NULL;                                                        \
		}                                                                           \
                                                                                            \
		return &t->elts[slot];                                                      \
	}
#define _MLIB_GLT_GET_SIGNATURE2(table_name, object, n_max) \
	_MLIB_GLT_GET_SIGNATURE_DEFAULT(object, table_name, n_max)

/* Get for double buffer type requires checking the flag and switching to the shadow*/
#define _MLIB_GLT_GET_SIGNATURE1(table_name, object, n_max)                                 \
	static __mos_always_inline __attribute__((unused)) struct object *table_name##_get( \
		struct table_name *t, uint32_t slot)                                        \
	{                                                                                   \
		if (slot == table_name##_IDX_INVALID || slot >= n_max)                      \
			return NULL;                                                        \
                                                                                            \
		if (MOS_RCU_LOAD(t->used[slot]) != MLIB_GLT_SLOT_USED) {                    \
			/* Free or retired */                                               \
			return NULL;                                                        \
		}                                                                           \
                                                                                            \
		struct object *o = &t->elts[slot];                                          \
		o = MOS_RCU_LOAD(o->flipped) == 1 ? &t->shadow_elts[slot] : o;              \
		return o;                                                                   \
	}

/* Get for ATOMIC requires returning a value through the out pointer because __atomic_load returns
 * values */
#define _MLIB_GLT_GET_SIGNATURE0(table_name, object, n_max)                      \
	static __mos_always_inline __attribute__((unused)) int table_name##_get( \
		struct table_name *t, uint32_t slot, struct object *out)         \
	{                                                                        \
		if (slot == table_name##_IDX_INVALID || slot >= n_max)           \
			return -ENONET;                                          \
                                                                                 \
		if (MOS_RCU_LOAD(t->used[slot]) != MLIB_GLT_SLOT_USED) {         \
			/* Free or retired */                                    \
			return -ENONET;                                          \
		}                                                                \
                                                                                 \
		MOS_RCU_LOAD_ANY(t->elts[slot], out);                            \
		return 0;                                                        \
	}

/*
 *
 * Usage:
 *	.h: MLIB_GLT_DECLARE(mnet_fib_adj_table, mnet_fib_adj, MNET_FIB_ADJ_MAX_N)
 *	.c: MLIB_GLT_DEFINE(mnet_fib_adj_table, mnet_fib_adj, MNET_FIB_ADJ_MAX_N)
 */
#define MLIB_GLT_DECLARE(table_name, object, n_max, glt_type)                             \
	static const uint32_t table_name##_IDX_INVALID __attribute__((unused)) = 0;       \
	static const uint32_t table_name##_IDX_FIRST __attribute__((unused)) = 1;         \
                                                                                          \
	struct table_name {                                                               \
		MLIB_GLT_FIELDS(glt_type)(struct object, n_max);                          \
		MOS_RCU(uint8_t) used[n_max];                                             \
		uint32_t reclaim_q[n_max];                                                \
		uint32_t refs[n_max];                                                     \
		uint32_t n_elts;                                                          \
		uint32_t n_reclaims;                                                      \
	};                                                                                \
	int table_name##_set(struct table_name *t, uint32_t slot, struct object elt);     \
	int table_name##_clear(struct table_name *t, uint32_t slot);                      \
	int table_name##_slot_used(struct table_name *t, uint32_t slot);                  \
	int table_name##_ref(struct table_name *t, uint32_t slot);                        \
	int table_name##_unref(struct table_name *t, uint32_t slot);                      \
	int table_name##_replace(struct table_name *t, uint32_t slot, struct object elt); \
	/* Run only after a grace period */                                               \
	int table_name##_reclaim(struct table_name *t);                                   \
                                                                                          \
	MLIB_GLT_GET_SIGNATURE(glt_type)(table_name, object, n_max)

/* WARN: This assumes a single write-multiple reader model */
/* set overwrites a used slot; clear on a free slot is a no-op.
 * Known race: overwriting a used slot can tear one reader's copy of elt (e.g. one packet's
 * rewrite). Fix with a move to a new slot or a seqlock if it ever matters. */
#define MLIB_GLT_DEFINE(table_name, object, n_max, glt_type)                                      \
	int table_name##_set(struct table_name *t, uint32_t slot, struct object elt)              \
	{                                                                                         \
		MOS_RCU_MARK_UNSAFE_OKAY();                                                       \
                                                                                                  \
		if (slot == table_name##_IDX_INVALID || slot >= n_max)                            \
			return -EINVAL;                                                           \
                                                                                                  \
		uint8_t state = MOS_RCU_UNSAFE_LOAD(t->used[slot]);                               \
		if (state & MLIB_GLT_SLOT_RETIRED)                                                \
			return -EBUSY;                                                            \
		if (MLIB_GLT_GET_STATE(state) == MLIB_GLT_SLOT_FREE)                              \
			t->n_elts++;                                                              \
                                                                                                  \
		MLIB_GLT_SET_HANDLER(glt_type)(t, elt, slot);                                     \
		MOS_RCU_STORE(t->used[slot], MLIB_GLT_SLOT_USED);                                 \
		return 0;                                                                         \
	}                                                                                         \
	int table_name##_replace(struct table_name *t, uint32_t slot, struct object elt)          \
	{                                                                                         \
		MOS_RCU_MARK_UNSAFE_OKAY();                                                       \
                                                                                                  \
		if (slot == table_name##_IDX_INVALID || slot >= n_max)                            \
			return -EINVAL;                                                           \
                                                                                                  \
		uint8_t used = MOS_RCU_UNSAFE_LOAD(t->used[slot]);                                \
		if (used & MLIB_GLT_SLOT_FLIPPED)                                                 \
			return -EBUSY;                                                            \
                                                                                                  \
		MLIB_GLT_REPLACE_HANDLER(glt_type)(t, t->elts[slot], elt, slot);                  \
		return 0;                                                                         \
	}                                                                                         \
                                                                                                  \
	int table_name##_clear(struct table_name *t, uint32_t slot)                               \
	{                                                                                         \
		MOS_RCU_MARK_UNSAFE_OKAY();                                                       \
                                                                                                  \
		if (slot == table_name##_IDX_INVALID || slot >= n_max)                            \
			return -EINVAL;                                                           \
                                                                                                  \
		/* Free or already retired: nothing to do */                                      \
		if (MOS_RCU_UNSAFE_LOAD(t->used[slot]) != MLIB_GLT_SLOT_USED)                     \
			return 0;                                                                 \
                                                                                                  \
		if (t->refs[slot] > 0) {                                                          \
			return -EBUSY;                                                            \
		}                                                                                 \
                                                                                                  \
		/* Readers stop finding it now; reused only after reclaim */                      \
		MOS_RCU_STORE(t->used[slot], MLIB_GLT_SLOT_RETIRED);                              \
		t->reclaim_q[t->n_reclaims++] = slot;                                             \
		t->n_elts--;                                                                      \
		return 0;                                                                         \
	}                                                                                         \
                                                                                                  \
	/* Used or retired: either way the slot can't be taken */                                 \
	int table_name##_slot_used(struct table_name *t, uint32_t slot)                           \
	{                                                                                         \
		MOS_RCU_MARK_UNSAFE_OKAY();                                                       \
		return slot < n_max && (MLIB_GLT_GET_STATE(MOS_RCU_UNSAFE_LOAD(t->used[slot])) != \
					MLIB_GLT_SLOT_FREE);                                      \
	}                                                                                         \
                                                                                                  \
	/* Only a used slot can be referenced */                                                  \
	int table_name##_ref(struct table_name *t, uint32_t slot)                                 \
	{                                                                                         \
		MOS_RCU_MARK_UNSAFE_OKAY();                                                       \
                                                                                                  \
		if (slot == table_name##_IDX_INVALID || slot >= n_max)                            \
			return -EINVAL;                                                           \
                                                                                                  \
		if (MOS_RCU_UNSAFE_LOAD(t->used[slot]) != MLIB_GLT_SLOT_USED)                     \
			return -ENOENT;                                                           \
                                                                                                  \
		t->refs[slot]++;                                                                  \
		return 0;                                                                         \
	}                                                                                         \
                                                                                                  \
	int table_name##_unref(struct table_name *t, uint32_t slot)                               \
	{                                                                                         \
		if (slot == table_name##_IDX_INVALID || slot >= n_max)                            \
			return -EINVAL;                                                           \
                                                                                                  \
		if (t->refs[slot] == 0)                                                           \
			return -EINVAL;                                                           \
                                                                                                  \
		t->refs[slot]--;                                                                  \
		return 0;                                                                         \
	}                                                                                         \
                                                                                                  \
	/* Only after a grace period: no dcore can still hold a retired slot */                   \
	int table_name##_reclaim(struct table_name *t)                                            \
	{                                                                                         \
		for (uint32_t i = 0; i < t->n_reclaims; i++) {                                    \
			/* A reader may load this flag: atomic, order irrelevant */               \
			MOS_RCU_STORE_RELAXED(t->used[t->reclaim_q[i]], MLIB_GLT_SLOT_FREE);      \
		}                                                                                 \
		t->n_reclaims = 0;                                                                \
		return 0;                                                                         \
	}

#endif // MOS_LIB_TABLE_H
