/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <uk/essentials.h>
#include <uk/lcpu.h>

#include "mos/mctrl/ccore.h"
#include "mos/mctrl/irq.h"
#include "mos/mlib/graph/worker.h"

__noreturn void mctrl_dcore_worker_loop(void)
{
	/*
	 * Custom CPU start entry never inits the lcpu automatically, causing triple faults.
	 */
	struct uk_lcpu *this_lcpu = uk_lcpu_get_current();

	if (uk_lcpu_init(this_lcpu) != 0)
		uk_lcpu_halt();

	uint64_t cpu_idx = uk_pcpuvar_current_get(uk_pcpuvar_cpu_idx);

#ifdef MOS_LOW_RES_IRQ_MODE
	if (mos_idle_dcore_init() != 0) {
		for (;;) {
		}
	}

	for (;;) {
		if (__atomic_load_n(&instance.mctrl__atomic_global_dcores_start,
				    __ATOMIC_ACQUIRE) == 1)
			break;

		mos_idle_halt();
	}

#define HLT_AFTER_IDLE_COUNT 5
	uint32_t idle_count = 0;
	for (;;) {
		if (idle_count >= HLT_AFTER_IDLE_COUNT) {
			idle_count = 0;

			MOS_RCU_STORE(instance.dcore_counters[cpu_idx].offline, 1);
			mos_idle_halt();
			MOS_RCU_STORE_SEQ_CST(instance.dcore_counters[cpu_idx].offline, 0);
		}

		{
			MOS_RCU_MARK_UNSAFE_OKAY();
			MOS_RCU_STORE(
				instance.dcore_counters[cpu_idx].worker_loop_counter,
				MOS_RCU_UNSAFE_LOAD(
					instance.dcore_counters[cpu_idx].worker_loop_counter) +
					1);
		}

		MOS_RCU_STORE(instance.dcore_counters[cpu_idx].offline, 0);
		MOS_RCU_STORE(instance.dcore_counters[cpu_idx].in_use, 1);

		if (mlib_worker_run_once(instance.workers[cpu_idx]) == -ENOBUFS) {
			idle_count++;
			continue;
		}

		idle_count = 0;
	}
#endif

	for (;;) {
		if (__atomic_load_n(&instance.mctrl__atomic_global_dcores_start,
				    __ATOMIC_ACQUIRE) == 1)
			break;
	}
	mlib_worker_run_loop(instance.workers[cpu_idx], &instance.dcore_counters[cpu_idx]);
};
