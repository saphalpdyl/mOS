/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/mctrl/nd.h"

#include <arpa/inet.h>
#include <stdio.h>

#include "mos/common.h"
#include "mos/mctrl/event_loop.h"
#include "mos/mctrl/lifecycle.h"
#include "mos/mnet/control/punt.h"
#include "mos/mnet/control/punt_device.h"
#include "mos/mnet/interface.h"
#include "mos/mnet/ip6/ip6_neigh.h"
#include "mos/mnet/mnet.h"

/* Used by the buffer calls */
struct mctrl_buffer_ctx {
	struct mlib_pool *pool;
	struct mlib_worker *worker;
	struct mlib_ring *ring;
};

typedef struct mlib_buffer *(*mctrl_evt_handler_get_free_buffer_t)(struct mctrl_buffer_ctx *ctx);
typedef void (*mctrl_evt_handler_send_buffer_t)(struct mctrl_buffer_ctx *ctx);

struct mctrl_unsol_ra_context {
	struct mnet_interface *iface;
	mctrl_evt_handler_send_buffer_t send_buffer;
	mctrl_evt_handler_get_free_buffer_t get_free_buffer;

	uint32_t n_sent;

	struct mctrl_buffer_ctx buffer_ctx;
};

static struct mctrl_unsol_ra_context unsol_ra_ctx[MNET_MAX_INTERFACES];
static struct mctrl_event unsol_ra_evts[MNET_MAX_INTERFACES];

struct mctrl_probe_ns_context {
	struct mnet_interface *iface;
	mctrl_evt_handler_send_buffer_t send_buffer;
	mctrl_evt_handler_get_free_buffer_t get_free_buffer;

	uint32_t n_tried;

	struct mnet_neigh_cache_entry *nh_entry;
	struct mnet_neigh_cache_table *nh_table;
	uint32_t nh_entry_slot;

	struct mctrl_buffer_ctx buffer_ctx;
};

static struct mctrl_probe_ns_context probe_ns_ctx[MNET_NEIGH_CACHE_MAX_N];
static struct mctrl_event probe_ns_evts[MNET_NEIGH_CACHE_MAX_N];

/* ############################# */

struct mlib_buffer *mctrl_get_buffer(struct mctrl_buffer_ctx *ctx)
{
	struct mlib_ring_desc desc;
	if (mnet_punt_dev_rx_one(ctx->ring, &desc) != 1) {
		MLIB_LOG_INFO("punt_poll: could not fetch one rx "
			      "slot from rx_ring ");
		return NULL;
	}

	return mlib_pool_get_buffer(ctx->pool, desc.buf_idx);
}

void mctrl_send_buffer(struct mctrl_buffer_ctx *ctx)
{
	if (mnet_punt_dev_tx(ctx->ring, 1) != 0) {
		MLIB_LOG_ERR("nd: failed to ack buffer back");
	}
}

static void handle_unsol_ra(struct mctrl_event_loop *el, struct mctrl_event *evt)
{
	MOS_ASSERT(evt->args != NULL);
	int res;

	struct mctrl_unsol_ra_context *ctx = evt->args;
	uint64_t after_ms = 0;

	struct mlib_buffer *buffer = ctx->get_free_buffer(&ctx->buffer_ctx);
	if (buffer) {
		mnet_ip6_t *ll_addr = mnet_interface_link_local_addr_get(ctx->iface, 0);
		if (!ll_addr)
			goto resche;

		mnet_neigh_create_ra_pkt(buffer, ll_addr, ctx->iface->ifindex, &ctx->iface->mac);

		ctx->send_buffer(&ctx->buffer_ctx);
		ctx->n_sent++;
	}

	uint64_t min_ms = (uint64_t)ctx->iface->nd_config.min_rtr_adv_interval_s * 1000;
	uint64_t max_ms = (uint64_t)ctx->iface->nd_config.max_rtr_adv_interval_s * 1000;

	after_ms = min_ms + (uint64_t)rand() % (max_ms - min_ms + 1);

	/* First few RAs use a shorter interval, @RFC 4861 Sec. 6.2.4 */
	if (ctx->n_sent <= MNET_NEIGH_CONST_MAX_INITIAL_RTR_ADVERTISEMENTS &&
	    after_ms > MNET_NEIGH_CONST_MAX_INITIAL_RTR_ADVERT_INTERVAL_MS) {
		after_ms = MNET_NEIGH_CONST_MAX_INITIAL_RTR_ADVERT_INTERVAL_MS;
	}

resche:
	if ((res = mctrl_el_schedule_event_timed(el, evt, MOS_TIME_NOW_AFTER_MS(after_ms), 1)) !=
	    0) {
		MLIB_LOG_ERR("nd: failed to enqueue timer-based unsol_ra event: err=%d", res);
	}
}

