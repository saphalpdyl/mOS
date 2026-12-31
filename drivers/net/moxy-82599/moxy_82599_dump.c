/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

/* Temporary debug aid: compare against `ethtool -d` from Linux */

#include "moxy_82599.h"

struct moxy_82599_dump_reg {
	const char *name;
	uint32_t offset;
};

static const struct moxy_82599_dump_reg dump_regs[] = {
	{"CTRL", 0x00000},	{"STATUS", 0x00008},	{"CTRL_EXT", 0x00018},
	{"LINKS", 0x042A4},	{"AUTOC", 0x042A0},	{"AUTOC2", 0x042A8},
	{"HLREG0", 0x04240},	{"MAXFRS", 0x04268},	{"MFLCN", 0x04294},
	{"FCTRL", 0x05080},	{"MRQC", 0x0EC80},	{"RDRXCTL", 0x02F00},
	{"RXCTRL", 0x03000},	{"SECRXCTRL", 0x08D00}, {"RXPBSIZE0", 0x03C00},
	{"SRRCTL0", 0x01014},	{"RXDCTL0", 0x01028},	{"RDBAL0", 0x01000},
	{"RDBAH0", 0x01004},	{"RDLEN0", 0x01008},	{"RDH0", 0x01010},
	{"RDT0", 0x01018},
};

void moxy_82599_dump(struct moxy_82599_dev *dev)
{
	size_t n = sizeof(dump_regs) / sizeof(dump_regs[0]);

	for (size_t i = 0; i < n; i++) {
		moxy_82599_log("%-10s 0x%05x = 0x%08x", dump_regs[i].name, dump_regs[i].offset,
			 moxy_82599_read(dev, dump_regs[i].offset));
	}
}
