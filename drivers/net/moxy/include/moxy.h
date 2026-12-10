/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_MOXY_H
#define MOS_MOXY_H

#include <stdint.h>
#include <stdlib.h>

#define MOXY_MAX_DEVS_N	    8
#define MOXY_REG_MAX_WAIT_N 10

#define MOXY_HWADDR_SIZE_BYTES 6

#define MOXY_MASK_32_HI 0xFFFF0000
#define MOXY_MASK_32_LO 0x0000FFFF

#define MOXY_PCI_CLASS_NIC 0x020000

/* CTRL Section 8.2.3.1.1 */
#define MOXY_CTRL      0x0000
#define MOXY_CTRL_RST  (1u << 26)
#define MOXY_CTRL_LRST (1u << 3)

#define __moxy_always_inline inline __attribute__((__always_inline__))

typedef uint8_t moxy_mac_t[MOXY_HWADDR_SIZE_BYTES];

struct moxy_dev {
	uint8_t *regs;
	uint16_t device_id;
	uint16_t vendor_id;
};

int moxy_init(struct moxy_dev *dev);

int moxy_get_hwaddr(struct moxy_dev *dev, moxy_mac_t hwaddr);

static __moxy_always_inline uint32_t moxy_read(struct moxy_dev *dev, uint32_t reg)
{
	__asm__ volatile("" : : : "memory");
	return *(volatile uint32_t *)(dev->regs + reg);
}

static __moxy_always_inline void moxy_write(struct moxy_dev *dev, uint32_t reg, uint32_t value)
{
	__asm__ volatile("" : : : "memory");
	*((volatile uint32_t *)(dev->regs + reg)) = value;
}

static __moxy_always_inline uint32_t moxy_read_flags(struct moxy_dev *dev, uint32_t reg,
						     uint32_t flags)
{
	return moxy_read(dev, reg) & flags;
}

static __moxy_always_inline void moxy_write_flags(struct moxy_dev *dev, uint32_t reg,
						  uint32_t flags, uint32_t value)
{
	moxy_write(dev, reg, (moxy_read(dev, reg) & ~flags) | (flags & value));
}

int moxy_write_flags_wait(struct moxy_dev *dev, uint32_t reg, uint32_t flags, uint32_t value);

static __moxy_always_inline void moxy_clear_flags(struct moxy_dev *dev, int reg, uint32_t flags)
{
	moxy_write(dev, reg, moxy_read(dev, reg) & ~flags);
}

#endif // MOS_MOXY_H
