/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */
/* Empty tables; mapi fills them in PRE_PASS */

#include <stdlib.h>
#include <time.h>
#include <uk/essentials.h>
#include <uk/lcpu.h>
#include <uk/lcpu/pm.h>
#include <uk/libparam.h>

#include "mos/mapi/mapi.h"
#include "mos/mctrl/irq.h"
#include "mos/mctrl/lifecycle.h"
#include "mos/mctrl/net_stack.h"
#include "mos/mlib/core/buffer_pool.h"
#include "mos/mlib/core/log.h"
#include "mos/mlib/core/probe.h"
#include "mos/mnet/control/ping.h"
#include "mos/mnet/control/punt.h"
#include "mos/mnet/control/punt_device.h"
#include "mos/mnet/fib/adj.h"
#include "mos/mnet/fib/lpm.h"
#include "mos/mnet/ip6/icmp6.h"
#include "mos/mnet/mnet.h"
#include "mos/mnet/srv6/seg6.h"

#include "moxy.h"
#include "uk/plat/time.h"
#include "uk_moxy.h"
#include "uktest/scenarios.h"
#include "unistd.h"

#define MCTRL_CONTROL_DEV_ID   0x0
#define MCTRL_DCORE_STACK_SIZE 65536

static uint64_t mctrl_dcore_ids[MCTRL_DCORE_MAX];
UK_LIBPARAM_PARAM_ARR(mctrl_dcore_ids, __u64, MCTRL_DCORE_MAX,
		      "Dataplane-cores to be used by mOS.");

struct mctrl_instance instance = {0};
extern uint64_t mos_bench_drop_pkts;

void mctrl_synchronize(struct mctrl_instance *instance);

__noreturn void mctrl_dcore_worker_loop(void)
{
	/*
	 * Custom CPU start entry never inits the lcpu automatically, causing triple faults.
	 */
	struct uk_lcpu *this_lcpu = uk_lcpu_get_current();

	if (uk_lcpu_init(this_lcpu) != 0)
		uk_lcpu_halt();

	uint64_t cpu_idx = uk_pcpuvar_current_get(uk_pcpuvar_cpu_idx);

#ifdef MOS_LOW_RES_IRQ_MODE
	if (mos_idle_dcore_init() != 0) {
		for (;;) {
		}
	}

	for (;;) {
		if (__atomic_load_n(&instance.mctrl__atomic_global_dcores_start,
				    __ATOMIC_ACQUIRE) == 1)
			break;

		mos_idle_halt();
	}

#define HLT_AFTER_IDLE_COUNT 5
	uint32_t idle_count = 0;
	for (;;) {
		if (idle_count >= HLT_AFTER_IDLE_COUNT) {
			idle_count = 0;

			MOS_RCU_STORE(instance.dcore_counters[cpu_idx].offline, 1);
			mos_idle_halt();
			MOS_RCU_STORE_SEQ_CST(instance.dcore_counters[cpu_idx].offline, 0);
		}

		{
			MOS_RCU_MARK_UNSAFE_OKAY();
			MOS_RCU_STORE(
				instance.dcore_counters[cpu_idx].worker_loop_counter,
				MOS_RCU_UNSAFE_LOAD(
					instance.dcore_counters[cpu_idx].worker_loop_counter) +
					1);
		}

		MOS_RCU_STORE(instance.dcore_counters[cpu_idx].offline, 0);
		MOS_RCU_STORE(instance.dcore_counters[cpu_idx].in_use, 1);

		if (mlib_worker_run_once(instance.workers[cpu_idx]) == -ENOBUFS) {
			idle_count++;
			continue;
		}

		idle_count = 0;
	}
#endif

	for (;;) {
		if (__atomic_load_n(&instance.mctrl__atomic_global_dcores_start,
				    __ATOMIC_ACQUIRE) == 1)
			break;
	}
	mlib_worker_run_loop(instance.workers[cpu_idx], &instance.dcore_counters[cpu_idx]);
};

void __mos_always_inline _mctrl_synchornize_wait(struct mctrl_instance *instance)
{
	uint64_t snapshots[MCTRL_DCORE_MAX];
	for (int i = 0; i < instance->n_workers; i++) {
		snapshots[i] = MOS_RCU_LOAD(
			instance->dcore_counters[mctrl_dcore_ids[i]].worker_loop_counter);
	}

	for (int i = 0; i < instance->n_workers; i++) {
		/* Spin while the dcore is online and the counter hasn't changed */
		while (!MOS_RCU_LOAD(instance->dcore_counters[mctrl_dcore_ids[i]].offline) &&
		       (MOS_RCU_LOAD(
				instance->dcore_counters[mctrl_dcore_ids[i]].worker_loop_counter) ==
			snapshots[i])) {
			__builtin_ia32_pause();
		}
	}
}

