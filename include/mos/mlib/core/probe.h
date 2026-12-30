/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_PROBE_H
#define MOS_PROBE_H

#include <stdint.h>

/* Add a probe: one enum entry here, one name in probe.c */
enum mlib_probe_id {
	MLIB_PROBE_FIB_SEARCH,
	MLIB_PROBE_TX_SEND,
	MLIB_PROBE_RX_FETCH,
	MLIB_PROBE_RX_REFILL,
	MLIB_PROBE_RX_FETCH_ONLY,
	MLIB_PROBE_IPREWRITE,
	MLIB_PROBE_IPTUNREWRITE,
	MLIB_PROBE_IPINPUT,
	MLIB_PROBE_ALL,
	MLIB_PROBE_N,
};

struct mlib_probe {
	uint64_t ticks;
	uint64_t pkts;
};

#ifdef BENCH_PROBES

extern struct mlib_probe mlib_probes[MLIB_PROBE_N];

/* BEGIN and END must be in the same scope; id must be a plain enum name */
#define MLIB_PROBE_BEGIN(id)     \
	__builtin_ia32_lfence(); \
	uint64_t mlib_probe_t0_##id = __builtin_ia32_rdtsc()

#define MLIB_PROBE_END(id, n)                                                         \
	do {                                                                          \
		__builtin_ia32_lfence();                                              \
		mlib_probes[id].ticks += __builtin_ia32_rdtsc() - mlib_probe_t0_##id; \
		mlib_probes[id].pkts += (n);                                          \
	} while (0)

/* Logs ticks/pkt for every probe that saw packets, then resets them */
void mlib_probe_report(void);

#else

#define MLIB_PROBE_BEGIN(id) \
	do {                 \
	} while (0)
#define MLIB_PROBE_END(id, n) \
	do {                  \
	} while (0)

static inline void mlib_probe_report(void)
{
}

#endif

#endif // MOS_PROBE_H
