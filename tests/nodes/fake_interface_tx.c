/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

/*
 * io_tests only (no mnet): a single "interface-tx" node that sends straight to the pcap
 * backend, opened from config.pcap_tx.
 */

#define _GNU_SOURCE

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mos/config.h"
#include "mos/lib/core/log.h"
#include "mos/lib/graph/frame.h"
#include "mos/lib/graph/node.h"
#include "mos/lib/graph/worker.h"
#include "mos/net/interface.h"

extern const struct mnet_interface_backend
	__start_mnet_interface_backends[] // NOLINT(bugprone-reserved-identifier)
	__attribute__((weak));
extern const struct mnet_interface_backend
	__stop_mnet_interface_backends[] // NOLINT(bugprone-reserved-identifier)
	__attribute__((weak));

struct fake_tx_data {
	const struct mnet_interface_backend *backend;
	void *port;
};

static const struct mnet_interface_backend *find_pcap_backend(void)
{
	for (const struct mnet_interface_backend *b = __start_mnet_interface_backends;
	     b < __stop_mnet_interface_backends; b++) {
		if (strcmp(b->name, "pcap") == 0)
			return b;
	}
	return NULL;
}

static uint32_t process_frame(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle,
			      mlib_frame_handle_t frame_handle)
{
	struct fake_tx_data *d = mlib_get_rte(this_node_rte_handle)->data;
	struct mlib_frame *frame = mlib_get_frame(frame_handle);

	return d->backend->tx(d->port, worker->pool, frame->bufs, frame->count);
}

static int init(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle)
{
	const struct mos_config *config = worker->config;
	if (!config || !config->pcap_tx.pcap_file_path)
		return -EINVAL;

	struct fake_tx_data *d = calloc(1, sizeof(*d));
	if (!d)
		return -ENOMEM;

	d->backend = find_pcap_backend();
	if (!d->backend) {
		free(d);
		return -ENOENT;
	}

	char *args;
	if (asprintf(&args, "tx=%s", config->pcap_tx.pcap_file_path) < 0) {
		free(d);
		return -ENOMEM;
	}

	int res = d->backend->port_open(NULL, args, &d->port);
	free(args);
	if (res != 0) {
		free(d);
		return res;
	}

	mlib_get_rte(this_node_rte_handle)->data = d;
	return 0;
}

static int deinit(struct mlib_worker *worker, mlib_rte_handle_t this_node_rte_handle)
{
	(void)worker;
	struct mlib_rte *rte = mlib_get_rte(this_node_rte_handle);
	struct fake_tx_data *d = rte->data;
	if (!d)
		return 0;

	int res = d->backend->port_close(d->port);
	free(d);
	rte->data = NULL;
	return res;
}

MLIB_NODE_REGISTER(fake_interface_tx) = {
	.name = "interface-tx",
	.init = init,
	.deinit = deinit,
	.process_frame = process_frame,
	.type = MLIB_NODE_TYPE_INTERNAL,
};
