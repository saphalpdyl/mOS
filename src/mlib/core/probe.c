/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/mlib/core/probe.h"

#ifdef BENCH_PROBES

#include "mos/mlib/core/log.h"

struct mlib_probe mlib_probes[MLIB_PROBE_N];

static const char *mlib_probe_names[MLIB_PROBE_N] = {
	[MLIB_PROBE_FIB_SEARCH] = "fib-search",	      [MLIB_PROBE_TX_SEND] = "tx-send",
	[MLIB_PROBE_RX_FETCH] = "rx-fetch",	      [MLIB_PROBE_RX_REFILL] = "rx-refill",
	[MLIB_PROBE_RX_FETCH_ONLY] = "rx-fetch-only", [MLIB_PROBE_IPINPUT] = "ip6-input",
	[MLIB_PROBE_IPREWRITE] = "ip6-rewrite",	      [MLIB_PROBE_ALL] = "worker-all"};

void mlib_probe_report(void)
{
	for (int i = 0; i < MLIB_PROBE_N; i++) {
		struct mlib_probe *p = &mlib_probes[i];
		if (p->pkts == 0)
			continue;

		MLIB_LOG_INFO("probe: %-14s %6llu ticks/pkt  %10llu pkts", mlib_probe_names[i],
			      (unsigned long long)(p->ticks / p->pkts),
			      (unsigned long long)p->pkts);
		p->ticks = 0;
		p->pkts = 0;
	}
}

#endif
