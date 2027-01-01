/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_MOXY_COMMON_PCI_H
#define MOS_MOXY_COMMON_PCI_H

#include <stddef.h>
#include <stdint.h>
#include <uk/bus/pci.h>

#define __moxy_always_inline inline __attribute__((__always_inline__))

#define MOXY_MASK_32_HI 0xFFFF0000
#define MOXY_MASK_32_LO 0x0000FFFF

#define MOXY_PCI_CLASS_NIC 0x020000

#define MOXY_PCI_BAR_SPACE_MEM	 0x0
#define MOXY_PCI_BAR_SPACE_IO	 0x1
#define MOXY_PCI_BAR_MEM_SIZE_64 0x2
#define MOXY_PCI_BAR_MEM_SIZE_32 0x0

static uint32_t pci_read32(struct pci_device *dev, uint8_t offset)
{
	uint32_t where = PCI_ENABLE_BIT | ((uint32_t)dev->addr.bus << PCI_BUS_SHIFT) |
			 ((uint32_t)dev->addr.devid << PCI_DEVICE_SHIFT) |
			 ((uint32_t)dev->addr.function << PCI_FUNCTION_SHIFT) | (offset & 0xfc);

	uk_arch_x86_64_outl(PCI_CONFIG_ADDR, where);
	return uk_arch_x86_64_inl(PCI_CONFIG_DATA);
}

static void pci_write32(struct pci_device *dev, uint8_t offset, uint32_t value)
{

	uint32_t where = PCI_ENABLE_BIT | ((uint32_t)dev->addr.bus << PCI_BUS_SHIFT) |
			 ((uint32_t)dev->addr.devid << PCI_DEVICE_SHIFT) |
			 ((uint32_t)dev->addr.function << PCI_FUNCTION_SHIFT) | (offset & 0xfc);

	uk_arch_x86_64_outl(PCI_CONFIG_ADDR, where);
	uk_arch_x86_64_outl(PCI_CONFIG_DATA, value);
}

/* Class code: upper 24 bits of 0x08 */
static inline uint32_t moxy_pci_read_class(struct pci_device *dev)
{
	return (pci_read32(dev, 0x8) & 0xFFFFFF00) >> 8;
}

static inline void moxy_pci_read_ids(struct pci_device *dev, uint16_t *dev_id, uint16_t *ven_id)
{
	uint32_t devven_id = pci_read32(dev, 0x0);

	*dev_id = (uint16_t)((devven_id & MOXY_MASK_32_HI) >> 16);
	*ven_id = (uint16_t)(devven_id & MOXY_MASK_32_LO);
}

/* Sets Bus Master Enable in the command register (0x04). Returns the old command register. */
static inline uint16_t moxy_pci_enable_bus_master(struct pci_device *dev)
{
	/* Stacon = STAtus CONtrol*/
	uint32_t stacon_id = pci_read32(dev, 0x4);

	pci_write32(dev, 0x4, (stacon_id & 0xffff) | 0x4);
	return (uint16_t)(stacon_id & MOXY_MASK_32_LO);
}

static __moxy_always_inline uint16_t moxy_pci_disable_interrupt(struct pci_device *dev)
{
	uint32_t stacon_id = pci_read32(dev, 0x4);
	pci_write32(dev, 0x4, (stacon_id & 0xffff) | 0x0400);
	return (uint16_t)(stacon_id & MOXY_MASK_32_LO);
}

static __moxy_always_inline uint16_t moxy_pci_enable_mem_space(struct pci_device *dev)
{
	uint32_t stacon_id = pci_read32(dev, 0x4);
	pci_write32(dev, 0x4, (stacon_id & 0xffff) | 0x2);
	return (uint16_t)(stacon_id & MOXY_MASK_32_LO);
}

static __moxy_always_inline uint8_t moxy_pci_stat_get_cap_list(struct pci_device *dev)
{
	uint32_t stacon_id = pci_read32(dev, 0x4);
	return (uint8_t)((stacon_id >> 20) & 1);
}

static __moxy_always_inline uint8_t moxy_pci_get_cap_ptr(struct pci_device *dev)
{
	uint32_t cap_ptr = pci_read32(dev, 0x34);
	return (uint8_t)(cap_ptr & 0xfc);
}

static __moxy_always_inline uint64_t moxy_pci_bar_n_to_addr(struct pci_device *dev, uint8_t n)
{
	if (n > 5)
		return 0;

	uint32_t bar_off = 0x10 + n * 4;
	uint32_t lo = pci_read32(dev, bar_off);

	uint8_t bar_space = (lo & 0x1u);

	/* 0x0 for 32-bit, 0x2 for 64-bits */
	uint8_t bar_type = (lo & 0x6) >> 1;

	if (bar_space == MOXY_PCI_BAR_SPACE_MEM) {

		switch (bar_type) {
		case MOXY_PCI_BAR_MEM_SIZE_32:
			return (uint64_t)(lo & ~0xfu);
		case MOXY_PCI_BAR_MEM_SIZE_64: {
			if (n > 4) /* 64-bit requires 2 BAR-slots */
				return 0;

			uint64_t hi = pci_read32(dev, bar_off + 4);
			return (hi << 32) | (lo & ~0xfu);
		}
		default:
			return 0;
		}
	}

	return 0;
}

#endif // MOS_MOXY_COMMON_PCI_H
