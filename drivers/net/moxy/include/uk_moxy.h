/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_UK_MOXY_H
#define MOS_UK_MOXY_H

#include "moxy.h"

size_t moxy_get_pci_device_count(void);
int moxy_get_pci_device(size_t device_idx, struct moxy_dev *out_dev);

#endif // MOS_UK_MOXY_H
