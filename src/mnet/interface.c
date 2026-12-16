/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/mnet/interface.h"

#include <errno.h>

int mnet_interface_table_set(struct mnet_interface_table *table, uint32_t ifindex,
			     const struct mnet_interface *iface)
{
	if (ifindex >= MNET_MAX_INTERFACES)
		return -EINVAL;

	uint8_t iface_flags = MOS_RCU_LOAD(table->ifaces[ifindex].flags);

	// if ((!(iface_flags & MNET_INTERFACE_FLAG_USED)) ||
	//     (iface_flags & MNET_INTERFACE_FLAG_RETIRED))
	//	return -EEXIST;

	if ((iface_flags & MNET_INTERFACE_FLAG_RETIRED) || (iface_flags & MNET_INTERFACE_FLAG_USED))
		return -EBUSY;

	table->ifaces[ifindex] = *iface;
	table->ifaces[ifindex].ifindex = ifindex;

	uint8_t flags = 0;
	flags |= MNET_INTERFACE_FLAG_USED;
	MOS_RCU_STORE(table->ifaces[ifindex].flags, flags);

	table->n_interfaces++;

	return 0;
}

int mnet_interface_table_clear(struct mnet_interface_table *table, uint32_t ifindex)
{
	struct mnet_interface *iface = mnet_interface_table_get(table, ifindex);
	if (!iface)
		return -ENOENT;

	table->n_interfaces--;

	return 0;
}

void mnet_interface_table_reclaim(struct mnet_interface_table *table)
{
	for (int i = 0; i < table->n_retired_ifaces; i++) {
		struct mnet_interface *iface = &table->ifaces[i];

		if (iface->backend && iface->port)
			iface->backend->port_close(iface->port);

		memset(iface, 0, sizeof(struct mnet_interface));
	}

	memset(table->retired_ifaces, 0, sizeof(struct mnet_interface) * MNET_MAX_INTERFACES);
	table->n_retired_ifaces = 0;
}
