/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <uk/bus/pci.h>
#include <uk/netdev.h>
#include <uk/paging.h>

#include "moxy_pci.h"
#include "moxy_virtio.h"

#define MOXY_VIRTIO_MAX_DEVS_N	    16
#define MOXY_VIRTIO_CAP_DEPTH_MAX_N 48

static struct moxy_virtio_dev devs[MOXY_VIRTIO_MAX_DEVS_N];
static size_t n_devs = 0;

static int moxy_virtio_walk_caps(struct pci_device *pci_dev, struct moxy_virtio_dev *dev,
				 uint8_t cap_offset, uint8_t step)
{
#define MOXY_PCI_GET_CAP_ID_VENDOR(dword) ((uint8_t)(dword))
#define MOXY_PCI_GET_CAP_NEXT(dword)	  ((uint8_t)(dword >> 8))
#define MOXY_PCI_GET_CAP_LEN(dword)	  ((uint8_t)(dword >> 16))
#define MOXY_PCI_GET_CAP_CFG_TYPE(dword)  ((uint8_t)(dword >> 24))
#define MOXY_PCI_GET_CAP_BAR(dword)	  ((uint8_t)(dword))
#define MOXY_PCI_GET_CAP_ID(dword)	  ((uint8_t)(dword >> 8))

	if (cap_offset == 0 || step >= MOXY_VIRTIO_CAP_DEPTH_MAX_N)
		return 0;

	uint32_t res = pci_read32(pci_dev, cap_offset);
	uint8_t vendor_cap_id = MOXY_PCI_GET_CAP_ID_VENDOR(res);
	uint8_t cfg_type = MOXY_PCI_GET_CAP_CFG_TYPE(res);
	uint8_t cap_next = MOXY_PCI_GET_CAP_NEXT(res);
	uint8_t cap_len = MOXY_PCI_GET_CAP_LEN(res);

	if (vendor_cap_id != 0x09) { /* Not virtio */
		goto next_cap;
	}

	if (cap_len < 16) {
		goto next_cap;
	}

	res = pci_read32(pci_dev, cap_offset + 4);
	uint8_t bar = MOXY_PCI_GET_CAP_BAR(res);

	uint64_t bar_addr_u64 = moxy_pci_bar_n_to_addr(pci_dev, bar);
	if (bar_addr_u64 == 0) {
		goto next_cap;
	}

	uint8_t *bar_addr = (uint8_t *)bar_addr_u64;
	uint32_t cap_bar_offset = pci_read32(pci_dev, cap_offset + 4 + 4);
	uint32_t cap_body_len = pci_read32(pci_dev, cap_offset + 4 + 4 + 4);

	switch (cfg_type) {
	case MOXY_VIRTIO_PCI_CAP_COMMON_CFG:
		if (cap_body_len < sizeof(struct moxy_virtio_pci_common_cfg) ||
		    dev->common_cfg != NULL)
			goto next_cap;

		dev->common_cfg =
			(volatile struct moxy_virtio_pci_common_cfg *)(bar_addr + cap_bar_offset);
		break;
	case MOXY_VIRTIO_PCI_CAP_NOTIFY_CFG: {
		if (cap_len < 20 || dev->notify_base != NULL)
			goto next_cap;

		uint32_t notify_off_multiplier =
			pci_read32(pci_dev, cap_offset + sizeof(struct virtio_pci_cap));
		dev->notify_off_multiplier = notify_off_multiplier;
		dev->notify_base = bar_addr + cap_bar_offset;
		break;
	}
	case MOXY_VIRTIO_PCI_CAP_ISR_CFG:
		if (dev->isr_cap != 0)
			goto next_cap;

		dev->isr_cap = bar_addr + cap_bar_offset;
		break;
	case MOXY_VIRTIO_PCI_CAP_DEVICE_CFG:
		if (cap_body_len < 8 || dev->dev_config != NULL)
			goto next_cap;

		dev->dev_config = (volatile struct moxy_virtio_config *)(bar_addr + cap_bar_offset);
		break;
	case MOXY_VIRTIO_PCI_CAP_PCI_CFG:
	case MOXY_VIRTIO_PCI_CAP_SHARED_MEMORY_CFG:
	case MOXY_VIRTIO_PCI_CAP_VENDOR_CFG:
	default:
		break;
	}

next_cap:
	return moxy_virtio_walk_caps(pci_dev, dev, cap_next, step + 1);
}

static int moxy_virtio_add_dev(struct pci_device *dev)
{
	if (n_devs >= MOXY_VIRTIO_MAX_DEVS_N) {
		uk_pr_warn("moxy-virtio: more than supported devices");
		return 0;
	}

	uint16_t control_reg = moxy_pci_enable_bus_master(dev);

	uk_pr_err("moxy-virtio: got control_reg=0x%x\n\n", control_reg);

	control_reg = moxy_pci_disable_interrupt(dev);
	uk_pr_err("moxy-virtio: got control_reg=0x%x\n\n", control_reg);

	control_reg = moxy_pci_enable_mem_space(dev);
	uk_pr_err("moxy-virtio: got control_reg=0x%x\n\n", control_reg);

	uint16_t dev_id, ven_id;
	moxy_pci_read_ids(dev, &dev_id, &ven_id);

	uk_pr_err("moxy-virtio: got dev_id 0x%x and ven_id 0x%x\n", dev_id, ven_id);

	// uint32_t lo = pci_read32(dev, 0x10);
	// uint32_t hi = pci_read32(dev, 0x14);
	devs[n_devs].device_id = dev_id;
	devs[n_devs].vendor_id = ven_id;

	/* Reading for capabilities list status */
	if (!moxy_pci_stat_get_cap_list(dev)) {
		uk_pr_err("moxy-virtio: device is missing capabilities list. aborting..");
		return -EINVAL;
	}

	uint8_t cap_ptr = moxy_pci_get_cap_ptr(dev);
	moxy_virtio_walk_caps(dev, &devs[n_devs], cap_ptr, 0);

	uk_pr_err("moxy-virtio: dev %x:%x common=%p notify=%p mult=%u isr=%p devcfg=%p\n",
		  devs[n_devs].vendor_id, devs[n_devs].device_id, (void *)devs[n_devs].common_cfg,
		  (void *)devs[n_devs].notify_base, devs[n_devs].notify_off_multiplier,
		  (void *)devs[n_devs].isr_cap, (void *)devs[n_devs].dev_config);

	n_devs++;

	return 0;
}

static const struct pci_device_id moxy_virtio_ids[] = {
	{PCI_DEVICE_ID(0x1AF4, 0x1041)},
	{PCI_ANY_DEVICE_ID},
};

static struct pci_driver moxy_virtio_driver = {
	.add_dev = moxy_virtio_add_dev,
	.device_ids = moxy_virtio_ids,
};

PCI_REGISTER_DRIVER(&moxy_virtio_driver);