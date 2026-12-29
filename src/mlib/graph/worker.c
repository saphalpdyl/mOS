/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */
#include "mos/mlib/graph/worker.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mos/mlib/core/buffer_pool.h"
#include "mos/mlib/core/log.h"
#include "mos/mlib/graph/frame.h"
#include "mos/mlib/graph/node.h"

extern const struct mlib_node __start_mlib_nodes[] // NOLINT(bugprone-reserved-identifier)
	__attribute__((weak));
extern const struct mlib_node __stop_mlib_nodes[] // NOLINT(bugprone-reserved-identifier)
	__attribute__((weak));

extern const struct mlib_worker_init_function
	__start_mlib_worker_init_functions[] // NOLINT(bugprone-reserved-identifier)
	__attribute__((weak));
extern const struct mlib_worker_init_function
	__stop_mlib_worker_init_functions[] // NOLINT(bugprone-reserved-identifier)
	__attribute__((weak));

/* Runs every init function registered for hook; stops at the first error */
static int run_hook(struct mlib_worker *worker, uint8_t hook)
{
	for (const struct mlib_worker_init_function *func = __start_mlib_worker_init_functions;
	     func < __stop_mlib_worker_init_functions; func++) {
		if (func->hook != hook)
			continue;

		int res = func->init(worker);
		if (res != 0) {
			MLIB_LOG_ERR("%s failed at hook point %u: %d", func->name, hook, res);
			return res;
		}
	}

	return 0;
}

/* Linear search; only used at init, so speed doesn't matter */
mlib_rte_handle_t mlib_worker_find_rte_by_name(struct mlib_worker *worker, const char *name)
{
	for (uint32_t i = 0; i < worker->n_rtes; i++) {
		if (strcmp(worker->rtes[i].name, name) == 0)
			return mlib_worker_create_rte_handle(&worker->rtes[i]);
	}

	return MLIB_RTE_HANDLE_NONE;
}

int mlib_worker_init(struct mlib_worker *worker, struct mlib_pool *pool, void *config,
		     struct mlib_frame_pool *frame_pool, void **modules,
		     struct mlib_worker_global_data *global_data, uint32_t worker_id)
{
	if (!worker)
		return -EINVAL;

	memset(worker, 0, sizeof(*worker));

	worker->pool = pool;
	worker->frame_pool = frame_pool;
	worker->config = config;
	worker->global_worker_data = global_data;
	worker->worker_id = worker_id;
	if (modules)
		memcpy(worker->modules, modules, sizeof(worker->modules));

	int res;
	if ((res = run_hook(worker, MLIB_WORKER_INIT_HOOK_PRE_PASS_EARLY)) != 0)
		return res;
	if ((res = run_hook(worker, MLIB_WORKER_INIT_HOOK_PRE_PASS)) != 0) {
		/* Undo PRE_PASS_EARLY, e.g. mnet's tables */
		run_hook(worker, MLIB_WORKER_DEINIT_HOOK_POST_FREE);
		return res;
	}

