/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_LIFECYCLE_H
#define MOS_LIFECYCLE_H

#include <errno.h>

#include "mos/mctrl/hashmap.h"
#include "mos/mlib/core/buffer_pool.h"
#include "mos/mlib/core/log.h"
#include "mos/mlib/graph/worker.h"

#define MCTRL_MAX_WORKERS 16
#define MCTRL_DCORE_N	  1
#define MCTRL_DCORE_MAX	  16

#define MCTRL_NAME_SIZE 32 /* max_size in proto/mos.options */

struct mctrl_object_map_entry {
	char key[MCTRL_NAME_SIZE];
	void *data;
};

/* api speaks in indicies and pointers, CLI speaks names. Map keys point into entries[slot] */
struct mctrl_object_map {
	struct hashmap_s *maps[MLIB_WORKER_MAX_MODULES];
	struct mctrl_object_map_entry *entries[MLIB_WORKER_MAX_MODULES];
	uint32_t n_entries[MLIB_WORKER_MAX_MODULES];
};

struct mctrl_glts_store {
	void *modules[MLIB_WORKER_MAX_MODULES];
};

/* Global state of a mctrl instance*/
struct mctrl_instance {
	struct mlib_pool pool[MCTRL_DCORE_MAX];
	struct mlib_frame_pool frame_pool[MCTRL_DCORE_MAX];
	struct mlib_worker *workers[MCTRL_DCORE_MAX];
	uint8_t n_workers;

	struct mctrl_object_map obj_map;

	struct mctrl_glts_store glts_store;

	/*
	 *
	 * Globals are single writer-multiple reader mechanism of sharing information throughout
	 * different cores. They must be prefixed with mctrl__atomic_global_* and each global must
	 * mention the single writer and reader/s. This is because I forget a lot, and global
	 * mutations are easy to forget.
	 */

	/* writer: mctrl.c for dcores start request */
	/* reader: all d-cores */
	int mctrl__atomic_global_dcores_start;

	__mos_cacheline_boundary(0);

	/* Dcore counters; 64B cacheline-aligned to prevent false sharing */
	struct mlib_worker_counters dcore_counters[MCTRL_DCORE_MAX];
};

_Static_assert(((offsetof(struct mctrl_instance, dcore_counters)) % MLIB_CACHE_LINE_SIZE) == 0,
	       "dcore_counters must be cache-line aligned");

/* 0 if no slot has that name */
uint32_t mctrl_name_to_slot(struct mctrl_instance *instance, uint8_t glt_mod_id, const char *key);
const char *mctrl_slot_to_name(struct mctrl_instance *instance, uint8_t glt_mod_id, uint32_t slot);
int mctrl_name_set(struct mctrl_instance *instance, uint8_t glt_mod_id, uint32_t slot,
		   const char *key);
void mctrl_name_clear(struct mctrl_instance *instance, uint8_t glt_mod_id, uint32_t slot);

int mctrl_lifecycle_init(struct mctrl_instance *instance);
int mctrl_lifecycle_deinit(struct mctrl_instance *instance);

#endif // MOS_LIFECYCLE_H
