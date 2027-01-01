/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "moxy_82599.h"

#include <errno.h>
#include <stdlib.h>
#include <unistd.h>

int moxy_82599_get_hwaddr(struct moxy_82599_dev *dev, moxy_82599_mac_t hwaddr)
{
	/* RAL Field Datasheet Sec. 8.2.3.7.8 */
	uint32_t ral = moxy_82599_read(dev, MOXY_82599_RAL(0));

	/* RAH Field Datasheet Sec. 8.2.3.7.9 */
	uint32_t rah = moxy_82599_read(dev, MOXY_82599_RAH(0));

	hwaddr[5] = (rah & 0xFF00) >> 8;
	hwaddr[4] = rah & 0xFF;
	hwaddr[3] = (ral & 0xFF000000) >> 24;
	hwaddr[2] = (ral & 0xFF0000) >> 16;
	hwaddr[1] = (ral & 0xFF00) >> 8;
	hwaddr[0] = ral & 0xFF;

	return 0;
}

int moxy_82599_init(struct moxy_82599_dev *dev)
{
	int res = 0;

	/* Setting all interrupt clear register bits to 1 to disable interrupts */
	moxy_82599_write(dev, MOXY_82599_EIMC, MOXY_82599_EIMC_INTRMASK_ALL);

	/* CTRL Section 8.2.3.1.1 */
	/* Set CTRL RST and LRST bit to 1b */
	moxy_82599_write_flags(dev, MOXY_82599_CTRL, MOXY_82599_CTRL_RST | MOXY_82599_CTRL_LRST,
			       MOXY_82599_CTRL_RST | MOXY_82599_CTRL_LRST);
	if ((res = moxy_82599_read_flags_wait(dev, MOXY_82599_CTRL,
					      MOXY_82599_CTRL_RST | MOXY_82599_CTRL_LRST, 0)) < 0) {
		return res;
	}

	/* Section 4.6.3.2 mentions waiting 10ms to enable smooth init flow */
	usleep(10000);

	/* Setting all interrupt clear register bits to 1 to disable interrupts */
	moxy_82599_write(dev, MOXY_82599_EIMC, MOXY_82599_EIMC_INTRMASK_ALL);

	/* Wait for EPPROM to be read */
	if ((res = moxy_82599_read_flags_wait(dev, MOXY_82599_EEC, MOXY_82599_EEC_AUTO_RD,
					      MOXY_82599_EEC_AUTO_RD)) < 0) {
		return res;
	}

	if ((res = moxy_82599_read_flags_wait(dev, MOXY_82599_RDRXCTL, MOXY_82599_RDRXCTL_DMAIDONE,
					      MOXY_82599_RDRXCTL_DMAIDONE)) < 0) {
		return res;
	}

	moxy_82599_write_flags(
		dev, MOXY_82599_AUTOC, MOXY_82599_AUTOC_LMS | MOXY_82599_AUTOC_10G_PMA_PMD_PARALLEL,
		MOXY_82599_AUTOC_LM_GBE_NOK_SFI_10 | MOXY_82599_AUTOC_10G_PMA_PMD_PARALLEL_XAUI);

	moxy_82599_write_flags(dev, MOXY_82599_AUTOC2, MOXY_82599_AUTOC2_10G_PMA_PMD_SERIAL,
			       MOXY_82599_AUTOC2_10G_PMA_PMD_SERIAL_SFI);

	moxy_82599_write_flags(dev, MOXY_82599_AUTOC, MOXY_82599_AUTOC_RESTART_AN,
			       MOXY_82599_AUTOC_RESTART_AN);
	if ((res = moxy_82599_read_flags_wait(dev, MOXY_82599_AUTOC, MOXY_82599_AUTOC_RESTART_AN,
					      0)) < 0) {
		return res;
	}

	if ((res = moxy_82599_read_flags_wait_ex(dev, MOXY_82599_LINKS, MOXY_82599_LINKS_LINK_UP,
						 MOXY_82599_LINKS_LINK_UP,
						 MOXY_82599_REG_DEFAULT_SLEEP_US, 80)) < 0) {

		moxy_82599_log("moxy-82599: link is down even after waiting ... problem!\n");
	}

	uint32_t link_speed =
		moxy_82599_read_flags(dev, MOXY_82599_LINKS, MOXY_82599_LINKS_LINK_SPEED);
	moxy_82599_log("moxy-82599: LINKS=0x%08x\n", link_speed);

	if ((res = moxy_82599_init_rx(dev)) < 0) {
		moxy_82599_log("moxy-82599: init_rx failed: err=%d", res);
		return res;
	}

	if ((res = moxy_82599_init_tx(dev)) < 0) {
		moxy_82599_log("moxy-82599: init_tx failed: err=%d", res);
		return res;
	}

	return 0;
}