	/* Pass 1: one runtime per registered node, built in place in worker->rtes. */
	for (const struct mlib_node *reg = __start_mlib_nodes; reg < __stop_mlib_nodes; reg++) {
		if (!reg->name) {
			MLIB_LOG_ERR("a registered node has no name");
			return -EINVAL;
		}
		if (worker->n_rtes == MLIB_WORKER_MAX_RTES) {
			MLIB_LOG_ERR("more than %d nodes registered", MLIB_WORKER_MAX_RTES);
			return -ENOSPC;
		}

		if (!reg->process_frame) {
			MLIB_LOG_ERR("node is missing process_frame; MUST have process_frame");
			return -EINVAL;
		}

		/* Count how many nexts we have */
		uint32_t n_nexts;
		for (n_nexts = 0; n_nexts < MLIB_NODE_MAX_NEXT; n_nexts++) {
			if (reg->nexts[n_nexts] == NULL)
				break;
		}

		for (uint32_t i = n_nexts; i < MLIB_NODE_MAX_NEXT; i++) {
			if (reg->nexts[i] != NULL) {
				MLIB_LOG_ERR("invalid registration: nexts has NULL gaps, all "
					     "nexts should be an arr without NULL gaps");
				return -EINVAL;
			}
		}

		/* appends one rte per instance */
		if (mlib_node_is_template(reg)) {
			if (!reg->instances) {
				MLIB_LOG_ERR("dynamic node '%s' has no instances callback",
					     reg->name);
				return -EINVAL;
			}

			uint32_t first = worker->n_rtes;
			res = reg->instances(worker, mlib_worker_create_node_handle(reg));
			if (res != 0) {
				MLIB_LOG_ERR("dynamic node '%s': instances failed: %d", reg->name,
					     res);
				return res;
			}

			/* Instances share the template's static nexts */
			for (uint32_t i = first; i < worker->n_rtes; i++)
				worker->rtes[i].n_nexts = n_nexts;
			continue;
		}

		if (mlib_worker_find_rte_by_name(worker, reg->name) != MLIB_RTE_HANDLE_NONE) {
			MLIB_LOG_ERR("node '%s' registered twice", reg->name);
			return -EINVAL;
		}

		struct mlib_rte *rte = &worker->rtes[worker->n_rtes];

		rte->this_node_reg = mlib_worker_create_node_handle(reg);
		rte->name = reg->name;
		rte->n_nexts = n_nexts;
		worker->n_rtes++;
	}

	if ((res = run_hook(worker, MLIB_WORKER_INIT_HOOK_POST_PASS)) != 0)
		return res;

	/*
	 * Link pass
	 */
	for (uint32_t i = 0; i < worker->n_rtes; i++) {
		struct mlib_rte *rte = &worker->rtes[i];
		const struct mlib_node *reg = mlib_get_node(rte->this_node_reg);

		uint32_t k = 0;
		for (k = 0; k < rte->n_nexts; k++) {
			const char *next_name = reg->nexts[k];

			mlib_rte_handle_t next = mlib_worker_find_rte_by_name(worker, next_name);

			if (next == MLIB_RTE_HANDLE_NONE) {
				MLIB_LOG_ERR("node '%s': unknown next '%s'", rte->name, next_name);
				return -EINVAL;
			}

			rte->nexts[k] = next;
		}
	}

	if ((res = run_hook(worker, MLIB_WORKER_INIT_HOOK_POST_LINK_PASS)) != 0)
		return res;

	if (mlib_worker_find_rte_by_name(worker, "drop") == MLIB_RTE_HANDLE_NONE) {
		MLIB_LOG_ERR("no 'drop' node registered");
		return -EINVAL;
	}

	if (mlib_worker_find_rte_by_name(worker, "interface-tx@punt") == MLIB_RTE_HANDLE_NONE) {
		MLIB_LOG_ERR("no 'punt tx interface' node registered");
		return -EINVAL;
	}

	for (uint32_t i = 0; i < worker->n_rtes; i++) {
		struct mlib_rte *rte = &worker->rtes[i];
		const struct mlib_node *reg = mlib_get_node(rte->this_node_reg);

		mlib_rte_handle_t rte_handle = mlib_worker_create_rte_handle(rte);
		if (reg->init != NULL) {
			if (reg->init(worker, rte_handle) != 0) {
				MLIB_LOG_ERR("%s: init of a module failed", rte->name);
				return -EINVAL;
			}
		}
	}

	if ((res = run_hook(worker, MLIB_WORKER_INIT_HOOK_POST_INIT)) != 0)
		return res;

	return 0;
}

