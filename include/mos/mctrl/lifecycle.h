/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_LIFECYCLE_H
#define MOS_LIFECYCLE_H

#include <errno.h>

#include "mos/mctrl/event_loop.h"
#include "mos/mctrl/hashmap.h"
#include "mos/mlib/core/buffer_pool.h"
#include "mos/mlib/core/log.h"
#include "mos/mlib/graph/worker.h"
#include "mos/mnet/interface.h"

#define MCTRL_MAX_WORKERS 16
#define MCTRL_DCORE_N	  1
#define MCTRL_DCORE_MAX	  16

#define MCTRL_NAME_SIZE 32 /* max_size in proto/mos.options */

#define MCTRL_TUN_SA_IN_MAX 4	   /* = mnet_interface.inbound_SA_slots */
#define MCTRL_IPSEC_SA_MAX_N 1024 /* = MNET_IPSEC_SA_MAX_N; keeps ipsec-mb out of this header */

/* ccore only: what protect decided, ahead of the barrier op that publishes it */
struct mctrl_ipsec_sa_meta {
	uint8_t outbound;
	uint8_t bound;
	uint32_t tun; /* ifindex; only when bound */
};

struct mctrl_tun_protect {
	uint32_t sa_out; /* K slot, 0 = none */
	uint32_t sa_in[MCTRL_TUN_SA_IN_MAX];
	uint32_t n_in;
};

#define MCTRL_BARRIER_OP_MAX_N	       32
#define MCTRL_BARRIER_OP_ARGS_MAX_SIZE 320

/*
 * Functions that run when barrier is invoked
 */
struct mctrl_barrier_op_entry {
	void (*run)(struct mctrl_instance *instance, void *args);
	_Alignas(max_align_t) uint8_t args[MCTRL_BARRIER_OP_ARGS_MAX_SIZE];
};

MLIB_FIFO_DEFINE(mctrl_barrier_op, struct mctrl_barrier_op_entry, MCTRL_BARRIER_OP_MAX_N);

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
	uint32_t master_dcore_id; /* workers[] index of the master dcore; set by main.c */

	struct mctrl_object_map obj_map;

	struct mctrl_glts_store glts_store;

	struct mctrl_event_loop master_loop;

	struct mctrl_barrier_op_fifo barrier_ops;

	struct mctrl_ipsec_sa_meta ipsec_sa_meta[MCTRL_IPSEC_SA_MAX_N];
	struct mctrl_tun_protect tun_protect[MNET_MAX_INTERFACES];

	/*
	 *
	 * Globals are single writer-multiple reader mechanism of sharing information throughout
	 * different cores. They must be prefixed with mctrl__atomic_global_* and each global must
	 * mention the single writer and reader/s. This is because I forget a lot, and global
	 * mutations are easy to forget.
	 */

	/* writer: dcore.c for dcores start request */
	/* reader: all d-cores */
	int mctrl__atomic_global_dcores_start; /* TODO: Old atomic API */

	/* writer: mctrl_handle_request.c to declare a barrier */
	/* reader: all d-dcores */
	mos_atomic_int_t mctrl__atomic_global_dcores_barrier;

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
int mctrl_lifecycle_routes_install_reserved(struct mctrl_instance *instance);
int mctrl_lifecycle_deinit(struct mctrl_instance *instance);

struct __attribute__((aligned(32))) mctrl_lifecycle_glt_registration;

/* MACROS */
typedef void *(*mctrl_lifecycle_glt_init_func_t)(
	struct mctrl_instance *instance, const struct mctrl_lifecycle_glt_registration *glt_reg);
typedef void (*mctrl_lifecycle_glt_deinit_func_t)(struct mctrl_instance *instance, void *glt);

#define MCTRL_LIFECYCLE_GLT_REG_FLAG_SPECIAL_INIT   0x1
#define MCTRL_LIFECYCLE_GLT_REG_FLAG_SPECIAL_DEINIT 0x2

struct __attribute__((aligned(32))) mctrl_lifecycle_glt_registration {
	uint32_t glt_number; /* the enum; this decides the order */
	uint8_t flags;
	mctrl_lifecycle_glt_init_func_t
		init_func; /* Required has_special_init to be 1 to be called; Used for special
			      non-table.h initialization like lpm_hash_table */
	mctrl_lifecycle_glt_deinit_func_t deinit_func;
	size_t entry_size;

	uint32_t n_entries_max;
};

#define MCTRL_REGISTER_GLT(table_name)                                                 \
	__attribute__((section("mctrl_lifecycle_glt_reg"),                             \
		       __used__)) static const struct mctrl_lifecycle_glt_registration \
		mctrl_lifecycle_glt_reg_##table_name

#endif // MOS_LIFECYCLE_H
