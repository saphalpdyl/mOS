/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "moxy.h"

#include <errno.h>
#include <stdlib.h>
#include <unistd.h>

int moxy_get_hwaddr(struct moxy_dev *dev, moxy_mac_t hwaddr)
{
	/* RAL Field Datasheet Sec. 8.2.3.7.8 */
	uint32_t ral = moxy_read(dev, MOXY_RAL(0));

	/* RAH Field Datasheet Sec. 8.2.3.7.9 */
	uint32_t rah = moxy_read(dev, MOXY_RAH(0));

	hwaddr[5] = (rah & 0xFF00) >> 8;
	hwaddr[4] = rah & 0xFF;
	hwaddr[3] = (ral & 0xFF000000) >> 24;
	hwaddr[2] = (ral & 0xFF0000) >> 16;
	hwaddr[1] = (ral & 0xFF00) >> 8;
	hwaddr[0] = ral & 0xFF;

	return 0;
}

int moxy_init(struct moxy_dev *dev)
{
	int res = 0;

	/* Setting all interrupt clear register bits to 1 to disable interrupts */
	moxy_write(dev, MOXY_EIMC, MOXY_EIMC_INTRMASK_ALL);

	/* CTRL Section 8.2.3.1.1 */
	/* Set CTRL RST and LRST bit to 1b */
	moxy_write_flags(dev, MOXY_CTRL, MOXY_CTRL_RST | MOXY_CTRL_LRST,
			 MOXY_CTRL_RST | MOXY_CTRL_LRST);
	if ((res = moxy_read_flags_wait(dev, MOXY_CTRL, MOXY_CTRL_RST | MOXY_CTRL_LRST, 0)) < 0) {
		return res;
	}

	/* Section 4.6.3.2 mentions waiting 10ms to enable smooth init flow */
	usleep(10000);

	/* Setting all interrupt clear register bits to 1 to disable interrupts */
	moxy_write(dev, MOXY_EIMC, MOXY_EIMC_INTRMASK_ALL);

	/* Wait for EPPROM to be read */
	if ((res = moxy_read_flags_wait(dev, MOXY_EEC, MOXY_EEC_AUTO_RD, MOXY_EEC_AUTO_RD)) < 0) {
		return res;
	}

	if ((res = moxy_read_flags_wait(dev, MOXY_RDRXCTL, MOXY_RDRXCTL_DMAIDONE,
					MOXY_RDRXCTL_DMAIDONE)) < 0) {
		return res;
	}

	moxy_write_flags(dev, MOXY_AUTOC, MOXY_AUTOC_LMS | MOXY_AUTOC_10G_PMA_PMD_PARALLEL,
			 MOXY_AUTOC_LM_GBE_NOK_SFI_10 | MOXY_AUTOC_10G_PMA_PMD_PARALLEL_XAUI);

	moxy_write_flags(dev, MOXY_AUTOC2, MOXY_AUTOC2_10G_PMA_PMD_SERIAL,
			 MOXY_AUTOC2_10G_PMA_PMD_SERIAL_SFI);

	moxy_write_flags(dev, MOXY_AUTOC, MOXY_AUTOC_RESTART_AN, MOXY_AUTOC_RESTART_AN);
	if ((res = moxy_read_flags_wait(dev, MOXY_AUTOC, MOXY_AUTOC_RESTART_AN, 0)) < 0) {
		return res;
	}

	if ((res = moxy_read_flags_wait_ex(dev, MOXY_LINKS, MOXY_LINKS_LINK_UP, MOXY_LINKS_LINK_UP,
					   MOXY_REG_DEFAULT_SLEEP_US, 80)) < 0) {

		moxy_log("moxy: link is down even after waiting ... problem!\n");
		return 0;
	}

	uint32_t link_speed = moxy_read_flags(dev, MOXY_LINKS, MOXY_LINKS_LINK_SPEED);
	moxy_log("moxy: LINKS=0x%08x\n", link_speed);

	if ((res = moxy_init_rx(dev)) < 0) {
		moxy_log("moxy: init_rx failed: err=%d", res);
		return res;
	}

	return 0;
}

int moxy_read_flags_wait(struct moxy_dev *dev, uint32_t reg, uint32_t flags, uint32_t eq__)
{
	return moxy_read_flags_wait_ex(dev, reg, flags, eq__, MOXY_REG_DEFAULT_SLEEP_US,
				       MOXY_REG_MAX_WAIT_N);
}

