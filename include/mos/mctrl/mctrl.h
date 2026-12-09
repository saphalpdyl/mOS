/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_MCTRL_H
#define MOS_MCTRL_H

#include <stdint.h>

#include "mos/mctrl/lifecycle.h"

int mctrl_handle_request(struct mctrl_instance *instance, uint8_t *buf, uint32_t len,
			 uint8_t *reply, uint32_t reply_len);

#endif // MOS_MCTRL_H
