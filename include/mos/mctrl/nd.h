/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_ND_H
#define MOS_ND_H

#include "mos/mctrl/lifecycle.h"
#include "mos/mnet/ip6/ip6_neigh.h"

int mctrl_neigh_start_probe_timer(struct mctrl_instance *instance,
				  struct mnet_neigh_cache_entry *nh_entry, uint32_t entry_idx,
				  uint32_t interval_ms, uint32_t n_max_tries);
int mctrl_neigh_stop_probe_timer(struct mctrl_instance *instance, uint32_t entry_idx);

#endif // MOS_ND_H
