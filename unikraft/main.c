/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */
/* Empty tables; mapi fills them in PRE_PASS */

#include "mos/mctrl/lifecycle.h"
#include "mos/mctrl/net_stack.h"
#include "mos/mlib/core/log.h"

#define MCTRL_CONTROL_DEV_ID 0x2

struct mctrl_instance instance;

int main(void)
{
	int res = 0;
	if ((res = mctrl_lifecycle_init(&instance)) < 0) {
		MLIB_LOG_ERR("mctrl failed to initialize global tables: err = %d", res);
		return res;
	}

	/* The entirety of the system lives on a loop here*/
	if ((res = mctrl_net_init(MCTRL_CONTROL_DEV_ID)) < 0) {
		MLIB_LOG_ERR("mctrl: failed to initialize control device: err=%d", res);
		goto cleanup;
	}

	if ((res = mctrl_net_setup_listener(&instance)) < 0) {
		MLIB_LOG_ERR("mctrl: failed to setup TCP listener: err=%d", res);
		goto cleanup;
	}

	uint8_t shutdown = 0;
	for (;;) {
		if (shutdown)
			break;

		/* Polls the driver and checks for TCP timeouts*/
		mctrl_net_poll();
	}

cleanup:
	if ((res = mctrl_lifecycle_deinit(&instance)) < 0) {
		MLIB_LOG_ERR("mctrl failed to deinit global tables: err = %d", res);
		return res;
	}

	return 0;
}