static int mctrl_el_module_init(struct mctrl_instance *inst, struct mctrl_event_loop *master_loop)
{
	/* We're assuming that each interface is an advertising interface per @RFC 4861 Sec. 6.2.4
	 */

	/* This assumes that initialization happens before dcores are running */
	MOS_RCU_MARK_UNSAFE_OKAY();

	struct mnet_interface_table *iface_table = inst->glts_store.modules[MNET_WM_IFACE_TABLE];
	MOS_ASSERT(iface_table != NULL);

	struct mnet_interface *punt_iface =
		mnet_interface_table_get(iface_table, MNET_INTERFACE_RES_PUNT);
	MOS_ASSERT(punt_iface != NULL);

	struct mnet_punt_data *data = punt_iface->port;
	MOS_ASSERT(data != NULL);

	for (uint32_t i = 0; i < MNET_MAX_INTERFACES; i++) {
		struct mnet_interface *iface = mnet_interface_table_get(iface_table, i);
		if (iface == NULL || !(MOS_RCU_UNSAFE_LOAD(iface->flags) & MNET_INTERFACE_FLAG_ADV))
			continue; /* Skips null or non-advertising interfaces */

		///* We assume that all D-cores have access to all the interfaces */
		///* Choose the first worker for now */

		struct mlib_worker *worker = inst->workers[inst->master_dcore_id];
		struct mctrl_buffer_ctx buffer_ctx = {
			.worker = worker,
			.pool = worker->pool,
			.ring = &data->rx_rings[worker->worker_id],
		};

		unsol_ra_ctx[i] = (struct mctrl_unsol_ra_context){
			.iface = iface,
			.buffer_ctx = buffer_ctx,
			.get_free_buffer = (mctrl_evt_handler_get_free_buffer_t)mctrl_get_buffer,
			.send_buffer = (mctrl_evt_handler_send_buffer_t)mctrl_send_buffer,
			.n_sent = 0,
		};

		struct mctrl_event evt = {
			.fptr = handle_unsol_ra,
			.args = &unsol_ra_ctx[i],
		};
		snprintf(evt.name, sizeof(evt.name), "UnSol. RA %s", iface->name);
		unsol_ra_evts[i] = evt;

		// Unsolicited Router advertisement
		mctrl_el_schedule_event_timed(master_loop, &unsol_ra_evts[i], MOS_TIME_NOW_NS(), 1);
	}

	return 0;
}

MCTRL_EVENT_LOOP_MODULE_REGISTER(ip6_unsol_RA) = {
	.module_name = "IPv6 Unsolicited ND timers",
	.init_fptr = mctrl_el_module_init,
};

static void handle_probe_ns(struct mctrl_event_loop *el, struct mctrl_event *evt)
{
	MOS_ASSERT(evt->args != NULL);
	int res;

	struct mctrl_probe_ns_context *ctx = evt->args;

	struct mlib_buffer *buffer = ctx->get_free_buffer(&ctx->buffer_ctx);
	if (buffer) {
		struct mnet_neigh_cache_entry *entry =
			mnet_neigh_cache_table_get(ctx->nh_table, ctx->nh_entry_slot);

		if (!entry) {
			MLIB_LOG_ERR("nd: NS probe cache entry is missing..");
			return;
		}

		if (ctx->n_tried >= MNET_NEIGH_CONST_MAX_UNICAST_SOLICIT) {
			if ((res = mnet_neigh_cache_table_clear(ctx->nh_table,
								ctx->nh_entry_slot)) != 0) {
				MLIB_LOG_ERR("nd: failed to remove cache entry: err=%d", res);
				return;
			}

			MLIB_LOG_INFO(
				"nd: removed cached entry slot=%d after failing %d NS attempts",
				ctx->nh_entry_slot, ctx->n_tried);
			return;
		}

		entry->state = MNET_NEIGH_CACHE_STATE_PROBE;

		mnet_ip6_t *ll_src_addr = mnet_interface_link_local_addr_get(ctx->iface, 0);
		if (!ll_src_addr)
			/* Try until we have a link-local addr */
			goto resche;

		mnet_neigh_create_ns_probe_pkt(buffer, ll_src_addr, &ctx->iface->mac,
					       ctx->nh_entry);

		ctx->send_buffer(&ctx->buffer_ctx);
		ctx->n_tried++;
	}

resche:
	if ((res = mctrl_el_schedule_event_timed(
		     el, evt, MOS_TIME_NOW_AFTER_MS(MNET_NEIGH_CONST_RETRANS_TIMER_MS), 1)) != 0) {
		MLIB_LOG_ERR("nd: failed to enqueue probe NS: err=%d", res);
	}
}

