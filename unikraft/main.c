/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <stdlib.h>
#include <time.h>
#include <uk/essentials.h>
#include <uk/lcpu.h>
#include <uk/lcpu/pm.h>
#include <uk/libparam.h>

#include "mos/config.h"
#include "mos/mapi/mapi.h"
#include "mos/mctrl/ccore.h"
#include "mos/mctrl/irq.h"
#include "mos/mctrl/lifecycle.h"
#include "mos/mctrl/net_stack.h"
#include "mos/mlib/core/buffer_pool.h"
#include "mos/mlib/core/log.h"
#include "mos/mlib/core/probe.h"
#include "mos/mnet/control/punt.h"
#include "mos/mnet/control/punt_device.h"
#include "mos/mnet/fib/lko.h"
#include "mos/mnet/fib/lpm.h"
#include "mos/mnet/ip6/icmp6.h"
#include "mos/mnet/mnet.h"

#include "moxy_82599.h"
#include "uk_moxy_82599.h"
#include "uktest/scenarios.h"
#include "unistd.h"

#define MCTRL_CONTROL_DEV_ID   0x0
#define MCTRL_DCORE_STACK_SIZE 65536

uint64_t mctrl_dcore_ids[MCTRL_DCORE_MAX];
UK_LIBPARAM_PARAM_ARR(mctrl_dcore_ids, __u64, MCTRL_DCORE_MAX,
		      "Dataplane-cores to be used by mOS.");

struct mctrl_instance instance = {0};
extern uint64_t mos_bench_drop_pkts;

