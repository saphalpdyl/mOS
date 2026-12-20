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
#include "mos/mnet/mnet.h"
#include "mos/mnet/srv6/seg6.h"

extern const struct mnet_interface_static_node __start_mnet_interface_static_nodes[]
	__attribute__((weak));
extern const struct mnet_interface_static_node __stop_mnet_interface_static_nodes[]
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

static void free_tables(struct mnet_fib_lko_table *lko_table, struct mnet_fib_adj_table *adj_table,
			struct mnet_interface_table *iface_table,
			struct mnet_fib_lpm_hash_table *hash_table,
			struct mnet_fib_seg6_local_table *seg6_local_table,
			struct mnet_fib_seg6_encap_table *seg6_encap_table,
			struct mnet_ping_request_table *ping_table)
{
	free(lko_table);
	free(adj_table);
	if (iface_table) {
		clear_interfaces(iface_table);
		free(iface_table);
	}
	if (hash_table) {
		mnet_fib_lpm_hash_table_free(hash_table);
		free(hash_table);
	}
	free(seg6_local_table);
	free(seg6_encap_table);
	free(ping_table);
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

int mctrl_lifecycle_init(struct mctrl_instance *instance)
{
	mctrl_dcore_counters_init(instance->dcore_counters);

	struct mnet_fib_lko_table *lko_table = alloc_table(sizeof(*lko_table));
	struct mnet_fib_adj_table *adj_table = alloc_table(sizeof(*adj_table));
	struct mnet_interface_table *iface_table = alloc_table(sizeof(*iface_table));
	struct mnet_fib_seg6_local_table *seg6_local_table = alloc_table(sizeof(*seg6_local_table));
	struct mnet_fib_seg6_encap_table *seg6_encap_table = alloc_table(sizeof(*seg6_encap_table));
	/* 64B-aligned struct; sizeof is already a multiple of 64 */
	struct mnet_fib_lpm_hash_table *hash_table =
		aligned_alloc(MLIB_CACHE_LINE_SIZE, sizeof(*hash_table));

	struct mnet_ping_request_table *ping_table = alloc_table(sizeof(*ping_table));

	int res = -ENOMEM;
	if (!lko_table || !adj_table || !iface_table || !hash_table || !seg6_local_table ||
	    !seg6_encap_table || !ping_table) {
		/* The hash table's free() needs it zeroed */
		if (hash_table)
			memset(hash_table, 0, sizeof(*hash_table));
		goto fail;
	}

	if ((res = mnet_fib_lpm_hash_table_init(hash_table)) != 0)
		goto fail;

	create_hmap_and_assign_module(instance, MNET_WM_LKO_TABLE, lko_table, MNET_FIB_LKO_MAX_N);
	create_hmap_and_assign_module(instance, MNET_WM_ADJ_TABLE, adj_table, MNET_FIB_ADJ_MAX_N);
	create_hmap_and_assign_module(instance, MNET_WM_ROUTE_TABLE, hash_table, 0);
	create_hmap_and_assign_module(instance, MNET_WM_IFACE_TABLE, iface_table, 0);
	create_hmap_and_assign_module(instance, MNET_WM_SEG6_LOCAL_TABLE, seg6_local_table,
				      MNET_FIB_SEG6_MAX_N);
	create_hmap_and_assign_module(instance, MNET_WM_SEG6_ENCAP_TABLE, seg6_encap_table,
				      MNET_FIB_SEG6_MAX_N);
	create_hmap_and_assign_module(instance, MNET_WM_PING_REQUEST_TABLE, ping_table,
				      MNET_PING_REQUEST_MAX_N);

	return 0;

fail:
	MLIB_LOG_ERR("failed to init mnet");
	free_tables(lko_table, adj_table, iface_table, hash_table, seg6_local_table,
		    seg6_encap_table, ping_table);
	return res;
}

// /*
//  * Initializes the tables; loops through the registered static nodes (punt etc.) and adds them to
//  * the table before anything else
//  */
// int mctrl_lifcycle_interface_init(struct mctrl_instance *instance)
// {
// 	for (const struct mnet_interface_static_node *reg = __start_mnet_interface_static_nodes;
// 	     reg < __stop_mnet_interface_static_nodes; reg++) {
// 		mapi_iface_set(instance->glts_store.modules)
// 	}

// 	return 0;
// }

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

int mctrl_lifecycle_deinit(struct mctrl_instance *instance)
{
	free_mod_in_map(instance, MNET_WM_LKO_TABLE);
	free_mod_in_map(instance, MNET_WM_ADJ_TABLE);
	free_mod_in_map(instance, MNET_WM_ROUTE_TABLE);
	free_mod_in_map(instance, MNET_WM_IFACE_TABLE);
	free_mod_in_map(instance, MNET_WM_SEG6_LOCAL_TABLE);
	free_mod_in_map(instance, MNET_WM_SEG6_ENCAP_TABLE);

	struct mctrl_glts_store *glts_store = &instance->glts_store;
	struct mnet_fib_lko_table *lko_table = glts_store->modules[MNET_WM_LKO_TABLE];
	struct mnet_fib_adj_table *adj_table = glts_store->modules[MNET_WM_ADJ_TABLE];
	struct mnet_fib_lpm_hash_table *route_table = glts_store->modules[MNET_WM_ROUTE_TABLE];
	struct mnet_interface_table *iface_table = glts_store->modules[MNET_WM_IFACE_TABLE];
	struct mnet_fib_seg6_local_table *seg6_local_table =
		glts_store->modules[MNET_WM_SEG6_LOCAL_TABLE];
	struct mnet_fib_seg6_encap_table *seg6_encap_table =
		glts_store->modules[MNET_WM_SEG6_ENCAP_TABLE];
	struct mnet_ping_request_table *ping_table =
		glts_store->modules[MNET_WM_PING_REQUEST_TABLE];

	free_tables(lko_table, adj_table, iface_table, route_table, seg6_local_table,
		    seg6_encap_table, ping_table);
	return 0;
}
