/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "uk_moxy_82599.h"

#include <stdarg.h>
#include <stdio.h>
#include <uk/bus/pci.h>
#include <uk/netdev.h>
#include <uk/paging.h>

#include "mos/mnet/endian.h"

#include "moxy_82599.h"

static struct moxy_82599_dev devs[MOXY_82599_MAX_DEVS_N] = {0};
static size_t n_devs = 0;

void moxy_82599_log(const char *fmt, ...)
{
	char buf[256];
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);

	uk_pr_err("moxy-82599: %s\n", buf);
}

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

static int moxy_82599_add_dev(struct pci_device *dev)
{
	if (n_devs >= MOXY_82599_MAX_DEVS_N) {
		uk_pr_warn("moxy-82599: more than supported devices found (max=%d). dropping...\n",
			   MOXY_82599_MAX_DEVS_N);
		return 0;
	}

	/* Datasheet Section 9.3 > Table 9-1 */
	uint32_t class_code = (pci_read32(dev, 0x8) & 0xFFFFFF00) >> 8;
	if (class_code != MOXY_82599_PCI_CLASS_NIC) {
		uk_pr_err("moxy-82599: dev %zu has class_code 0x%x. device is not a NIC.\n", n_devs,
			  class_code);
		return 0;
	}

	/* Stacon = STAtus CONtrol*/
	uint32_t stacon_id = pci_read32(dev, 0x4);
	uint16_t control_reg = (uint16_t)((stacon_id & MOXY_82599_MASK_32_LO));

	uk_pr_err("moxy-82599: got control_reg=0x%x\n\n", control_reg);
	/* PCI Bus Master Enable */
	pci_write32(dev, 0x4, stacon_id | 0x4);

	uint32_t devven_id = pci_read32(dev, 0x0);
	uint16_t dev_id = (uint16_t)((devven_id & MOXY_82599_MASK_32_HI) >> 16);
	uint16_t ven_id = (uint16_t)(devven_id & MOXY_82599_MASK_32_LO);

	uk_pr_err("moxy-82599: got dev_id 0x%x and ven_id 0x%x\n", dev_id, ven_id);

	uint32_t lo = pci_read32(dev, 0x10);
	uint32_t hi = pci_read32(dev, 0x14);
	uint64_t bar0 = (((uint64_t)(hi) << 32) | (lo & ~0xfu));

	devs[n_devs].device_id = dev_id;
	devs[n_devs].vendor_id = ven_id;
	devs[n_devs].regs = (uint8_t *)bar0;

	moxy_82599_mac_t mac = {0};
	moxy_82599_get_hwaddr(&devs[n_devs], mac);

	uk_pr_info("moxy-82599: got hwaddr %02x:%02x:%02x:%02x:%02x:%02x\n", mac[0], mac[1], mac[2],
		   mac[3], mac[4], mac[5]);

	uk_pr_info("moxy-82599: device read successfully, dev_id=%zu\n\n", n_devs);

	if (moxy_82599_init(&devs[n_devs]) != 0) {
		uk_pr_info("moxy-82599: moxy init failed, dev_id=%zu\n\n", n_devs);
	}

	n_devs++;

	return 0;
}

size_t moxy_82599_get_pci_device_count()
{
	return n_devs;
}
int moxy_82599_get_pci_device(size_t device_idx, struct moxy_82599_dev *out_dev)
{
	if (device_idx + 1 > n_devs) {
		return -ERANGE;
	}

	*out_dev = devs[device_idx];
	return 0;
}

uint64_t moxy_82599_to_physmem(void *p)
{
	return uk_paging_virt_to_phys((__vaddr_t)p);
}

static const struct pci_device_id moxy_82599_ids[] = {{PCI_DEVICE_ID(0x8086, 0x10fb)},
						{PCI_ANY_DEVICE_ID}};

static struct pci_driver moxy_82599_driver = {
	.device_ids = moxy_82599_ids,
	.add_dev = moxy_82599_add_dev,
};

PCI_REGISTER_DRIVER(&moxy_82599_driver);