/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_UK_MOXY_VIRTIO_H
#define MOS_UK_MOXY_VIRTIO_H

#include "moxy_virtio.h"

size_t moxy_virtio_get_pci_device_count(void);
int moxy_virtio_get_pci_device(size_t device_idx, struct moxy_virtio_dev *dev);

#endif // MOS_UK_MOXY_VIRTIO_H