int moxy_read_flags_wait_ex(struct moxy_dev *dev, uint32_t reg, uint32_t flags, uint32_t eq__,
			    uint32_t override_sleep_us__, uint32_t override_counter_max__)
{
	uint32_t counter = 0;
	while (counter < override_counter_max__) {
		uint32_t cur = moxy_read_flags(dev, reg, flags);
		if (cur == eq__) {
			return 0;
		}
		usleep(override_sleep_us__);
		counter++;
	}

	return -ETIMEDOUT;
}

int moxy_rx_fetch(struct moxy_dev *dev, uint32_t qid, struct moxy_rx_pkt *got, uint32_t max)
{
	if (qid >= MOXY_MAX_QUEUES_N) {
		return -ERANGE;
	}

	if (dev->rx_qs[qid].is_used == 0) {
		return -EINVAL;
	}

	struct moxy_rx_queue *q = &dev->rx_qs[qid];

	if (max > MOXY_RX_BURST_MAX)
		max = MOXY_RX_BURST_MAX;

	uint32_t n_ready = 0;
	uint32_t i = q->rx_next;
	while (n_ready < max) {
		volatile union descriptor_rx *rx = q->desc_rx_q + i;
		if (!(rx->wb.ext_status & MOXY_DESC_RX_EXT_STATUS_DD))
			break;

		n_ready++;
		i = (i + 1) % q->n_desc;
	}

	if (n_ready == 0)
		return 0;

	struct moxy_rx_pkt new_bufs[MOXY_RX_BURST_MAX];
	int n_allocated = q->alloc_refill_rx(q->alloc_refill_rx_argp, n_ready, new_bufs);
	if (n_allocated <= 0)
		return 0;

	/* Only hand out what we can refill, or a stale DD hands the same buffer out twice */
	i = q->rx_next;
	for (int k = 0; k < n_allocated; k++) {
		volatile union descriptor_rx *rx = q->desc_rx_q + i;

		got[k] = q->rx_pkts[i];
		got[k].len = rx->wb.pkt_len;

		q->rx_pkts[i] = new_bufs[k];
		q->rx_pkts[i].len = 0;

		rx->read.packet_buf_addr = moxy_to_physmem(new_bufs[k].data);
		rx->read.header_buf_addr = 0;

		i = (i + 1) % q->n_desc;
	}

	q->rx_next = i;
	moxy_write(dev, MOXY_RDT(qid), (i + q->n_desc - 1) % q->n_desc);

	return n_allocated;
}