void mlib_worker_free(struct mlib_worker *worker)
{
	if (!worker)
		return;

	for (uint32_t i = 0; i < worker->n_rtes; i++) {
		struct mlib_rte *rte = &worker->rtes[i];

		for (uint32_t k = 0; k < rte->n_nexts; k++) {
			if (rte->open_output_frames[k])
				mlib_frame_pool_free(worker->frame_pool,
						     rte->open_output_frames[k]);
		}
	}

	struct mlib_pending_entry e;

	while (worker_pending_entries_pop(&worker->pending_entries, &e) == 0)
		mlib_frame_pool_free(worker->frame_pool, e.frame);

	run_hook(worker, MLIB_WORKER_DEINIT_HOOK_POST_FREE);

	for (uint32_t i = 0; i < worker->n_rtes; i++) {
		struct mlib_rte *rte = &worker->rtes[i];
		const struct mlib_node *reg = mlib_get_node(rte->this_node_reg);

		mlib_rte_handle_t rte_handle = mlib_worker_create_rte_handle(rte);
		if (reg->deinit != NULL) {
			if (reg->deinit(worker, rte_handle) != 0) {
				MLIB_LOG_ERR("deinit of a module failed");
			}
		}

		/* Instance names are allocated; static ones point at reg->name */
		if (mlib_node_is_template(reg))
			free((char *)rte->name);
	}

	memset(worker, 0, sizeof(*worker));
}

int mlib_worker_node_send(struct mlib_worker *worker, mlib_rte_handle_t rte_handle,
			  uint32_t next_index, uint32_t buf_idx)
{

	struct mlib_rte *this_rte = mlib_get_rte(rte_handle);

	if (next_index >= this_rte->n_nexts)
		return -EINVAL;

	mlib_frame_handle_t frame_handle = this_rte->open_output_frames[next_index];
	if (frame_handle == MLIB_FRAME_HANDLE_NONE) {
		int res = mlib_frame_pool_alloc(worker->frame_pool);
		if (res < 0) {
			MLIB_LOG_ERR("failed to allocate frame: err=%d", res);
			return res;
		}
		frame_handle = (mlib_frame_handle_t)res;
		this_rte->open_output_frames[next_index] = frame_handle;
	}
	struct mlib_frame *frame = mlib_frame_pool_get(worker->frame_pool, frame_handle);

	// This step should never really happen, since the previous send should push the frame
	// to FIFO queue. A guard nonetheless.
	if (frame->count == MLIB_FRAME_MAX_SIZE) {
		return -ENOBUFS;
	}

	frame->bufs[frame->count] = buf_idx;
	frame->count++;

	if (frame->count == MLIB_FRAME_MAX_SIZE) {
		struct mlib_pending_entry entry = {
			.frame = frame_handle,
			.rte = this_rte->nexts[next_index],
		};

		int res = worker_pending_entries_push(&worker->pending_entries, entry);
		if (res != 0) {
			MLIB_LOG_ERR("failed to push entries error: err = %d", res);
			return res;
		}

		this_rte->open_output_frames[next_index] = MLIB_FRAME_HANDLE_NONE;
	}

	return 0;
}

int mlib_worker_node_send_to_nexts(struct mlib_worker *worker, mlib_rte_handle_t rte_handle,
				   const uint32_t *bufs, const uint16_t *nexts, uint32_t n)
{
	struct mlib_rte *rte = mlib_get_rte(rte_handle);

	uint32_t i = 0;
	while (i < n) {
		uint16_t next = nexts[i];
		uint32_t j = i + 1;
		while (j < n && nexts[j] == next)
			j++;

		/* [i, j) share a next: copy in chunks that fit its open frame */
		while (i < j) {
			struct mlib_frame *frame = NULL;
			if (next < rte->n_nexts) {
				if (rte->open_output_frames[next] == MLIB_FRAME_HANDLE_NONE) {
					int res = mlib_frame_pool_alloc(worker->frame_pool);
					if (res < 0)
						MLIB_LOG_ERR("failed to allocate frame");
					else
						rte->open_output_frames[next] =
							(mlib_frame_handle_t)res;
				}

				if (rte->open_output_frames[next] != MLIB_FRAME_HANDLE_NONE)
					frame = mlib_frame_pool_get(worker->frame_pool,
								    rte->open_output_frames[next]);
			}

			uint32_t room = frame ? MLIB_FRAME_MAX_SIZE - frame->count : 0;
			if (room == 0) {
				/* Bad next, no frame, or a full frame that failed to push */
				for (; i < j; i++)
					mlib_pool_free(worker->pool, bufs[i]);
				break;
			}

			uint32_t k = j - i < room ? j - i : room;
			memcpy(&frame->bufs[frame->count], &bufs[i], k * sizeof(*bufs));
			frame->count += k;
			i += k;

			if (frame->count == MLIB_FRAME_MAX_SIZE) {
				struct mlib_pending_entry entry = {
					.frame = rte->open_output_frames[next],
					.rte = rte->nexts[next],
				};
				if (worker_pending_entries_push(&worker->pending_entries, entry) !=
				    0)
					MLIB_LOG_ERR("failed to push full frame");
				else
					rte->open_output_frames[next] = MLIB_FRAME_HANDLE_NONE;
			}
		}
	}

	return (int)n;
}