int moxy_82599_read_flags_wait(struct moxy_82599_dev *dev, uint32_t reg, uint32_t flags,
			       uint32_t eq__)
{
	return moxy_82599_read_flags_wait_ex(dev, reg, flags, eq__, MOXY_82599_REG_DEFAULT_SLEEP_US,
					     MOXY_82599_REG_MAX_WAIT_N);
}

int moxy_82599_read_flags_wait_ex(struct moxy_82599_dev *dev, uint32_t reg, uint32_t flags,
				  uint32_t eq__, uint32_t override_sleep_us__,
				  uint32_t override_counter_max__)
{
	uint32_t counter = 0;
	while (counter < override_counter_max__) {
		uint32_t cur = moxy_82599_read_flags(dev, reg, flags);
		if (cur == eq__) {
			return 0;
		}
		usleep(override_sleep_us__);
		counter++;
	}

	return -ETIMEDOUT;
}

int moxy_82599_tx_send(struct moxy_82599_dev *dev, uint32_t qid, struct moxy_82599_tx_pkt *to_send,
		       uint32_t n)
{
	if (qid > 0) {
		return -ERANGE; /* Temporary guard; one tx queue is enough for one interface for
				   now*/
	}

	if (dev->tx_qs[qid].is_used != 1) {
		return -EINVAL;
	}

	struct moxy_82599_tx_queue *q = &dev->tx_qs[qid];

	if (n > MOXY_82599_TX_BURST_MAX || n > q->n_desc)
		n = MOXY_82599_TX_BURST_MAX;

	/* Know which buffers to free */
	uint32_t idx_bufs[MOXY_82599_TX_BURST_MAX];
	uint32_t n_ready = 0;

	/* Start of a group */
	uint32_t i = q->tx_next_last_dd; /* Last known good, we scan from here to head*/
	while (n_ready < MOXY_82599_TX_BURST_MAX) {
		volatile union descriptor_tx *tx = q->desc_tx_q + i + 31;
		if ((tx->wb.sta & MOXY_82599_DESC_TX_STA_DD) != MOXY_82599_DESC_TX_STA_DD) {
			break;
		}

		n_ready += 32;
		i = (i + 32) % q->n_desc;
	}
	for (uint32_t k = 0; k < n_ready; k++) {
		struct moxy_82599_tx_pkt *tx_pkt =
			&q->tx_pkts[(q->tx_next_last_dd + k) % q->n_desc];
		idx_bufs[k] = tx_pkt->cookie;
	}

	/* free the buffers; move only by n_freed not n_ready in case of failure*/
	uint32_t n_freed = q->free_buffer(q->tx_free_buffer_argp, n_ready, idx_bufs);

	/* memset at a boundary; you can't memset across a wrap since a ring buffer is a logical
	 * wrap */
	uint32_t first_piece_len =
		q->n_desc - q->tx_next_last_dd; /* min(n_freed, n_desc - last_dd) */
	if (first_piece_len > n_freed)
		first_piece_len = n_freed;

	/* zero out from last -> start of the ring*/
	__builtin_memset(q->desc_tx_q + q->tx_next_last_dd, 0,
			 sizeof(union descriptor_tx) * first_piece_len);
	/* zero out from start -> however much was freed*/
	__builtin_memset(q->desc_tx_q, 0,
			 sizeof(union descriptor_tx) * (n_freed - first_piece_len));

	q->tx_next_last_dd = (q->tx_next_last_dd + n_freed) % q->n_desc;

	/* Sending time! */
	uint32_t n_sent = 0;
	i = q->tx_next;
	uint32_t slots_in_use = (q->tx_next - q->tx_next_last_dd + q->n_desc) % q->n_desc;
	uint32_t free_slots = q->n_desc - 1 - slots_in_use;

	while (n_sent < n && n_sent < free_slots) {
		volatile union descriptor_tx *tx = q->desc_tx_q + i;

		tx->read.dcmd = (tx->read.dcmd) | MOXY_82599_DESC_TX_DCMD_DEXT |
				MOXY_82599_DESC_TX_DCMD_EOP | MOXY_82599_DESC_TX_DCMD_IFCS;

		if ((i & 31) == 31) { /* Group end */
			tx->read.dcmd |= MOXY_82599_DESC_TX_DCMD_RS;
		}

		tx->read.buffer_addr = moxy_to_physmem(to_send[n_sent].data);

		/* Need to figure out the difference here*/
		tx->read.dta_len = to_send[n_sent].len;
		tx->read.paylen = to_send[n_sent].len;

		tx->read.dtyp = 0x03; /* See p. 352 DTYP(4) */

		q->tx_pkts[i] = to_send[n_sent];

		n_sent++;
		i = (i + 1) % q->n_desc;
	}

	q->tx_next = i;

	/* No need to wrap around like RX here-- rx decreased by 1 which required wraparound (0-1 ->
	 * 1023). Here, `i` is already wrapped around and there's no decrease/increase that might
	 * cause something like that*/
	moxy_82599_write(dev, MOXY_82599_TDT(qid), i);

	return (int)n_sent;
}

