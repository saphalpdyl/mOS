/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_UK_MOXY_82599_H
#define MOS_UK_MOXY_82599_H

#include "moxy_82599.h"

size_t moxy_82599_get_pci_device_count(void);
int moxy_82599_get_pci_device(size_t device_idx, struct moxy_82599_dev *out_dev);

#endif // MOS_UK_MOXY_82599_H
