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
	if (table->ifaces[ifindex].flags & MNET_INTERFACE_FLAG_USED)
		return -EEXIST;

	table->ifaces[ifindex] = *iface;
	table->ifaces[ifindex].ifindex = ifindex;
	table->ifaces[ifindex].flags |= MNET_INTERFACE_FLAG_USED;
	table->n_interfaces++;

	return 0;
}

int mnet_interface_table_clear(struct mnet_interface_table *table, uint32_t ifindex)
{
	struct mnet_interface *iface = mnet_interface_table_get(table, ifindex);
	if (!iface)
		return -ENOENT;

	if (iface->backend && iface->port)
		iface->backend->port_close(iface->port);

	memset(iface, 0, sizeof(*iface));
	table->n_interfaces--;

	return 0;
}