int main(void)
{
	srand(MOS_TIME_NOW_NS());

	int res = 0;
	if ((res = mctrl_lifecycle_init(&instance)) < 0) {
		MLIB_LOG_ERR("mctrl failed to initialize global tables: err = %d", res);
		return res;
	}

	/* Installing reserved routes and objects in the tables */
	if ((res = mctrl_lifecycle_routes_install_reserved(&instance)) < 0) {
		MLIB_LOG_ERR("mctrl: failed to install reserved objects: err=%d", res);
		goto cleanup;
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

	/* Processor 0 will always be the boot processor and the end seqeuence */
	for (int i = 0; i < MCTRL_DCORE_MAX; i++) {
		if (mctrl_dcore_ids[i] == 0)
			continue;

		MLIB_LOG_INFO("mctrl: found D-core %lu", mctrl_dcore_ids[i]);
		instance.n_workers++;
	}
	instance.master_dcore_id = mctrl_dcore_ids[0];

	/* Interface configuration requires pools to exist. Worker init requires interfaces to
	 * exist. We create the pool first, then interfaces and initialize workers.
	 */
	for (int idx = 0; idx < instance.n_workers; idx++) {
		uint64_t i = mctrl_dcore_ids[idx];

		instance.workers[i] = malloc(sizeof(struct mlib_worker));
		if (!instance.workers[i]) {
			MLIB_LOG_ERR("mctrl: could not initialize workers");
			goto cleanup;
		}

		if ((res = mlib_frame_pool_init(&instance.frame_pool[i], MLIB_FRAME_POOL_N)) < 0) {
			MLIB_LOG_ERR("mctrl: frame pool init failed: err=%d", res);
			goto cleanup;
		}

		if ((res = mlib_pool_init(&instance.pool[i], MLIB_POOL_N)) < 0) {
			MLIB_LOG_ERR("mctrl: buffer pool init failed: err=%d", res);
			goto cleanup;
		}
	}

	struct mnet_interface_config *iface_configs = NULL;
	uint32_t n_iface_configs = 0;

#ifdef MOXY_82599_DRIVER
	if (moxy_82599_get_pci_device_count() <= 0) {
		MLIB_LOG_ERR("mctrl: driver could find the network card");
		goto cleanup;
	}

	/* MOCK: one-time test data, remove */
	mnet_ip6_t mock_addrs[] = {
		{0xfe, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xfe, 0, 0, 0x02},
		{0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff},
		{0xfc, 0x00, 0xff, 0xff, 0xbe, 0xef, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x02},
	};

	mnet_ip6_t mock_addrs2[] = {
		{0xfe, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xfe, 0, 0xbe, 0x01},
		{0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xbe, 0xff},
		{0xfc, 0x00, 0xff, 0xff, 0xbe, 0xef, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff},
	};

	struct mnet_interface_config mock_ifaces[] = {
		{
			.type = MNET_INTERFACE_TYPE_PORT,
			.mtu = 0,
			.mac = {0x02, 0x0, 0x0, 0x0, 0x0, 0x02},
			.backend = "moxy-82599",
			.backend_args = "dev=0,n_rx_q=2,n_tx_q=2",
			.name = "Ethernet/moxy0",
			.ifindex = 0,
			.ip6_addrs = mock_addrs,
			.n_ip6_addrs = sizeof(mock_addrs) / sizeof(mnet_ip6_t),
			.is_adv = 1,
		},
		{
			.type = MNET_INTERFACE_TYPE_PORT,
			.mtu = 0,
			.mac = {0x02, 0x0, 0x0, 0x0, 0x0, 0x03},
			.backend = "moxy-82599",
			.backend_args = "dev=1,n_rx_q=2,n_tx_q=2",
			.name = "Ethernet/moxy1",
			.ifindex = 1,
			.ip6_addrs = mock_addrs2,
			.n_ip6_addrs = sizeof(mock_addrs2) / sizeof(mnet_ip6_t),
			.is_adv = 1,
		},
	};

	iface_configs = (struct mnet_interface_config *)&mock_ifaces;
	n_iface_configs = 2;

	MLIB_LOG_INFO(
		"mctrl: running moxy-82599-build, will ignore all other non-moxy-82599 interfaces");

#else
	iface_configs = mnet_net_get_detected_interfaces();
	n_iface_configs = mnet_net_get_detected_interfaces_count();

#endif

	if (!iface_configs) {
		MLIB_LOG_ERR("none of the drivers fetched interfaces. mOS might be misconfigured "
			     "or misbuilt.");
	}

	if (instance.n_workers != 0) {
		mnet_interface_global_open_all(instance.glts_store.modules, iface_configs,
					       n_iface_configs);
	}

	/* 260K routes from tests/data/bench/fib/routes.txt; hairpin every adj back out moxy0 to
	 * TRex */
	static struct mos_config fib_cfg;
	mos_config_init(&fib_cfg);

#ifdef MOXY_82599_DRIVER
	/* START MOCK */
	if ((res = mos_uktest_config(&fib_cfg, "fib")) < 0) {
		MLIB_LOG_ERR("mock: fib config failed: err=%d", res);
		goto cleanup;
	}
	fib_cfg.n_interfaces = 0;
	const uint8_t trex_mac[6] = {0x90, 0xe2, 0xba, 0xeb, 0x01, 0x88};
	for (uint32_t i = 0; i < fib_cfg.n_static_adjs; i++) {
		fib_cfg.static_adjs[i].tx_if = 0;
		memcpy(fib_cfg.static_adjs[i].far_da, trex_mac, sizeof(trex_mac));
	}
	/* END MOCK */
#endif

	struct mlib_worker_global_data worker_global_data = {
		.n_workers = instance.n_workers,
	};

	for (int idx = 0; idx < instance.n_workers; idx++) {
		uint64_t i = mctrl_dcore_ids[idx];
		if ((res = mlib_worker_init(instance.workers[i], &instance.pool[i], &fib_cfg,
					    &instance.frame_pool[i], instance.glts_store.modules,
					    &worker_global_data, idx)) < 0) {
			MLIB_LOG_ERR("mctrl: failed to initialize worker %lu: err=%d", i, res);
			goto cleanup;
		}
	}

	struct mnet_interface_table *iface_table = instance.glts_store.modules[MNET_WM_IFACE_TABLE];
	MOS_ASSERT(iface_table != NULL);
	for (int i = 0; i < MNET_MAX_INTERFACES; i++) {
		struct mnet_interface *iface = mnet_interface_table_get(iface_table, i);
		if (!iface)
			continue;

		/*
		 * We have to wait until global_start to acquire MAC for all backends
		 * This also sets an expectation for the backend to prepare the MAC by global_start
		 */

		int res = iface->backend->global_start(iface, iface->port);
		if (res != 0) {
			MLIB_LOG_ERR("Could not global start ifindex=%d with err=%d", i, res);
			continue;
		}

		/* Generate EUI-64 link-local address from mac */
		uint8_t *ll_ip6_addr =
			(uint8_t *)&iface->ip6_addrs[MNET_IFACEADDR_RANGE_LL_START + 0];
		/* Creating fe80::/10 prefix */
		ll_ip6_addr[0] = 0xfe;
		ll_ip6_addr[1] = 0x80;
		/* Adding the 0xff 0xfe in the middle of the two mac regions */
#define EUI_64_IP6_ADDR_CONST_REGION (sizeof(mnet_ip6_t) - 5)
		ll_ip6_addr[EUI_64_IP6_ADDR_CONST_REGION] = 0xff;
		ll_ip6_addr[EUI_64_IP6_ADDR_CONST_REGION + 1] = 0xfe;

#define EUI_64_IP6_ADDR_SECOND_REGION (sizeof(mnet_ip6_t) - 3)
#define EUI_64_IP6_ADDR_FIRST_REGION  (sizeof(mnet_ip6_t) - 8)

		memcpy(ll_ip6_addr + EUI_64_IP6_ADDR_FIRST_REGION, iface->mac, 3);
		memcpy(ll_ip6_addr + EUI_64_IP6_ADDR_SECOND_REGION, iface->mac + 3, 3);

		/* Flipping the U/L bit @ byte 8 i.e 7th bit of the mac address */
		ll_ip6_addr[8] ^= 0x02;
		iface->prefixes[MNET_IFACEADDR_RANGE_LL_START + 0] = 64;

		/* Creating solicited node address */
		struct mnet_fib_route_config_static solicited_mcast_addr = {
			.lko_index=MNET_FIB_LKO_RES_LOCAL,
			.fib_index=0,
			.prefix_length=128,
			.ip6 = {0xff, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
			0xff, 0x00, 0x00, 0x00},
		};	

		/* Copying over least significant 24 bits */
		memcpy(((uint8_t*)&solicited_mcast_addr.ip6) + 13 ,ll_ip6_addr + 13, 3);

		struct mnet_fib_route_config_static link_local = {
			.lko_index = MNET_FIB_LKO_RES_LOCAL,
			.fib_index = 0,
			.prefix_length = 128,
		};
		memcpy(&link_local.ip6, ll_ip6_addr, sizeof(mnet_ip6_t));

		if ((res = mapi_route_add_reserved(instance.glts_store.modules, &link_local)) !=
		    0) {
			return res;
		}

		if ((res = mapi_route_add_reserved(instance.glts_store.modules, &solicited_mcast_addr)) !=
		    0) {
			return res;
		}
	}

	/* Install static configuration */
	if ((res = mapi_apply_static_config((void **)&instance.glts_store.modules, &fib_cfg)) !=
	    0) {
		MLIB_LOG_ERR("mapi: could not apply static configuration: err=%d", res);
		goto cleanup;
	}

	/* Initialize event loop modules */
	mctrl_el_modules_init(&instance, &instance.master_loop);

#ifdef MOXY_82599_DRIVER
	/* BENCH: card counters once a second, remove */
	struct moxy_82599_dev stat_dev;
	moxy_82599_get_pci_device(0, &stat_dev);
	moxy_82599_read(&stat_dev, MOXY_82599_GPRC);
	moxy_82599_read(&stat_dev, MOXY_82599_RXMPC);
	moxy_82599_read(&stat_dev, MOXY_82599_QPRC(0));
	moxy_82599_read(&stat_dev, MOXY_82599_QPRDC(0));
	moxy_82599_read(&stat_dev, MOXY_82599_GPTC);
	moxy_82599_read(&stat_dev, MOXY_82599_QPTC(0));
	struct timespec last, now;
	clock_gettime(CLOCK_MONOTONIC, &last);
	/* Window timer: raw TSC over the host's rate (dmesg: tsc 4499.989 MHz);
	 * Unikraft's clock_gettime runs ~5.5% slow here */
	uint64_t last_tsc = __builtin_ia32_rdtsc();
#endif

#ifdef MOS_LOW_RES_IRQ_MODE
	// Setup empty irq handler
	mos_idle_register();
	if (mos_idle_dcore_init() != 0)
		MLIB_LOG_ERR("mctrl: boot core has no TSC-deadline timer");
#endif

	uint32_t n_cpu_ids = instance.n_workers;

	uint8_t *sp0 = aligned_alloc(16, MCTRL_DCORE_STACK_SIZE * MCTRL_DCORE_N);

	uint64_t sp[MCTRL_DCORE_N];
	uint64_t entry_funcs[MCTRL_DCORE_N];

	for (int i = 0; i < instance.n_workers; i++) {
		sp[i] = (uint64_t)(sp0 + MCTRL_DCORE_STACK_SIZE * (i + 1));
		entry_funcs[i] = (uint64_t)(mctrl_dcore_worker_loop);
	}

	if (uk_lcpu_start(mctrl_dcore_ids, &n_cpu_ids, sp, entry_funcs, 0) != 0) {
		MLIB_LOG_ERR("could not start dcores");
		return -1;
	}

	if (n_cpu_ids != instance.n_workers) {
		MLIB_LOG_ERR("requested amount of CPU cores was not fulfilled: expected %d got %d",
			     instance.n_workers, n_cpu_ids);
		return -1;
	}

	uint8_t shutdown = 0;
	for (;;) {
		if (shutdown)
			break;

		/* Polls the driver and checks for TCP timeouts*/
		mctrl_net_poll();

		/* Poll punt rx */
		mctrl_punt_ring_poll(&instance);

		/* Poll event loop */
		mctrl_el_poll(&instance.master_loop, 32);

		/* Wait until quiescent state and synchronize */
		mctrl_synchronize(&instance);

#ifdef MOS_LOW_RES_IRQ_MODE
		mos_idle_halt();
#endif

#ifdef MOXY_82599_DRIVER
		clock_gettime(CLOCK_MONOTONIC, &now);

		if (now.tv_sec != last.tv_sec) {
			/* Read every counter first, then stamp the time: the print
			is slow */
			uint64_t rx = moxy_82599_read(&stat_dev, MOXY_82599_GPRC);
			uint64_t rx_bytes = moxy_82599_read(&stat_dev, MOXY_82599_GORCL);
			rx_bytes |= (uint64_t)(moxy_82599_read(&stat_dev, MOXY_82599_GORCH) & 0xF) << 32;
			uint64_t q0 = moxy_82599_read(&stat_dev, MOXY_82599_QPRC(0));
			uint64_t missed = moxy_82599_read(&stat_dev, MOXY_82599_RXMPC);
			uint64_t q0drop = moxy_82599_read(&stat_dev, MOXY_82599_QPRDC(0));
			uint64_t tx = moxy_82599_read(&stat_dev, MOXY_82599_GPTC);
			uint64_t txq0 = moxy_82599_read(&stat_dev, MOXY_82599_QPTC(0));
			uint64_t drop = mos_bench_drop_pkts;
			mos_bench_drop_pkts = 0;
			clock_gettime(CLOCK_MONOTONIC, &now);
			uint64_t now_tsc = __builtin_ia32_rdtsc();
			uint64_t ns = (now_tsc - last_tsc) * 1000000ull / TSC_VAL;
			last_tsc = now_tsc;

			uint64_t clock_ns = (uint64_t)(now.tv_sec - last.tv_sec) * 1000000000ull +
					    (uint64_t)now.tv_nsec - (uint64_t)last.tv_nsec;
			last = now;

#define PPS(n) ((unsigned long long)((n) * 1000000000ull / ns))
			MLIB_LOG_INFO("bench: %llu ms (clock %llu ms)  rx=%llu pps (%llu B/pkt)  "
				      "q0=%llu pps  missed=%llu pps q0drop=%llu pps  tx=%llu pps  "
				      "txq0=%llu pps drop=%llu pps",
				      (unsigned long long)(ns / 1000000),
				      (unsigned long long)(clock_ns / 1000000), PPS(rx),
				      (unsigned long long)(rx ? rx_bytes / rx : 0), PPS(q0),
				      PPS(missed), PPS(q0drop), PPS(tx), PPS(txq0), PPS(drop));
#undef PPS
			mlib_probe_report();
		}
#endif
	}

cleanup:
	if (instance.glts_store.modules[MNET_WM_IFACE_TABLE]) {
		for (int i = 0; i < MNET_MAX_INTERFACES; i++) {
			const struct mnet_interface *iface = mnet_interface_table_get(
				instance.glts_store.modules[MNET_WM_IFACE_TABLE], i);
			if (!iface)
				continue;

			int res = iface->backend->global_close(iface->port);
			if (res != 0) {
				MLIB_LOG_ERR("Could not global stop ifindex=%d with err=%d", i,
					     res);
				continue;
			}
		}
	}

	for (int i = 0; i < instance.n_workers; i++) {
		if (instance.workers[i]) {
			free(instance.workers[i]);
		}
	}

	if ((res = mctrl_lifecycle_deinit(&instance)) < 0) {
		MLIB_LOG_ERR("mctrl failed to deinit global tables: err = %d", res);
		return res;
	}

	return 0;
}
