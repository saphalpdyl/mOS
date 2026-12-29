/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/mctrl/ccore.h"
#include "mos/mctrl/net_stack.h"
#include "mos/mnet/fib/adj.h"
#include "mos/mnet/fib/lko.h"
#include "mos/mnet/fib/lpm.h"
#include "mos/mnet/mnet.h"
#include "mos/mnet/srv6/seg6.h"

static __mos_always_inline void mctrl_synchornize_wait(struct mctrl_instance *instance)
{
	uint64_t snapshots[MCTRL_DCORE_MAX];
	for (int i = 0; i < instance->n_workers; i++) {
		snapshots[i] = MOS_RCU_LOAD(
			instance->dcore_counters[mctrl_dcore_ids[i]].worker_loop_counter);
	}

	for (int i = 0; i < instance->n_workers; i++) {
		/* Spin while the dcore is online and the counter hasn't changed */
		while (!MOS_RCU_LOAD(instance->dcore_counters[mctrl_dcore_ids[i]].offline) &&
		       (MOS_RCU_LOAD(
				instance->dcore_counters[mctrl_dcore_ids[i]].worker_loop_counter) ==
			snapshots[i])) {
			__builtin_ia32_pause();
		}
	}
}

/* RCU pattern: spins until it detects changes in all dcore counters (quiescent state) and applies
 * removes */
void mctrl_synchronize(struct mctrl_instance *instance)
{
	int is_dcores_parked = MOS_RCU_LOAD(instance->mctrl__atomic_global_dcores_barrier);
	/*
	 * IMPORTANT: This is the case of Store buffering: two cores writing their own flags and
	 * then reading the others. It requires explicit use of fences.
	 */
	if (is_dcores_parked) {
		/* Spin until all dcores acknowledge the park */
		uint8_t all_parked;

		do {
			all_parked = 1;
			for (int i = 0; i < instance->n_workers; i++) {
				/* Ignore offline cores */
				if (MOS_RCU_LOAD(
					    instance->dcore_counters[mctrl_dcore_ids[i]].offline))
					continue;

				all_parked =
					all_parked &&
					MOS_RCU_LOAD(instance->dcore_counters[mctrl_dcore_ids[i]]
							     .is_parked);
			}

		} while (all_parked != 1);

		struct mctrl_barrier_op_entry op_entry;
		while (mctrl_barrier_op_count(&instance->barrier_ops) != 0) {
			int res = mctrl_barrier_op_pop(&instance->barrier_ops, &op_entry);
			if (res != 0) {
				break;
			}

			op_entry.run(instance, op_entry.args);
		}

		MOS_RCU_STORE(instance->mctrl__atomic_global_dcores_barrier, 0);
		__atomic_thread_fence(__ATOMIC_SEQ_CST);

	} else {
		mctrl_synchornize_wait(instance);
	}

	uint64_t n_reclaimed = 0;

	/* Quiescent region; free to remove */
	struct mnet_fib_lko_table *lko_table = instance->glts_store.modules[MNET_WM_LKO_TABLE];
	n_reclaimed += mnet_fib_lko_table_reclaim(lko_table);

	struct mnet_fib_adj_table *adj_table = instance->glts_store.modules[MNET_WM_ADJ_TABLE];
	n_reclaimed += mnet_fib_adj_table_reclaim(adj_table);

	struct mnet_fib_seg6_encap_table *encap_table =
		instance->glts_store.modules[MNET_WM_SEG6_ENCAP_TABLE];
	n_reclaimed += mnet_fib_seg6_encap_table_reclaim(encap_table);

	struct mnet_fib_seg6_local_table *local_table =
		instance->glts_store.modules[MNET_WM_SEG6_LOCAL_TABLE];
	n_reclaimed += mnet_fib_seg6_local_table_reclaim(local_table);

	struct mnet_fib_lpm_hash_table *route_table =
		instance->glts_store.modules[MNET_WM_ROUTE_TABLE];
	mnet_fib_lpm_hash_table_reclaim(route_table);

	if (n_reclaimed > 0 && !is_dcores_parked)
		mctrl_synchornize_wait(instance);
}
