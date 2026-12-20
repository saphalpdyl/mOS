/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_IRQ_H
#define MOS_IRQ_H

#include <stddef.h>
#include <uk/arch/util.h>
#include <uk/intctlr.h>
#include <uk/lcpu.h>

#define MOS_IDLE_IRQ	32
#define MOS_IDLE_VECTOR (32 + MOS_IDLE_IRQ)
#define TSC_VAL		4499989ull
#define MOS_IDLE_TICKS	4500000ull

#define CPUID1_ECX_TSC_DEADLINE (1u << 24)
#define LVT_TIMER_TSC_DEADLINE	(0b10u << 17) /* LVT timer mode; bits 18:17*/
#define MSR_TSC_DEADLINE	0x6e0

/* Only purpose is to end hlt instr */
static inline int empty_irq_handler(void *arg __attribute__((__unused__)))
{
	return 1;
}

static inline int mos_idle_register(void)
{
	return uk_intctlr_irq_register(MOS_IDLE_IRQ, empty_irq_handler, NULL);
}

static inline int mos_idle_dcore_init(void)
{
	__u32 eax, ebx, ecx, edx;

	uk_arch_x86_64_cpuid(1, 0, &eax, &ebx, &ecx, &edx);
	if (!(ecx & CPUID1_ECX_TSC_DEADLINE))
		return -ENOTSUP;

	uk_arch_x86_64_wrmsr(UK_ARCH_X86_64_APIC_MSR_LVT_TIMER,
			     MOS_IDLE_VECTOR | LVT_TIMER_TSC_DEADLINE, 0);
	__builtin_ia32_mfence();

	return 0;
}

static inline int mos_idle_halt(void)
{
	uk_lcpu_disable_irq();
	uk_arch_x86_64_wrmsrl(MSR_TSC_DEADLINE, __builtin_ia32_rdtsc() + MOS_IDLE_TICKS);
	uk_lcpu_halt_irq();

	return 0;
}

#endif // MOS_IRQ_H
