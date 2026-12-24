/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/mctrl/lifecycle.h"

#include <stdlib.h>

#include "mos/common.h"
#include "mos/mapi/mapi.h"
#include "mos/mctrl/hashmap.h"
#include "mos/mnet/control/ping.h"
#include "mos/mnet/fib/adj.h"
#include "mos/mnet/fib/lpm.h"
#include "mos/mnet/interface.h"
#include "mos/mnet/ip6/ip6_neigh.h"
#include "mos/mnet/mnet.h"
#include "mos/mnet/srv6/seg6.h"

extern const struct mctrl_lifecycle_glt_registration __start_mctrl_lifecycle_glt_reg[]
	__attribute__((weak));
extern const struct mctrl_lifecycle_glt_registration __stop_mctrl_lifecycle_glt_reg[]
	__attribute__((weak));

uint32_t mctrl_name_to_slot(struct mctrl_instance *instance, uint8_t glt_mod_id, const char *key)
{
	struct hashmap_s *map = instance->obj_map.maps[glt_mod_id];
	if (!map || key[0] == '\0')
		return 0;

	struct mctrl_object_map_entry *entry = hashmap_get(map, key, strlen(key));
	if (!entry)
		return 0;

	return (uint32_t)(entry - instance->obj_map.entries[glt_mod_id]);
}

const char *mctrl_slot_to_name(struct mctrl_instance *instance, uint8_t glt_mod_id, uint32_t slot)
{
	struct mctrl_object_map_entry *entries = instance->obj_map.entries[glt_mod_id];
	if (!entries || slot >= instance->obj_map.n_entries[glt_mod_id])
		return "";

	return entries[slot].key;
}

int mctrl_name_set(struct mctrl_instance *instance, uint8_t glt_mod_id, uint32_t slot,
		   const char *key)
{
	struct hashmap_s *map = instance->obj_map.maps[glt_mod_id];
	struct mctrl_object_map_entry *entries = instance->obj_map.entries[glt_mod_id];
	if (!map || !entries || slot == 0 || slot >= instance->obj_map.n_entries[glt_mod_id])
		return -EINVAL;

	size_t len = strlen(key);
	if (len == 0 || len >= MCTRL_NAME_SIZE)
		return -EINVAL;

	mctrl_name_clear(instance, glt_mod_id, slot);

	struct mctrl_object_map_entry *entry = &entries[slot];
	memcpy(entry->key, key, len + 1);

	if (hashmap_put(map, entry->key, (hashmap_uint32_t)len, entry) != 0) {
		entry->key[0] = '\0';
		return -ENOMEM;
	}

	return 0;
}

void mctrl_name_clear(struct mctrl_instance *instance, uint8_t glt_mod_id, uint32_t slot)
{
	struct hashmap_s *map = instance->obj_map.maps[glt_mod_id];
	struct mctrl_object_map_entry *entries = instance->obj_map.entries[glt_mod_id];
	if (!map || !entries || slot >= instance->obj_map.n_entries[glt_mod_id])
		return;

	struct mctrl_object_map_entry *entry = &entries[slot];
	if (entry->key[0] == '\0')
		return;

	hashmap_remove(map, entry->key, (hashmap_uint32_t)strlen(entry->key));
	memset(entry, 0, sizeof(*entry));
}

void clear_interfaces(struct mnet_interface_table *table)
{
	for (uint32_t ifindex = 0; ifindex < MNET_MAX_INTERFACES; ifindex++)
		mnet_interface_table_clear(table, ifindex);
}

/* Zeroed and cache-line aligned; calloc only guarantees 16 B alignment */
static void *alloc_table(size_t size)
{
	size = (size + MLIB_CACHE_LINE_SIZE - 1) & ~((size_t)MLIB_CACHE_LINE_SIZE - 1);
	void *table = aligned_alloc(MLIB_CACHE_LINE_SIZE, size);
	if (table)
		memset(table, 0, size);
	return table;
}

/* n_entries: 0 for tables without names */
static void create_hmap_and_assign_module(struct mctrl_instance *instance, uint32_t mod_id,
					  void *mod_obj, uint32_t n_entries)
{
	/* The table is kept even without a map, so deinit still frees it */
	instance->glts_store.modules[mod_id] = mod_obj;

	struct hashmap_s *hmap = malloc(sizeof(struct hashmap_s));
	if (!hmap || hashmap_create(64, hmap) != 0) {
		MLIB_LOG_ERR("mctrl: couldn't init hashmap for module %d", mod_id);
		free(hmap);
		return;
	}

	if (n_entries > 0) {
		struct mctrl_object_map_entry *entries = calloc(n_entries, sizeof(*entries));
		if (!entries) {
			MLIB_LOG_ERR("mctrl: couldn't allocate names for module %d", mod_id);
			hashmap_destroy(hmap);
			free(hmap);
			return;
		}
		instance->obj_map.entries[mod_id] = entries;
		instance->obj_map.n_entries[mod_id] = n_entries;
	}

	instance->obj_map.maps[mod_id] = hmap;
}

