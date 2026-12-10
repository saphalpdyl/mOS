/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "moxy.h"

#include <errno.h>
#include <unistd.h>

int moxy_get_hwaddr(struct moxy_dev *dev, moxy_mac_t hwaddr)
{
	/* RAL Field Datasheet Sec. 8.2.3.7.8 */
	uint32_t ral = moxy_read(dev, 0x0A200);

	/* RAH Field Datasheet Sec. 8.2.3.7.9 */
	uint32_t rah = moxy_read(dev, 0x0A204);

	hwaddr[5] = (rah & 0xFF00) >> 8;
	hwaddr[4] = rah & 0xFF;
	hwaddr[3] = (ral & 0xFF000000) >> 24;
	hwaddr[2] = (ral & 0xFF0000) >> 16;
	hwaddr[1] = (ral & 0xFF00) >> 8;
	hwaddr[0] = ral & 0xFF;

	return 0;
}

int moxy_init(struct moxy_dev *dev)
{
	int res = 0;

	/* CTRL Section 8.2.3.1.1 */
	/* Set CTRL RST and LRST bit to 1b */
	if ((res = moxy_write_flags_wait(dev, MOXY_CTRL, MOXY_CTRL_RST | MOXY_CTRL_LRST,
					 MOXY_CTRL_RST | MOXY_CTRL_LRST)) < 0) {
		return res;
	}

	return 0;
}

int moxy_write_flags_wait(struct moxy_dev *dev, uint32_t reg, uint32_t flags, uint32_t value)
{
	moxy_write_flags(dev, reg, flags, value);

	uint32_t counter = 0;
	while (counter < MOXY_REG_MAX_WAIT_N) {
		uint32_t cur = moxy_read_flags(dev, reg, flags);
		if (cur == 0) {
			return 0;
		}
		usleep(10000);
		counter++;
	}

	return -ETIMEDOUT;
}
