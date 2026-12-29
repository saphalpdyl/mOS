/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_NET_STACK_H
#define MOS_NET_STACK_H

#include "mos/mctrl/lifecycle.h"
#include "mos/mlib/core/fifo.h"

/* Requests on this listener are handled against instance */
int mctrl_net_setup_listener(struct mctrl_instance *instance);
int mctrl_net_init(unsigned int dev_id);

struct mnet_interface_config *mnet_net_get_detected_interfaces();
uint32_t mnet_net_get_detected_interfaces_count();

void mctrl_net_poll(void);

#endif // MOS_NET_STACK_H
