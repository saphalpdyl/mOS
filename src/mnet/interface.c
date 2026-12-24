/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/mnet/interface.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "mos/mlib/core/log.h"
#include "mos/mnet/ip6/ip6_neigh.h"
#include "mos/mnet/mnet.h"

extern const struct mnet_interface_backend
	__start_mnet_interface_backends[] // NOLINT(bugprone-reserved-identifier)
	__attribute__((weak));
extern const struct mnet_interface_backend
	__stop_mnet_interface_backends[] // NOLINT(bugprone-reserved-identifier)
	__attribute__((weak));

extern const struct mnet_interface_static_node __start_mnet_interface_static_nodes[]
	__attribute__((weak));
extern const struct mnet_interface_static_node __stop_mnet_interface_static_nodes[]
	__attribute__((weak));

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

	uint8_t flags = MOS_RCU_LOAD(iface->flags);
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

		if (iface->backend && iface->port) {
			// iface->backend->port_close_rx(iface->port, NULL);
		}

		memset(iface, 0, sizeof(struct mnet_interface));
	}

	memset(table->retired_ifaces, 0, sizeof(struct mnet_interface) * MNET_MAX_INTERFACES);
	table->n_retired_ifaces = 0;
}

static const struct mnet_interface_backend *find_backend(const char *name)
{
	if (!name)
		return NULL;

	for (const struct mnet_interface_backend *b = __start_mnet_interface_backends;
	     b < __stop_mnet_interface_backends; b++) {
		if (strncmp(name, b->name, sizeof(b->name)) == 0)
			return b;
	}

	return NULL;
}

static __mos_always_inline int mnet_interface_global_open_c(const struct mnet_interface_config *c,
							    struct mnet_interface_table *table,
							    uint8_t builtin)
{
	struct mnet_interface new_iface = {
		.mtu = c->mtu,
		/* Shallow; addresses stay owned by config */
		.prefixes = c->prefixes,
		.type = c->type,
		.builtin = builtin,
	};

	new_iface.n_ip6_addrs =
		mnet_interface_addrs_setup_from_config(&new_iface, c->ip6_addrs, c->n_ip6_addrs);

	memcpy(new_iface.mac, c->mac, sizeof(new_iface.mac));
	if (c->name)
		snprintf(new_iface.name, sizeof(new_iface.name), "%s", c->name);

	/* Setup ND variables */
	if (c->is_override_nd_config_default) {
		memcpy(&new_iface.nd_config, &c->nd_config,
		       sizeof(struct mnet_interface_nd_config));
	} else {
		mnet_neigh_config_default_init(&new_iface, &new_iface.nd_config, 1);
	}

	new_iface.nd_config.adv_send_advertisements = c->is_adv;

	{
		MOS_RCU_MARK_UNSAFE_OKAY();

		MOS_RCU_UNSAFE_STORE(new_iface.flags,
				     new_iface.nd_config.adv_send_advertisements == 1
					     ? MNET_INTERFACE_FLAG_ADV
					     : 0x0);
	}

	int res = mnet_interface_table_set(table, c->ifindex, &new_iface);
	if (res != 0) {
		MLIB_LOG_ERR("interface %u: can't use this ifindex: %d", c->ifindex, res);
		return res;
	}

	/* port_open gets the slot, not new_iface: backends may keep the pointer */
	struct mnet_interface *iface = mnet_interface_table_get(table, c->ifindex);
	if (iface->type != MNET_INTERFACE_TYPE_PORT)
		return 0;

	iface->backend = find_backend(c->backend);
	if (!iface->backend) {
		MLIB_LOG_ERR("interface %u: unknown backend '%s'", c->ifindex,
			     c->backend ? c->backend : "(null)");
		return -ENOENT;
	}

	res = iface->backend->global_open(iface, c->backend_args, &iface->port);
	if (res != 0) {
		MLIB_LOG_ERR("interface %u: %s global open failed: %d", c->ifindex,
			     iface->backend->name, res);
		return -1;
	}

	return 0;
}

int mnet_interface_global_open_all(void **modules, const struct mnet_interface_config *configs,
				   uint32_t n_configs)
{
	struct mnet_interface_table *table = modules[MNET_WM_IFACE_TABLE];
	MOS_ASSERT(table != NULL);

	for (const struct mnet_interface_static_node *reg = __start_mnet_interface_static_nodes;
	     reg < __stop_mnet_interface_static_nodes; reg++) {
		if (mnet_interface_global_open_c(&reg->config, table, 1) != 0) {
			break;
		}
	}

	for (uint32_t i = 0; i < n_configs; i++) {
		if (mnet_interface_global_open_c(&configs[i], table, 0) != 0) {
			break;
		}
	}

	return 0;
}