int moxy_setup_rx_queue(struct moxy_dev *dev, int qid, uint32_t n_desc, struct moxy_rxq_conf *conf)
{
	if (dev->rx_qs[qid].is_used != 0) {
		moxy_log("moxy: dev %d queue_id=%d already in use; being configured again.",
			 dev->device_id, qid);
		return -EALREADY;
	}

	/* Recieve Descriptor Queue Structure Section 7.1.9 */
	/* Allocating a region of memory for the recieve descriptor list */
	union descriptor_rx *desc_rx_q = aligned_alloc(128, sizeof(union descriptor_rx) * n_desc);
	__builtin_memset(desc_rx_q, 0, 16 * n_desc);

	struct moxy_rx_pkt *rx_pkts = aligned_alloc(128, sizeof(struct moxy_rx_pkt) * n_desc);

	dev->rx_qs[qid].is_used = 1;
	dev->rx_qs[qid].n_desc = n_desc;
	dev->rx_qs[qid].rx_next = 0;
	dev->rx_qs[qid].desc_rx_q = desc_rx_q;
	dev->rx_qs[qid].rx_pkts = rx_pkts;

	dev->rx_qs[qid].alloc_refill_rx = conf->alloc_refill_rx;
	dev->rx_qs[qid].alloc_refill_rx_argp = conf->alloc_refill_rx_argp;

	uint64_t desc_rx_q_phy = moxy_to_physmem(desc_rx_q);

	for (uint32_t i = 0; i < n_desc; i++) {
		struct moxy_rx_pkt b;
		if (conf->alloc_refill_rx(conf->alloc_refill_rx_argp, 1, &b) != 1) {
			moxy_log("moxy: could not get rx buffer %u for queue %d", i, qid);
			return -ENOMEM;
		}

		rx_pkts[i] = b;
		rx_pkts[i].len = 0;
		desc_rx_q[i].read.packet_buf_addr = moxy_to_physmem(b.data);
		desc_rx_q[i].read.header_buf_addr = 0;
	}

	moxy_write(dev, MOXY_RDBAL(qid), desc_rx_q_phy & ~0x7F);
	moxy_write(dev, MOXY_RDBAH(qid), desc_rx_q_phy >> 32);
	moxy_write(dev, MOXY_RDLEN(qid), (n_desc * 16) & 0xFFFFF);

	moxy_write_flags(dev, MOXY_SRRCTL(qid), MOXY_SRRCTL_BSIZEPACKET, 2);
	moxy_write_flags(dev, MOXY_SRRCTL(qid), MOXY_SRRCTL_DESCTYPE, MOXY_SRRCTL_DESCTYPE_ADV);

	moxy_write_flags(dev, MOXY_RXDCTL(qid), MOXY_RXDCTL_ENABLE, MOXY_RXDCTL_ENABLE);
	if (moxy_read_flags_wait(dev, MOXY_RXDCTL(qid), MOXY_RXDCTL_ENABLE, MOXY_RXDCTL_ENABLE) <
	    0) {
		// MLIB_LOG_INFO("moxy: rxdctl failed to read queue enabled bit");
		moxy_log("moxy: rxdctl failed to read queue enabled bit");
		return -1;
	}

	moxy_write_flags(dev, MOXY_RDT(qid), MOXY_RDT_MASK, n_desc - 1);
	if (moxy_read_flags_wait_ex(dev, MOXY_SECRXSTAT, MOXY_SECRXSTAT_SECRX_RDY,
				    MOXY_SECRXSTAT_SECRX_RDY, MOXY_REG_DEFAULT_SLEEP_US, 80) < 0) {
		// MLIB_LOG_INFO("moxy: rxdctl failed to read queue enabled bit");
		moxy_log("moxy: secrxstat could not get ready in time");
		return -1;
	}
	moxy_write_flags(dev, MOXY_DCA_RXCTRL(qid), MOXY_DCA_RXCTRL_BIT_12,
			 ~MOXY_DCA_RXCTRL_BIT_12);

	return 0;
}

int moxy_init_rx(struct moxy_dev *dev)
{
	moxy_write_flags(dev, MOXY_RXCTRL, MOXY_RXCTRL_RXEN, ~MOXY_RXCTRL_RXEN);

	/* Some stuff linux's ixgbe driver did */
	moxy_write_flags(dev, MOXY_RDRXCTL, MOXY_RDRXCTL_RSCFRSTSIZE, ~MOXY_RDRXCTL_RSCFRSTSIZE);
	moxy_write_flags(dev, MOXY_RDRXCTL, MOXY_RDRXCTL_CRC_STRIP, MOXY_RDRXCTL_CRC_STRIP);

	/* Halt the recieve data path */
	moxy_write_flags(dev, MOXY_SECRXCTRL, MOXY_SECRXCTRL_RX_DIS, MOXY_SECRXCTRL_RX_DIS);

	return 0;
}

int moxy_start_rx(struct moxy_dev *dev)
{
	/* Setting FCtrl to allow promiscious mode and broadcast accept */
	moxy_write_flags(dev, MOXY_FCTRL, MOXY_FCTRL_BAM | MOXY_FCTRL_MPE | MOXY_FCTRL_UPE,
			 MOXY_FCTRL_BAM | MOXY_FCTRL_MPE | MOXY_FCTRL_UPE);

	moxy_write_flags(dev, MOXY_RXCTRL, MOXY_RXCTRL_RXEN, MOXY_RXCTRL_RXEN);

	/* Clear the SECRX_DIS flag */
	moxy_write_flags(dev, MOXY_SECRXCTRL, MOXY_SECRXCTRL_RX_DIS, ~MOXY_SECRXCTRL_RX_DIS);
	moxy_write_flags(dev, MOXY_CTRL_EXT, MOXY_CTRL_EXT_NS_DI, MOXY_CTRL_EXT_NS_DI);

	return 0;
}