int moxy_82599_rx_fetch(struct moxy_82599_dev *dev, uint32_t qid, struct moxy_82599_rx_pkt *got,
			uint32_t max)
{
	if (qid >= MOXY_82599_MAX_QUEUES_N) {
		return -ERANGE;
	}

	if (dev->rx_qs[qid].is_used == 0) {
		return -EINVAL;
	}

	struct moxy_82599_rx_queue *q = &dev->rx_qs[qid];

	if (max > MOXY_82599_RX_BURST_MAX)
		max = MOXY_82599_RX_BURST_MAX;

	uint32_t n_ready = 0;
	uint32_t i = q->rx_next;
	while (n_ready < max) {
		volatile union descriptor_rx *rx = q->desc_rx_q + i;
		if (!(rx->wb.ext_status & MOXY_82599_DESC_RX_EXT_STATUS_DD))
			break;

		n_ready++;
		i = (i + 1) % q->n_desc;
	}

	if (n_ready == 0)
		return 0;

	/* Refill slots for the ready packets since they will be fetched out */
	struct moxy_82599_rx_pkt new_bufs[MOXY_82599_RX_BURST_MAX];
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
	// uint32_t last = i == 0 ? q->n_desc - 1 : i - 1;
	moxy_82599_write(dev, MOXY_82599_RDT(qid), (i + q->n_desc - 1) % q->n_desc);

	return n_allocated;
}

int moxy_82599_setup_rx_queue(struct moxy_82599_dev *dev, int qid, uint32_t n_desc,
			      struct moxy_82599_rxq_conf *conf)
{
	if (dev->rx_qs[qid].is_used != 0) {
		moxy_82599_log(
			"moxy-82599: dev %d queue_id=%d already in use; being configured again.",
			dev->device_id, qid);
		return -EALREADY;
	}

	/* Recieve Descriptor Queue Structure Section 7.1.9 */
	/* Allocating a region of memory for the recieve descriptor list */
	union descriptor_rx *desc_rx_q = aligned_alloc(128, sizeof(union descriptor_rx) * n_desc);
	__builtin_memset(desc_rx_q, 0, 16 * n_desc);

	struct moxy_82599_rx_pkt *rx_pkts =
		aligned_alloc(128, sizeof(struct moxy_82599_rx_pkt) * n_desc);

	dev->rx_qs[qid].is_used = 1;
	dev->rx_qs[qid].n_desc = n_desc;
	dev->rx_qs[qid].rx_next = 0;
	dev->rx_qs[qid].desc_rx_q = desc_rx_q;
	dev->rx_qs[qid].rx_pkts = rx_pkts;

	dev->rx_qs[qid].alloc_refill_rx = conf->alloc_refill_rx;
	dev->rx_qs[qid].alloc_refill_rx_argp = conf->alloc_refill_rx_argp;

	uint64_t desc_rx_q_phy = moxy_to_physmem(desc_rx_q);

	for (uint32_t i = 0; i < n_desc; i++) {
		struct moxy_82599_rx_pkt b;
		if (conf->alloc_refill_rx(conf->alloc_refill_rx_argp, 1, &b) != 1) {
			moxy_82599_log("moxy-82599: could not get rx buffer %u for queue %d", i,
				       qid);
			return -ENOMEM;
		}

		rx_pkts[i] = b;
		rx_pkts[i].len = 0;
		desc_rx_q[i].read.packet_buf_addr = moxy_to_physmem(b.data);
		desc_rx_q[i].read.header_buf_addr = 0;
	}

	moxy_82599_write(dev, MOXY_82599_RDBAL(qid), desc_rx_q_phy & ~0x7F);
	moxy_82599_write(dev, MOXY_82599_RDBAH(qid), desc_rx_q_phy >> 32);
	moxy_82599_write(dev, MOXY_82599_RDLEN(qid), (n_desc * 16) & 0xFFFFF);