int mlib_worker_flush_rte_frames(struct mlib_worker *worker, mlib_rte_handle_t rte_handle)
{
	struct mlib_rte *rte = mlib_get_rte(rte_handle);
	if (!rte)
		return -EINVAL;

	for (uint32_t i = 0; i < rte->n_nexts; i++) {
		mlib_frame_handle_t frame_handle = rte->open_output_frames[i];
		if (frame_handle == MLIB_FRAME_HANDLE_NONE)
			continue;

		struct mlib_pending_entry entry = {
			.frame = frame_handle,
			.rte = rte->nexts[i],
		};

		int res = worker_pending_entries_push(&worker->pending_entries, entry);
		if (res != 0) {
			MLIB_LOG_ERR("failed to push entries error: err = %d", res);
			return res;
		}

		// Clear frame handle from the local context of the rte/node
		rte->open_output_frames[i] = MLIB_FRAME_HANDLE_NONE;
	}

	return 0;
}

int mlib_worker_run_once(struct mlib_worker *worker)
{
	uint32_t rte_idx;
	for (rte_idx = 0; rte_idx < worker->n_rtes; rte_idx++) {
		struct mlib_rte *rte = &worker->rtes[rte_idx];
		if (!rte)
			continue;
		mlib_rte_handle_t rte_handle = mlib_worker_create_rte_handle(rte);

		const struct mlib_node *node = mlib_get_node(rte->this_node_reg);
		if (!mlib_node_is_input(node)) {
			continue;
		}

		uint32_t processed_packets =
			node->process_frame(worker, rte_handle, MLIB_FRAME_HANDLE_NONE);
		rte->counter_packets += processed_packets;
		rte->counter_calls++;

		mlib_worker_flush_rte_frames(worker, rte_handle);
	}

#ifdef MOS_LOW_RES_IRQ_MODE
	if (worker_pending_entries_count(&worker->pending_entries) == 0) {
		return -ENOBUFS;
	}
#endif

	while (worker_pending_entries_count(&worker->pending_entries) != 0) {
		struct mlib_pending_entry entry;
		if (worker_pending_entries_pop(&worker->pending_entries, &entry) != 0) {
			MLIB_LOG_ERR("failed to pop from pending entries");
			break;
		}

		struct mlib_rte *rte = mlib_get_rte(entry.rte);
		if (!rte)
			continue;
		const struct mlib_node *node = mlib_get_node(rte->this_node_reg);

		uint32_t processed_packets = node->process_frame(worker, entry.rte, entry.frame);
		rte->counter_packets += processed_packets;
		rte->counter_calls++;

		if (mlib_worker_flush_rte_frames(worker, entry.rte) != 0) {
			MLIB_LOG_ERR("failed to flush rte frames");
		}

		mlib_frame_pool_free(worker->frame_pool, entry.frame);
	}

	return 0;
}

