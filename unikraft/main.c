/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */
/* Empty tables; mapi fills them in PRE_PASS */

#include <stdlib.h>
#include <time.h>

#include "mos/mapi/mapi.h"
#include "mos/mctrl/lifecycle.h"
#include "mos/mctrl/net_stack.h"
#include "mos/mlib/core/buffer_pool.h"
#include "mos/mlib/core/log.h"
#include "mos/mnet/mnet.h"

#include "moxy.h"
#include "uk_moxy.h"
#include "unistd.h"
#include "uktest/scenarios.h"

#define MCTRL_CONTROL_DEV_ID 0x2

struct mctrl_instance instance;

extern uint64_t mos_bench_null_tx_pkts;
extern uint64_t mos_bench_drop_pkts;

int main(void)
{
	int res = 0;
	if ((res = mctrl_lifecycle_init(&instance)) < 0) {
		MLIB_LOG_ERR("mctrl failed to initialize global tables: err = %d", res);
		return res;
	}

	/* The entirety of the system lives on a loop here*/
	if ((res = mctrl_net_init(MCTRL_CONTROL_DEV_ID)) < 0) {
		MLIB_LOG_ERR("mctrl: failed to initialize control device: err=%d", res);
		goto cleanup;
	}

	if ((res = mctrl_net_setup_listener(&instance)) < 0) {
		MLIB_LOG_ERR("mctrl: failed to setup TCP listener: err=%d", res);
		goto cleanup;
	}

	if (moxy_get_pci_device_count() <= 0) {
		MLIB_LOG_ERR("mctrl: driver could find the network card");
		goto cleanup;
	}

	struct mlib_pool buf_pool = {0};
	mlib_pool_init(&buf_pool, MLIB_POOL_N);

	/* MOCK: one-time test data, remove */
	struct mlib_interface_config mock_ifaces[] = {
		{
			.type = MNET_INTERFACE_TYPE_PORT,
			.mtu = 0,
			.mac = {0x02, 0x0, 0x0, 0x0, 0x0, 0x02},
			.backend = "moxy",
			.backend_args = "dev=0,n_rx_q=1,n_tx_q=1",
			.name = "moxy0",
			.ifindex = 0,
		},
		{
			.type = MNET_INTERFACE_TYPE_PORT,
			.mtu = 0,
			.mac = {0x02, 0x0, 0x0, 0x0, 0x0, 0x03},
			.backend = "null",
			.backend_args = "",
			.name = "null0",
			.ifindex = 1,
		},
	};
	for (uint32_t i = 0; i < 2; i++) {
		if ((res = mapi_iface_set(instance.glts_store.modules, &buf_pool,
					  &mock_ifaces[i])) < 0)
			MLIB_LOG_ERR("mock: iface %u failed: err=%d", i, res);
	}

	/* 260K routes from tests/data/bench/fib/routes.txt; all adjs go out ifindex 1 (null) */
	static struct mos_config fib_cfg;
	mos_config_init(&fib_cfg);
	if ((res = mos_uktest_config(&fib_cfg, "fib")) < 0) {
		MLIB_LOG_ERR("mock: fib config failed: err=%d", res);
		goto cleanup;
	}
	fib_cfg.n_interfaces = 0;
	/* END MOCK */

	instance.n_workers = 1;
	instance.workers = calloc(instance.n_workers, sizeof(struct mlib_worker));
	if (!instance.workers) {
		MLIB_LOG_ERR("mctrl: could not allocate workers");
		goto cleanup;
	}

	if ((res = mlib_worker_init(&instance.workers[0], &buf_pool, &fib_cfg,
				    instance.glts_store.modules)) < 0) {
		MLIB_LOG_ERR("mctrl: worker init failed: err=%d", res);
		goto cleanup;
	}

	/* BENCH: card counters once a second, remove */
	struct moxy_dev stat_dev;
	moxy_get_pci_device(0, &stat_dev);
	moxy_read(&stat_dev, MOXY_GPRC);
	moxy_read(&stat_dev, MOXY_RXMPC);
	moxy_read(&stat_dev, MOXY_QPRC(0));
	struct timespec last, now;
	clock_gettime(CLOCK_MONOTONIC, &last);

	uint8_t shutdown = 0;
	for (;;) {
		if (shutdown)
			break;

		mlib_worker_run_once(&instance.workers[0]);

		/* Polls the driver and checks for TCP timeouts*/
		mctrl_net_poll();

		clock_gettime(CLOCK_MONOTONIC, &now);
		if (now.tv_sec != last.tv_sec) {
			MLIB_LOG_INFO("bench: rx=%u pps  q0=%u pps  missed=%u pps  fwd=%llu pps  "
				      "drop=%llu pps",
				      moxy_read(&stat_dev, MOXY_GPRC),
				      moxy_read(&stat_dev, MOXY_QPRC(0)),
				      moxy_read(&stat_dev, MOXY_RXMPC),
				      (unsigned long long)mos_bench_null_tx_pkts,
				      (unsigned long long)mos_bench_drop_pkts);
			mos_bench_null_tx_pkts = 0;
			mos_bench_drop_pkts = 0;
			last = now;
		}
	}

cleanup:
	if ((res = mctrl_lifecycle_deinit(&instance)) < 0) {
		MLIB_LOG_ERR("mctrl failed to deinit global tables: err = %d", res);
		return res;
	}

	return 0;
}