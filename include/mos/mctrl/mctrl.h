/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_MCTRL_H
#define MOS_MCTRL_H

#include <stdint.h>

int mctrl_handle_request(uint8_t *buf, uint32_t len, uint8_t *reply, uint32_t reply_len);

#endif // MOS_MCTRL_H
