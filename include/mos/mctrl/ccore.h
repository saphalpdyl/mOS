/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_MCTRL_CCORE_H
#define MOS_MCTRL_CCORE_H

#include <stdint.h>

#include "mos/mctrl/lifecycle.h"

extern struct mctrl_instance instance;
extern uint64_t mctrl_dcore_ids[MCTRL_DCORE_MAX];

void mctrl_dcore_worker_loop(void);
void mctrl_punt_ring_poll(struct mctrl_instance *instance);
void mctrl_synchronize(struct mctrl_instance *instance);

#endif // MOS_MCTRL_CCORE_H