void mctrl_punt_ring_poll(struct mctrl_instance *instance)
{
	struct mnet_interface_table *iface_table =
		instance->glts_store.modules[MNET_WM_IFACE_TABLE];
	struct mnet_interface *punt_iface =
		mnet_interface_table_get(iface_table, MNET_INTERFACE_RES_PUNT);
	struct mnet_punt_data *data = punt_iface->port;

#define MCTRL_PUNT_POLL_CCORE_MAX 32

	for (uint8_t i = 0; i < instance->n_workers; i++) {
		/* rx the dcore's tx-rings */
		struct mlib_ring *ring = &data->tx_rings[i];
		struct mlib_ring_desc descs[MCTRL_PUNT_POLL_CCORE_MAX];
		uint32_t n_got = mlib_ring_fetch(ring, (struct mlib_ring_desc *)descs,
						 MCTRL_PUNT_POLL_CCORE_MAX);

		for (uint32_t pkt_i = 0; pkt_i < n_got; pkt_i++) {
			struct mlib_buffer *buf = mlib_pool_get_buffer(
				instance->workers[mctrl_dcore_ids[i]]->pool, descs[pkt_i].buf_idx);
			struct mnet_scratch *scratch = (void *)buf->scratch;

			switch (scratch->punt_reason) {
			case MNET_PUNT_REASON_ICMP_ECHO_REPLY: {
				struct mnet_ping_request_table *ping_request_table =
					instance->glts_store.modules[MNET_WM_PING_REQUEST_TABLE];
				MOS_ASSERT(ping_request_table != NULL);

				MLIB_LOG_INFO("ext_upper_proto value is %d",
					      scratch->ip6_ext_hdrs.ext_upper_proto);
				struct mnet_icmp6_echo_request_header *icmp_hdr =
					mlib_buffer_get_data_with_offset(
						buf, scratch->ip6_ext_hdrs.ext_upper_proto);

				MLIB_LOG_INFO("we got %d ping_request_table entires",
					      ping_request_table->n_elts);

				uint16_t identifier = mos_ntohs(icmp_hdr->identifier);

				if (identifier == mnet_ping_request_table_IDX_INVALID ||
				    identifier >= MNET_PING_REQUEST_MAX_N) {
					continue;
				}

				struct mnet_ping_request_entry *entry =
					mnet_ping_request_table_get(ping_request_table, identifier);
				if (!entry || entry->identifier != identifier) {
					continue;
				}

				struct mnet_icmp6_mos_body *icmp_body =
					mlib_buffer_get_data_with_offset(
						buf,
						scratch->ip6_ext_hdrs.ext_upper_proto +
							sizeof(struct
							       mnet_icmp6_echo_request_header));

				entry->rtt_ns = buf->rx_timestamp - icmp_body->tx_timestamp;
				entry->done = 1;
				mnet_ping_request_table_replace(ping_request_table, identifier,
								*entry);
				continue;
			}
			case MNET_PUNT_REASON_REPORT_TO_CONTROL_PLANE:
			case MNET_PUNT_REASON_ND_ENTRY:
			case MNET_PUNT_REASON_NS_ENTRY:
			default:
				continue;
			}
		}

		mlib_ring_ack_fetch(ring, n_got);
	}
}

/* RCU pattern: spins until it detects changes in all dcore counters (quiescent state) and applies
 * removes */