	moxy_82599_write_flags(dev, MOXY_82599_SRRCTL(qid), MOXY_82599_SRRCTL_BSIZEPACKET, 2);
	moxy_82599_write_flags(dev, MOXY_82599_SRRCTL(qid), MOXY_82599_SRRCTL_DESCTYPE,
			       MOXY_82599_SRRCTL_DESCTYPE_ADV);
	moxy_82599_write_flags(dev, MOXY_82599_SRRCTL(qid), MOXY_82599_SRRCTL_DROP_EN,
			       MOXY_82599_SRRCTL_DROP_EN);

	moxy_82599_write_flags(dev, MOXY_82599_RXDCTL(qid), MOXY_82599_RXDCTL_ENABLE,
			       MOXY_82599_RXDCTL_ENABLE);
	if (moxy_82599_read_flags_wait(dev, MOXY_82599_RXDCTL(qid), MOXY_82599_RXDCTL_ENABLE,
				       MOXY_82599_RXDCTL_ENABLE) < 0) {
		// MLIB_LOG_INFO("moxy-82599: rxdctl failed to read queue enabled bit");
		moxy_82599_log("moxy-82599: rxdctl failed to read queue enabled bit");
		return -1;
	}

	moxy_82599_write_flags(dev, MOXY_82599_RDT(qid), MOXY_82599_RDT_MASK, n_desc - 1);
	if (moxy_82599_read_flags_wait_ex(dev, MOXY_82599_SECRXSTAT, MOXY_82599_SECRXSTAT_SECRX_RDY,
					  MOXY_82599_SECRXSTAT_SECRX_RDY,
					  MOXY_82599_REG_DEFAULT_SLEEP_US, 80) < 0) {
		// MLIB_LOG_INFO("moxy-82599: rxdctl failed to read queue enabled bit");
		moxy_82599_log("moxy-82599: secrxstat could not get ready in time");
		return -1;
	}
	moxy_82599_write_flags(dev, MOXY_82599_DCA_RXCTRL(qid), MOXY_82599_DCA_RXCTRL_BIT_12,
			       ~MOXY_82599_DCA_RXCTRL_BIT_12);

	return 0;
}

int moxy_82599_init_rx(struct moxy_82599_dev *dev)
{
	moxy_82599_write_flags(dev, MOXY_82599_RXCTRL, MOXY_82599_RXCTRL_RXEN,
			       ~MOXY_82599_RXCTRL_RXEN);

	/* Some stuff linux's ixgbe driver did */
	moxy_82599_write_flags(dev, MOXY_82599_RDRXCTL, MOXY_82599_RDRXCTL_RSCFRSTSIZE,
			       ~MOXY_82599_RDRXCTL_RSCFRSTSIZE);
	moxy_82599_write_flags(dev, MOXY_82599_RDRXCTL, MOXY_82599_RDRXCTL_CRC_STRIP,
			       MOXY_82599_RDRXCTL_CRC_STRIP);

	/* Halt the recieve data path */
	moxy_82599_write_flags(dev, MOXY_82599_SECRXCTRL, MOXY_82599_SECRXCTRL_RX_DIS,
			       MOXY_82599_SECRXCTRL_RX_DIS);

	return 0;
}

int moxy_82599_start_rx(struct moxy_82599_dev *dev)
{
	/* Setting FCtrl to allow promiscious mode and broadcast accept */
	moxy_82599_write_flags(dev, MOXY_82599_FCTRL,
			       MOXY_82599_FCTRL_BAM | MOXY_82599_FCTRL_MPE | MOXY_82599_FCTRL_UPE,
			       MOXY_82599_FCTRL_BAM | MOXY_82599_FCTRL_MPE | MOXY_82599_FCTRL_UPE);

	moxy_82599_write_flags(dev, MOXY_82599_RXCTRL, MOXY_82599_RXCTRL_RXEN,
			       MOXY_82599_RXCTRL_RXEN);

	/* Clear the SECRX_DIS flag */
	moxy_82599_write_flags(dev, MOXY_82599_SECRXCTRL, MOXY_82599_SECRXCTRL_RX_DIS,
			       ~MOXY_82599_SECRXCTRL_RX_DIS);
	moxy_82599_write_flags(dev, MOXY_82599_CTRL_EXT, MOXY_82599_CTRL_EXT_NS_DI,
			       MOXY_82599_CTRL_EXT_NS_DI);

	return 0;
}

