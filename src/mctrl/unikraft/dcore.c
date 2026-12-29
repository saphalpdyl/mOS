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

	struct mlib_worker_counters *counters = &instance.dcore_counters[cpu_idx];

#ifdef MOS_LOW_RES_IRQ_MODE
#define HLT_AFTER_IDLE_COUNT 5

	if (mos_idle_dcore_init() != 0) {
		uk_lcpu_halt();
	}

	for (;;) {
		if (__atomic_load_n(&instance.mctrl__atomic_global_dcores_start,
				    __ATOMIC_ACQUIRE) == 1)
			break;

		mos_idle_halt();
	}

	uint32_t idle_count = 0;

	MOS_RCU_STORE(instance.dcore_counters[cpu_idx].offline, 0);
	MOS_RCU_STORE(instance.dcore_counters[cpu_idx].in_use, 1);
	MOS_RCU_STORE_RELAXED(counters->is_parked, 0);

	for (;;) {
		if (idle_count >= HLT_AFTER_IDLE_COUNT) {
			idle_count = 0;

			MOS_RCU_STORE(instance.dcore_counters[cpu_idx].offline, 1);
			mos_idle_halt();

			MOS_RCU_STORE(instance.dcore_counters[cpu_idx].offline, 0);
			__atomic_thread_fence(__ATOMIC_SEQ_CST);
		}

		mos_atomic_int_t *do_park = &instance.mctrl__atomic_global_dcores_barrier;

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

		{
			MOS_RCU_MARK_UNSAFE_OKAY();
			MOS_RCU_STORE(
				instance.dcore_counters[cpu_idx].worker_loop_counter,
				MOS_RCU_UNSAFE_LOAD(
					instance.dcore_counters[cpu_idx].worker_loop_counter) +
					1);
		}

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
	mlib_worker_run_loop(instance.workers[cpu_idx], counters,
			     &instance.mctrl__atomic_global_dcores_barrier);
};