void mctrl_synchronize(struct mctrl_instance *instance)
{
	_mctrl_synchornize_wait(instance);

	uint64_t n_reclaimed = 0;

	/* Quiescent region; free to remove */
	struct mnet_fib_lko_table *lko_table = instance->glts_store.modules[MNET_WM_LKO_TABLE];
	n_reclaimed += mnet_fib_lko_table_reclaim(lko_table);

	struct mnet_fib_adj_table *adj_table = instance->glts_store.modules[MNET_WM_ADJ_TABLE];
	n_reclaimed += mnet_fib_adj_table_reclaim(adj_table);

	struct mnet_fib_seg6_encap_table *encap_table =
		instance->glts_store.modules[MNET_WM_SEG6_ENCAP_TABLE];
	n_reclaimed += mnet_fib_seg6_encap_table_reclaim(encap_table);

	struct mnet_fib_seg6_local_table *local_table =
		instance->glts_store.modules[MNET_WM_SEG6_LOCAL_TABLE];
	n_reclaimed += mnet_fib_seg6_local_table_reclaim(local_table);

	struct mnet_fib_lpm_hash_table *route_table =
		instance->glts_store.modules[MNET_WM_ROUTE_TABLE];
	mnet_fib_lpm_hash_table_reclaim(route_table);

	if (n_reclaimed > 0)
		_mctrl_synchornize_wait(instance);
}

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

	/* Processor 0 will always be the boot processor and the end seqeuence */
	for (int i = 0; i < MCTRL_DCORE_MAX; i++) {
		if (mctrl_dcore_ids[i] == 0)
			continue;

		MLIB_LOG_INFO("mctrl: found D-core %lu", mctrl_dcore_ids[i]);
		instance.n_workers++;
	}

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

	struct mlib_interface_config *iface_configs = NULL;
	uint32_t n_iface_configs = 0;

#ifdef MOXY_DRIVER
	if (moxy_get_pci_device_count() <= 0) {
		MLIB_LOG_ERR("mctrl: driver could find the network card");
		goto cleanup;
	}

	/* MOCK: one-time test data, remove */
	mnet_ip6_t mock_addrs[] = {
		{0xfe, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xfe, 0, 0, 0x02},
		{0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff},
		{0xfc, 0x00, 0xff, 0xff, 0xbe, 0xef, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x02},
	};
	struct mlib_interface_config mock_ifaces[] = {
		{
			.type = MNET_INTERFACE_TYPE_PORT,
			.mtu = 0,
			.mac = {0x02, 0x0, 0x0, 0x0, 0x0, 0x02},
			.backend = "moxy",
			.backend_args = "dev=0,n_rx_q=1,n_tx_q=1",
			.name = "Ethernet/moxy0",
			.ifindex = 0,
			.ip6_addrs = mock_addrs,
			.n_ip6_addrs = sizeof(mock_addrs) / sizeof(mnet_ip6_t),
		},
	};

	iface_configs = (struct mlib_interface_config *)&mock_ifaces;
	n_iface_configs = 1;

	MLIB_LOG_INFO(
		"mctrl: running moxy-build, will ignore all other non-moxy supported interfaces");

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

#ifdef MOXY_DRIVER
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
		const struct mnet_interface *iface = mnet_interface_table_get(iface_table, i);
		if (!iface)
			continue;

		int res = iface->backend->global_start(iface, iface->port);
		if (res != 0) {
			MLIB_LOG_ERR("Could not global start ifindex=%d with err=%d", i, res);
			continue;
		}
	}

#ifdef MOXY_DRIVER
	/* BENCH: card counters once a second, remove */
	struct moxy_dev stat_dev;
	moxy_get_pci_device(0, &stat_dev);
	moxy_read(&stat_dev, MOXY_GPRC);
	moxy_read(&stat_dev, MOXY_RXMPC);
	moxy_read(&stat_dev, MOXY_QPRC(0));
	moxy_read(&stat_dev, MOXY_QPRDC(0));
	moxy_read(&stat_dev, MOXY_GPTC);
	moxy_read(&stat_dev, MOXY_QPTC(0));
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

		/* Wait until quiescent state and synchronize */
		mctrl_synchronize(&instance);

#ifdef MOS_LOW_RES_IRQ_MODE
		mos_idle_halt();
#endif

#ifdef MOXY_DRIVER
		clock_gettime(CLOCK_MONOTONIC, &now);

		if (now.tv_sec != last.tv_sec) {
			/* Read every counter first, then stamp the time: the print
			is slow */
			uint64_t rx = moxy_read(&stat_dev, MOXY_GPRC);
			uint64_t rx_bytes = moxy_read(&stat_dev, MOXY_GORCL);
			rx_bytes |= (uint64_t)(moxy_read(&stat_dev, MOXY_GORCH) & 0xF) << 32;
			uint64_t q0 = moxy_read(&stat_dev, MOXY_QPRC(0));
			uint64_t missed = moxy_read(&stat_dev, MOXY_RXMPC);
			uint64_t q0drop = moxy_read(&stat_dev, MOXY_QPRDC(0));
			uint64_t tx = moxy_read(&stat_dev, MOXY_GPTC);
			uint64_t txq0 = moxy_read(&stat_dev, MOXY_QPTC(0));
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
