/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_WORKER_H
#define MOS_WORKER_H

#include "mos/common.h"
#include "mos/lib/core/fifo.h"
#include "mos/lib/graph/node.h"

#define MLIB_WORKER_MAX_RTES	256
#define MLIB_WORKER_MAX_MODULES 128

#define MLIB_WORKER_INIT_HOOK_PRE_PASS	     0x0
#define MLIB_WORKER_INIT_HOOK_POST_PASS	     0x1 /* After pass 1, before pass 2*/
#define MLIB_WORKER_INIT_HOOK_POST_LINK_PASS 0x2
#define MLIB_WORKER_INIT_HOOK_POST_INIT	     0x3 /* After all nodes have ran init */
#define MLIB_WORKER_DEINIT_HOOK_POST_FREE    0x4

struct mlib_pending_entry {
	mlib_frame_handle_t frame;
	mlib_rte_handle_t node;
};

MLIB_FIFO_DEFINE(worker_pending_entries, struct mlib_pending_entry, MLIB_FIFO_MAX);

struct mlib_worker {
	struct worker_pending_entries_fifo pending_entries;
	struct mlib_pool *pool;
	struct mlib_rte rtes[MLIB_WORKER_MAX_RTES];
	uint32_t n_rtes;
	void *config;

	/* Modules are references to global graph-wide shared tables like lko-tables, route-tables,
	 * nh-tables, adj-tables etc. */
	void *modules[MLIB_WORKER_MAX_MODULES];
};

/* For example, tx_if to some index representing INTERFACE-TX
 * assumes that the keys are bounded and reasonably dense
 */
#define MLIB_EDGE_MAP_DECLARE(name, n_keys)                                                        \
	struct name {                                                                              \
		uint16_t edge[n_keys];                                                             \
	};                                                                                         \
	static __mos_always_inline __attribute__((__used__)) uint16_t name##_get(struct name *map, \
										 uint32_t key)     \
	{                                                                                          \
		return map->edge[key];                                                             \
	}                                                                                          \
	static __mos_always_inline __attribute__((__used__)) int name##_init(                      \
		struct name *map, uint16_t default_value)                                          \
	{                                                                                          \
		for (size_t i = 0; i < n_keys; i++) {                                              \
			map->edge[i] = default_value;                                              \
		}                                                                                  \
		return 0;                                                                          \
	}                                                                                          \
	static __mos_always_inline __attribute__((__used__)) int name##_set(                       \
		struct name *map, uint32_t idx, uint16_t value)                                    \
	{                                                                                          \
		map->edge[idx] = value;                                                            \
		return 0;                                                                          \
	}

struct __attribute__((aligned(32))) mlib_worker_init_function {
	int (*init)(struct mlib_worker *);
	const char *name;
	uint8_t hook;
};

#define MLIB_WORKER_INIT_FUNCTION(name)                       \
	__attribute__((section("mlib_worker_init_functions"), \
		       __used__)) static const struct mlib_worker_init_function name##_init

#define MLIB_WORKER_INIT_HOOK_HANDLE(hook_value)                                                \
	for (const struct mlib_worker_init_function *func = __start_mlib_worker_init_functions; \
	     func < __stop_mlib_worker_init_functions; func++) {                                \
		if (func->hook == hook_value) {                                                 \
			int res = func->init(worker);                                           \
			if (res != 0) {                                                         \
				MLIB_LOG_ERR("%s failed at hook point: %d", func->name,         \
					     hook_value);                                       \
				break;                                                          \
			}                                                                       \
		}                                                                               \
	}

mlib_rte_handle_t mlib_worker_find_rte_by_name(struct mlib_worker *worker, const char *name);
int mlib_worker_init(struct mlib_worker *worker, struct mlib_pool *pool, void *config);
int mlib_worker_node_send(struct mlib_worker *worker, mlib_rte_handle_t rte, uint32_t next_index,
			  uint32_t buf_idx);
int mlib_worker_node_send_to_nexts(struct mlib_worker *worker, mlib_rte_handle_t rte_handle,
				   const uint32_t *bufs, const uint16_t *nexts, uint32_t n);
int mlib_worker_flush_rte_frames(struct mlib_worker *worker, mlib_rte_handle_t rte_handle);
int mlib_worker_run_once(struct mlib_worker *worker);

struct mlib_rte *mlib_get_rte(mlib_rte_handle_t handle);
const struct mlib_node *mlib_get_node(mlib_node_handle_t handle);
struct mlib_frame *mlib_get_frame(mlib_frame_handle_t handle);

mlib_rte_handle_t mlib_worker_create_rte_handle(struct mlib_rte *rte);
mlib_node_handle_t mlib_worker_create_node_handle(const struct mlib_node *node);
mlib_frame_handle_t mlib_worker_create_frame_handle(struct mlib_frame *frame);

void mlib_worker_free(struct mlib_worker *worker);

#endif // MOS_WORKER_H