__attribute__((__noreturn__)) void mlib_worker_run_loop(struct mlib_worker *worker,
							struct mlib_worker_counters *counters,
							mos_atomic_int_t *do_park)
{

	MOS_RCU_STORE_RELAXED(counters->offline, 0);
	MOS_RCU_STORE_RELAXED(counters->in_use, 1);
	MOS_RCU_STORE_RELAXED(counters->is_parked, 0);
	__atomic_thread_fence(__ATOMIC_SEQ_CST);

	// Get an array of rx nodes
	struct mlib_rte *rx_rtes[MLIB_WORKER_MAX_RTES];
	uint32_t n_rte = 0;

	for (uint32_t i = 0; i < worker->n_rtes; i++) {
		struct mlib_rte *rte = &worker->rtes[i];
		if (!rte)
			continue;

		const struct mlib_node *node = mlib_get_node(rte->this_node_reg);
		if (!mlib_node_is_input(node))
			continue;

		rx_rtes[n_rte] = rte;
		n_rte++;
	}

	for (;;) {
		MOS_ASSERT(do_park != NULL);

		/* Check for barrier park */
		while (__mos_unlikely(MOS_RCU_LOAD(*do_park) == 1)) {
			MOS_RCU_STORE(counters->is_parked, 1);

			/* Spin */
			while (MOS_RCU_LOAD(*do_park) != 0) {
			}

			/* A subtle race condition when QEMU vCPUs are descheduled by the host. If
			 * the immediate request puts up the barrier, ccore reads this core as
			 * parked ( because the park below hasn't run) and starts writing. Imagine
			 * this core resumes, stores is_parked=0, and runs the loop and we have a
			 * race. */
			MOS_RCU_STORE(counters->is_parked, 0);
			__atomic_thread_fence(__ATOMIC_SEQ_CST);
		}

		/* Update counters */
		{
			MOS_RCU_MARK_UNSAFE_OKAY();
			MOS_RCU_STORE(counters->worker_loop_counter,
				      MOS_RCU_UNSAFE_LOAD(counters->worker_loop_counter) + 1);
		}

		/* RX loop */
		for (uint32_t i = 0; i < n_rte; i++) {
			struct mlib_rte *rte = rx_rtes[i];
			mlib_rte_handle_t rte_handle = mlib_worker_create_rte_handle(rte);
			const struct mlib_node *node = mlib_get_node(rte->this_node_reg);

			uint32_t packets_processed =
				node->process_frame(worker, rte_handle, MLIB_FRAME_HANDLE_NONE);

			rte->counter_calls++;
			rte->counter_packets += packets_processed;

			mlib_worker_flush_rte_frames(worker, rte_handle);
		}

		while (worker_pending_entries_count(&worker->pending_entries) != 0) {
			struct mlib_pending_entry entry;
			if (worker_pending_entries_pop(&worker->pending_entries, &entry) != 0) {
				MLIB_LOG_ERR("failed to pop from pending entries");
				break;
			}

			struct mlib_rte *rte = mlib_get_rte(entry.rte);
			if (!rte)
				continue;

			const struct mlib_node *node = mlib_get_node(rte->this_node_reg);

			uint32_t packets_processed =
				node->process_frame(worker, entry.rte, entry.frame);

			rte->counter_calls++;
			rte->counter_packets += packets_processed;

			if (mlib_worker_flush_rte_frames(worker, entry.rte) != 0) {
				MLIB_LOG_ERR("failed to flush rte frames");
			}

			mlib_frame_pool_free(worker->frame_pool, entry.frame);
		}
	}
}

/*
 * These create/get rte/node handles look weird because they are to be replaced
 * with fixed-allocators in the future. mlib_*_handle_t just defines struct mlib_* * (a
 * pointer) but later will be represented by uint32_t. These function serve as abstractions
 * so that we don't have to change things in a lot of places.
 */
mlib_rte_handle_t mlib_worker_create_rte_handle(struct mlib_rte *rte)
{
	return rte;
}

mlib_node_handle_t mlib_worker_create_node_handle(const struct mlib_node *node)
{
	return node;
}

struct mlib_rte *mlib_get_rte(mlib_rte_handle_t handle)
{
	return handle;
}
const struct mlib_node *mlib_get_node(mlib_node_handle_t handle)
{
	return handle;
}