int mctrl_neigh_start_probe_timer(struct mctrl_instance *instance,
				  struct mnet_neigh_cache_entry *nh_entry, uint32_t entry_idx,
				  uint32_t after_ms)
{
	struct mlib_worker *worker = instance->workers[instance->master_dcore_id];
	struct mnet_interface_table *iface_table =
		instance->glts_store.modules[MNET_WM_IFACE_TABLE];
	MOS_ASSERT(iface_table != NULL);

	struct mnet_neigh_cache_table *nh_table =
		instance->glts_store.modules[MNET_WM_NEIGH_CACHE_TABLE];
	MOS_ASSERT(nh_table != NULL);

	struct mnet_interface *punt_iface =
		mnet_interface_table_get(iface_table, MNET_INTERFACE_RES_PUNT);
	MOS_ASSERT(punt_iface != NULL);

	struct mnet_punt_data *data = punt_iface->port;
	MOS_ASSERT(data != NULL);

	struct mnet_interface *iface = mnet_interface_table_get(iface_table, nh_entry->ifindex);
	if (!iface) {
		return -ENONET;
	}

	struct mctrl_buffer_ctx buffer_ctx = {
		.worker = worker,
		.pool = worker->pool,
		.ring = &data->rx_rings[worker->worker_id],
	};

	struct mctrl_probe_ns_context ctx = {
		.buffer_ctx = buffer_ctx,
		.get_free_buffer = (mctrl_evt_handler_get_free_buffer_t)mctrl_get_buffer,
		.send_buffer = (mctrl_evt_handler_send_buffer_t)mctrl_send_buffer,
		.iface = iface,
		.nh_entry = nh_entry,
		.n_tried = 0,
		.nh_table = nh_table,
		.nh_entry_slot = entry_idx,
	};

	probe_ns_ctx[entry_idx] = ctx;
	probe_ns_evts[entry_idx].args = &probe_ns_ctx[entry_idx];
	probe_ns_evts[entry_idx].fptr = handle_probe_ns;

	char addr_str[INET6_ADDRSTRLEN];
	inet_ntop(AF_INET6, nh_entry->neigh_addr, addr_str, sizeof(addr_str));
	snprintf(probe_ns_evts[entry_idx].name, sizeof(probe_ns_evts[entry_idx].name), "NUD %s",
		 addr_str);

	int err;
	if ((err = mctrl_el_schedule_event_timed(&instance->master_loop, &probe_ns_evts[entry_idx],
						 MOS_TIME_NOW_AFTER_MS(after_ms), 1)) != 0) {
		MLIB_LOG_ERR("nd: failed to schedule probe NS: err=%d", err);
		return err;
	}

	return 0;
}
int mctrl_neigh_stop_probe_timer(struct mctrl_instance *instance, uint32_t entry_idx)
{
	int err;
	struct mnet_neigh_cache_table *nh_table =
		instance->glts_store.modules[MNET_WM_NEIGH_CACHE_TABLE];
	MOS_ASSERT(nh_table != NULL);

	if ((err = mctrl_el_cancel_event(&instance->master_loop, &probe_ns_evts[entry_idx])) != 0) {
		MLIB_LOG_ERR("nd: failed to cancel probe NS timers: err=%d", err);
		return -1;
	}

	memset(&probe_ns_evts[entry_idx], 0, sizeof(struct mctrl_event));
	return 0;
}
