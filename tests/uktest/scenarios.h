/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_UKTEST_SCENARIOS_H
#define MOS_UKTEST_SCENARIOS_H

#include "mos/config.h"

/*
 * Config for tools/uktest scenario `name`: end, endx, dt6, encap, encap_red, fib.
 * 0 or a negative errno
 */
int mos_uktest_config(struct mos_config *config, const char *name);

#endif // MOS_UKTEST_SCENARIOS_H
