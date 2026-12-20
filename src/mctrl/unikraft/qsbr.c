/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/mctrl/ccore.h"
#include "mos/mnet/fib/adj.h"
#include "mos/mnet/fib/lko.h"
#include "mos/mnet/fib/lpm.h"
#include "mos/mnet/mnet.h"
#include "mos/mnet/srv6/seg6.h"

void __mos_always_inline _mctrl_synchornize_wait(struct mctrl_instance *instance)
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
	_mctrl_synchornize_wait(instance);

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

	if (n_reclaimed > 0)
		_mctrl_synchornize_wait(instance);
}