void mctrl_dcore_counters_init(struct mlib_worker_counters *counters)
{
	MOS_RCU_MARK_UNSAFE_OKAY();

	for (int i = 0; i < MCTRL_DCORE_MAX; i++) {
		/* Set all dcore counters to offline */
		MOS_RCU_UNSAFE_STORE(counters[i].offline, 1);
	}
}

static void free_mod_in_map(struct mctrl_instance *instance, uint32_t mod_id)
{
	struct hashmap_s *hmap = instance->obj_map.maps[mod_id];
	if (!hmap)
		return;

	hashmap_destroy(hmap);
	free(hmap);
	instance->obj_map.maps[mod_id] = NULL;

	free(instance->obj_map.entries[mod_id]);
	instance->obj_map.entries[mod_id] = NULL;
	instance->obj_map.n_entries[mod_id] = 0;
}

int mctrl_lifecycle_routes_install_reserved(struct mctrl_instance *instance)
{
	int res;

	/* Reserved LOCAL LKO */
	struct mnet_fib_lko_config_static res_local_lko = {
		.next_type = MNET_FIB_LKO_LOCAL,
		.index = 0,
	};
	if ((res = mapi_lko_replace_reserved(instance->glts_store.modules, MNET_FIB_LKO_RES_LOCAL,
					     &res_local_lko)) != 0) {
		return res;
	}

	struct mnet_fib_route_config_static all_routers_mcast = {
		.lko_index = MNET_FIB_LKO_RES_LOCAL,
		.fib_index = 0, /* Default FIB */
		.prefix_length = 128,
		.ip6 = {0xff, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
			0x00, 0x00, 0x00, 0x02},
	};
	struct mnet_fib_route_config_static all_node_mcast = {
		.lko_index = MNET_FIB_LKO_RES_LOCAL,
		.fib_index = 0, /* Default FIB */
		.prefix_length = 128,
		.ip6 = {0xff, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
			0x00, 0x00, 0x00, 0x01},
	};

	struct mnet_fib_route_config_static hardcoded_link_local_eth1 = {
		.lko_index = MNET_FIB_LKO_RES_LOCAL,
		.fib_index = 0,
		.prefix_length = 128,
		.ip6 = {0xff, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
			0xff, 0x00, 0x00, 0x02},
	};

	mctrl_name_set(instance, MNET_WM_LKO_TABLE, MNET_FIB_LKO_RES_LOCAL, "sys-local");

	if ((res = mapi_route_add_reserved(instance->glts_store.modules, &all_node_mcast)) != 0) {
		return res;
	}
	if ((res = mapi_route_add_reserved(instance->glts_store.modules, &all_routers_mcast)) !=
	    0) {
		return res;
	}
	if ((res = mapi_route_add_reserved(instance->glts_store.modules,
					   &hardcoded_link_local_eth1)) != 0) {
		return res;
	}

	return 0;
}

int mctrl_lifecycle_init(struct mctrl_instance *instance)
{
	mctrl_dcore_counters_init(instance->dcore_counters);

	/* Initialize event loop modules */
	mctrl_el_modules_init(&instance->master_loop);

	uint16_t i = 0;
	for (i = 0; i < MNET_WM_MAX_N; i++) {
		for (const struct mctrl_lifecycle_glt_registration *reg =
			     __start_mctrl_lifecycle_glt_reg;
		     reg < __stop_mctrl_lifecycle_glt_reg; reg++) {
			if (reg->glt_number != i)
				continue;

			void *this_table;
			if (reg->flags & MCTRL_LIFECYCLE_GLT_REG_FLAG_SPECIAL_INIT) {
				this_table = reg->init_func(instance, reg);
			} else {
				this_table = alloc_table(reg->entry_size);
			}

			if (!this_table)
				goto fail;

			instance->glts_store.modules[i] = this_table;
		}
	}

	for (uint16_t k = 0; k < MNET_WM_MAX_N; k++) {
		for (const struct mctrl_lifecycle_glt_registration *reg =
			     __start_mctrl_lifecycle_glt_reg;
		     reg < __stop_mctrl_lifecycle_glt_reg; reg++) {
			if (reg->glt_number != k)
				continue;

			create_hmap_and_assign_module(instance, k, instance->glts_store.modules[k],
						      reg->n_entries_max);
		}
	}

	return 0;

fail:
	MLIB_LOG_ERR("failed to init mnet");

	for (uint16_t k = 0; k < i; k++) {
		for (const struct mctrl_lifecycle_glt_registration *reg =
			     __start_mctrl_lifecycle_glt_reg;
		     reg < __stop_mctrl_lifecycle_glt_reg; reg++) {
			if (reg->glt_number != k)
				continue;

			if (reg->flags & MCTRL_LIFECYCLE_GLT_REG_FLAG_SPECIAL_DEINIT) {
				reg->deinit_func(instance, instance->glts_store.modules[k]);
			} else {
				free(instance->glts_store.modules[k]);
			}
		}

		free_mod_in_map(instance, k);
	}

	return -1;
}

