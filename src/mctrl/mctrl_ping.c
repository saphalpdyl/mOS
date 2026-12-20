/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/mctrl/mctrl.h"

#include <errno.h>
#include <pb_decode.h>
#include <pb_encode.h>
#include <stdio.h>
#include <string.h>

#include "mos/common.h"
#include "mos/mapi/mapi.h"
#include "mos/mlib/core/log.h"
#include "mos/mlib/graph/worker.h"
#include "mos/mnet/control/ping.h"
#include "mos/mnet/control/punt.h"
#include "mos/mnet/control/punt_device.h"
#include "mos/mnet/endian.h"
#include "mos/mnet/ethernet/ethernet.h"
#include "mos/mnet/fib/adj.h"
#include "mos/mnet/fib/hash.h"
#include "mos/mnet/fib/lko.h"
#include "mos/mnet/fib/lpm.h"
#include "mos/mnet/interface.h"
#include "mos/mnet/ip6/icmp6.h"
#include "mos/mnet/ip6/ip6.h"
#include "mos/mnet/ip6/ip6_hdr.h"
#include "mos/mnet/mnet.h"
#include "mos/mnet/srv6/seg6.h"

#include "mos.pb.h"

/* No source in the request: the first global address of the first port */
static int ping_default_sa(struct mnet_interface_table *table, mnet_ip6_t out)
{
	for (uint32_t ifindex = 0; ifindex < MNET_MAX_INTERFACES; ifindex++) {
		struct mnet_interface *iface = mnet_interface_table_get(table, ifindex);
		if (!iface || iface->type != MNET_INTERFACE_TYPE_PORT || iface->builtin)
			continue;

		mnet_ip6_t *addr = mnet_interface_global_addr_get(iface, 0);
		if (addr) {
			memcpy(out, addr, sizeof(mnet_ip6_t));
			return 0;
		}
	}

	return -EADDRNOTAVAIL;
}

/* Injects one Echo Request to p->da through worker 0's punt inject (rx) ring */
int ping_route(struct mctrl_instance *instance, const mos_ping_session_request *p, mos_reply *rep)
{
	rep->which_result = mos_reply_ping_result_tag;

	struct mnet_interface_table *iface_table =
		instance->glts_store.modules[MNET_WM_IFACE_TABLE];
	MOS_ASSERT(iface_table != NULL);

	struct mnet_ping_request_table *ping_request_table =
		instance->glts_store.modules[MNET_WM_PING_REQUEST_TABLE];

	/* punt is the static interface at the last ifindex (punt.c) */
	struct mnet_interface *iface =
		mnet_interface_table_get(iface_table, MNET_INTERFACE_RES_PUNT);
	MOS_ASSERT(iface != NULL);

	mnet_ip6_t sa;
	if (memcmp(p->sa, MNET_IP6_UNSPECIFIED_ADDR, sizeof(sa)) != 0) {
		memcpy(sa, p->sa, sizeof(sa));
	} else {
		if (ping_default_sa(iface_table, sa) != 0) {
			return -EADDRNOTAVAIL;
		}
	}

	/* rx_rings[w] is posted by worker_id w, with buffers from that worker's pool */
	struct mlib_worker *worker = NULL;
	for (uint32_t cpu = 0; cpu < MCTRL_DCORE_MAX; cpu++) {
		if (instance->workers[cpu] && instance->workers[cpu]->worker_id == 0) {
			worker = instance->workers[cpu];
			break;
		}
	}
	if (!worker)
		return -ENODEV;

	struct mnet_punt_data *data = iface->port;
	struct mlib_ring *ring = &data->rx_rings[worker->worker_id];

	/* mnet_punt_dev_rx fetches up to 256; only the first is used, the rest stay posted */
	struct mlib_ring_desc descs[256];
	if (mnet_punt_dev_rx(ring, descs) < 1) {
		MLIB_LOG_ERR("mctrl: no posted buffer to write the echo request into");
		return -ENOBUFS;
	}

	struct mlib_buffer *buf = mlib_pool_get_buffer(worker->pool, descs[0].buf_idx);
	mnet_ip6_t da;
	memcpy(da, p->da, sizeof(da));

	int res;

	uint16_t identifier;

	if (p->previous_session < 0) { /* New Session */
		/* Create the ping session entry */
		struct mnet_ping_request_entry ping_req_entry = {0};
		ping_req_entry.started_at = MOS_TIME_NOW_NS();

		uint32_t found_slot;
		if ((res = mnet_ping_request_table_append(ping_request_table, ping_req_entry,
							  &found_slot)) != 0) {
			rep->err = res;
			return res;
		}

		struct mnet_ping_request_entry *added_entry =
			mnet_ping_request_table_get(ping_request_table, found_slot);
		MOS_ASSERT(added_entry != NULL);

		/* Store identifier in session table */
		added_entry->identifier = found_slot;
		/* Send back the session ID to caller */
		rep->result.ping_result.id = found_slot;

		identifier = found_slot;
	} else { /* Reusing old session */
		struct mnet_ping_request_entry *ping_req_entry =
			mnet_ping_request_table_get(ping_request_table, p->previous_session);

		if (!ping_req_entry) {
			rep->err = -EINVAL;
			return -EINVAL;
		}

		/* Don't send another ping without collecting the results first */
		/* Poll sets ready_for_next = 1 when it returns successfully */
		if (ping_req_entry->ready_for_next == 0) {
			rep->err = -EBUSY;
			return -EBUSY;
		}

		ping_req_entry->identifier = (uint16_t)p->previous_session;
		ping_req_entry->ready_for_next = 0;
		ping_req_entry->done = 0;
		ping_req_entry->rtt_ns = 0;
		rep->result.ping_result.id = (uint16_t)p->previous_session;

		identifier = p->previous_session;
	}

	mnet_create_icmp6_echo_packet(buf, &da, 0, identifier);

	struct mnet_ip6_header *ip6_hdr = mlib_buffer_get_data(buf);
	memcpy(ip6_hdr->sa, sa, sizeof(mnet_ip6_t));

	/* Publishes the buffer back to the dcore; 0 on success */
	if (mnet_punt_dev_tx(ring, 1) != 0) {
		/* It's okay not to remove the ping sessions; the control plane usually retries or
		 * the session expires */
		MLIB_LOG_ERR("mctrl: couldn't ack the fetched buffer");
		return -EIO;
	}

	return 0;
}

int ping_poll(struct mctrl_instance *instance, const mos_ping_poll_request *p, mos_reply *rep)
{
	rep->which_result = mos_reply_ping_poll_reply_tag;
	rep->result.ping_poll_reply.identifier = p->identifier;

	struct mnet_ping_request_table *ping_request_table =
		instance->glts_store.modules[MNET_WM_PING_REQUEST_TABLE];
	MOS_ASSERT(ping_request_table != NULL);

	/* Session identifier is the table index itself */
	struct mnet_ping_request_entry *entry =
		mnet_ping_request_table_get(ping_request_table, p->identifier);

	if (!entry) {
		rep->err = -EINVAL;
		return -EINVAL;
	}

	rep->result.ping_poll_reply.done = entry->done;
	rep->result.ping_poll_reply.rtt_ns = entry->rtt_ns;

	entry->done = 0;
	entry->ready_for_next = 1;
	entry->rtt_ns = 0;
	return 0;
}