int moxy_82599_setup_tx_queue(struct moxy_82599_dev *dev, int qid, uint32_t n_desc,
			      struct moxy_82599_txq_conf *conf)
{
	if (dev->tx_qs[qid].is_used != 0) {
		moxy_82599_log(
			"moxy-82599: dev %d queue_id=%d already in use; being configured again.",
			dev->device_id, qid);
	}

	union descriptor_tx *desc_tx_q = aligned_alloc(128, sizeof(*desc_tx_q) * n_desc);
	__builtin_memset(desc_tx_q, 0, sizeof(*desc_tx_q) * n_desc);

	struct moxy_82599_tx_pkt *tx_pkts = calloc(n_desc, sizeof(struct moxy_82599_tx_pkt));

	struct moxy_82599_tx_queue *q = &dev->tx_qs[qid];
	q->is_used = 1;
	q->free_buffer = conf->tx_free_buffer;
	q->tx_free_buffer_argp = conf->tx_free_buffer_argp;

	q->desc_tx_q = desc_tx_q;
	q->n_desc = n_desc;
	q->tx_next = 0;
	q->tx_next_last_dd = 0;
	q->tx_pkts = tx_pkts;

	/* We don't have to create/ask for buffers. The upper-layer creates it when it wants to
	 * transmit*/

	for (int i = 0; i < (int)n_desc; i++) {
		/* Advanced Transmit Data Descriptor Section 7.2.3.2.4 */
		/* Report Status (RS) enables write-back. */
		/* Descriptor Extension (DEXT) indicates advanced format */
		desc_tx_q[i].read.dcmd = (desc_tx_q[i].read.dcmd) | MOXY_82599_DESC_TX_DCMD_DEXT;
	}

	uint64_t desc_tx_q_phy = moxy_to_physmem(desc_tx_q);
	moxy_82599_write(dev, MOXY_82599_TDBAL(qid), desc_tx_q_phy & ~0x7F);
	moxy_82599_write(dev, MOXY_82599_TDBAH(qid), desc_tx_q_phy >> 32);
	moxy_82599_write(dev, MOXY_82599_TDLEN(qid),
			 (n_desc * sizeof(union descriptor_tx)) & 0xFFFFF);

	/* An optimization would probably be using Head Write backs (TDWBAL/TDWBAH) instead of
	 * descriptor write backs */

	moxy_82599_write_flags(dev, MOXY_82599_TDT(qid), MOXY_82599_TDT_MASK, ~MOXY_82599_TDT_MASK);
	moxy_82599_write_flags(dev, MOXY_82599_TDH(qid), MOXY_82599_TDH_MASK, ~MOXY_82599_TDH_MASK);

	moxy_82599_write_flags(dev, MOXY_82599_TXDCTL(qid), MOXY_82599_TXDCTL_PTHRESH, 0x24);
	moxy_82599_write_flags(dev, MOXY_82599_TXDCTL(qid), MOXY_82599_TXDCTL_HTHRESH, 0x4 << 8);
	moxy_82599_write_flags(dev, MOXY_82599_TXDCTL(qid), MOXY_82599_TXDCTL_ENABLE,
			       MOXY_82599_TXDCTL_ENABLE);
	if (moxy_82599_read_flags_wait(dev, MOXY_82599_TXDCTL(qid), MOXY_82599_TXDCTL_ENABLE,
				       MOXY_82599_TXDCTL_ENABLE) < 0) {
		moxy_82599_log("moxy-82599: txdctl failed to read queue enabled bit");
		return -1;
	}

	return 0;
}

int moxy_82599_init_tx(struct moxy_82599_dev *dev)
{
	moxy_82599_write_flags(dev, MOXY_82599_HLREG0, MOXY_82599_HLREG0_RXCRCSTRP,
			       MOXY_82599_HLREG0_RXCRCSTRP);

	moxy_82599_write_flags(dev, MOXY_82599_RTTDCS, MOXY_82599_RTTDCS_ARBDIS,
			       MOXY_82599_RTTDCS_ARBDIS);

	moxy_82599_write(dev, MOXY_82599_DTXMXSZRQ, MOXY_82599_DTXMXSZRQ_MASK);
	moxy_82599_write_flags(dev, MOXY_82599_DMATXCTL, MOXY_82599_DMATXCTL_TE,
			       MOXY_82599_DMATXCTL_TE);

	moxy_82599_write_flags(dev, MOXY_82599_RTTDCS, MOXY_82599_RTTDCS_ARBDIS,
			       ~MOXY_82599_RTTDCS_ARBDIS);

	return 0;
}
int moxy_82599_start_tx(struct moxy_82599_dev *dev)
{
	(void)dev;
	return 0;
}