int mctrl_lifecycle_deinit(struct mctrl_instance *instance)
{
	for (int i = MNET_WM_MAX_N - 1; i >= 0; i--) {
		for (const struct mctrl_lifecycle_glt_registration *reg =
			     __start_mctrl_lifecycle_glt_reg;
		     reg < __stop_mctrl_lifecycle_glt_reg; reg++) {
			if (reg->glt_number != (const uint16_t)i)
				continue;

			if (reg->flags & MCTRL_LIFECYCLE_GLT_REG_FLAG_SPECIAL_DEINIT) {
				reg->deinit_func(instance, instance->glts_store.modules[i]);
			} else {
				free(instance->glts_store.modules[i]);
			}
		}
		free_mod_in_map(instance, i);
	}

	return 0;
}

MCTRL_REGISTER_GLT(mnet_fib_lko_table) = {
	.glt_number = MNET_WM_LKO_TABLE,
	.flags = 0x0,
	.entry_size = sizeof(struct mnet_fib_lko_table),
	.n_entries_max = MNET_FIB_LKO_MAX_N,
};

MCTRL_REGISTER_GLT(mnet_fib_adj_table) = {
	.glt_number = MNET_WM_ADJ_TABLE,
	.flags = 0x0,
	.entry_size = sizeof(struct mnet_fib_adj_table),
	.n_entries_max = MNET_FIB_ADJ_MAX_N,
};

static void *route_table_init(struct mctrl_instance *instance,
			      const struct mctrl_lifecycle_glt_registration *glt_reg)
{
	(void)instance;

	struct mnet_fib_lpm_hash_table *hash_table =
		aligned_alloc(MLIB_CACHE_LINE_SIZE, glt_reg->entry_size);
	if (!hash_table)
		return NULL;

	if (mnet_fib_lpm_hash_table_init(hash_table) != 0) {
		mnet_fib_lpm_hash_table_free(hash_table);
		free(hash_table);
		return NULL;
	}

	return hash_table;
}

static void route_table_deinit(struct mctrl_instance *instance, void *glt)
{
	(void)instance;

	if (glt) {
		mnet_fib_lpm_hash_table_free(glt);
		free(glt);
	}
}

MCTRL_REGISTER_GLT(mnet_fib_lpm_hash_table) = {
	.glt_number = MNET_WM_ROUTE_TABLE,
	.flags = MCTRL_LIFECYCLE_GLT_REG_FLAG_SPECIAL_INIT |
		 MCTRL_LIFECYCLE_GLT_REG_FLAG_SPECIAL_DEINIT,
	.init_func = route_table_init,
	.deinit_func = route_table_deinit,
	.entry_size = sizeof(struct mnet_fib_lpm_hash_table),
	.n_entries_max = 0,
};

static void iface_table_deinit(struct mctrl_instance *instance, void *glt)
{
	(void)instance;

	if (glt) {
		clear_interfaces(glt);
		free(glt);
	}
}

MCTRL_REGISTER_GLT(mnet_interface_table) = {
	.glt_number = MNET_WM_IFACE_TABLE,
	.flags = MCTRL_LIFECYCLE_GLT_REG_FLAG_SPECIAL_DEINIT,
	.deinit_func = iface_table_deinit,
	.entry_size = sizeof(struct mnet_interface_table),
	.n_entries_max = 0,
};

MCTRL_REGISTER_GLT(mnet_fib_seg6_local_table) = {
	.glt_number = MNET_WM_SEG6_LOCAL_TABLE,
	.flags = 0x0,
	.entry_size = sizeof(struct mnet_fib_seg6_local_table),
	.n_entries_max = MNET_FIB_SEG6_MAX_N,
};

MCTRL_REGISTER_GLT(mnet_fib_seg6_encap_table) = {
	.glt_number = MNET_WM_SEG6_ENCAP_TABLE,
	.flags = 0x0,
	.entry_size = sizeof(struct mnet_fib_seg6_encap_table),
	.n_entries_max = MNET_FIB_SEG6_MAX_N,
};

MCTRL_REGISTER_GLT(mnet_ping_request_table) = {
	.glt_number = MNET_WM_PING_REQUEST_TABLE,
	.flags = 0x0,
	.entry_size = sizeof(struct mnet_ping_request_table),
	.n_entries_max = MNET_PING_REQUEST_MAX_N,
};

MCTRL_REGISTER_GLT(mnet_neigh_cache_table) = {
	.glt_number = MNET_WM_NEIGH_CACHE_TABLE,
	.flags = 0x0,
	.entry_size = sizeof(struct mnet_neigh_cache_table),
	.n_entries_max = MNET_NEIGH_CACHE_MAX_N,
};