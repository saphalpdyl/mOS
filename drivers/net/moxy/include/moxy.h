/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_MOXY_H
#define MOS_MOXY_H

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>

#define MOXY_MAX_DEVS_N	  8
#define MOXY_MAX_QUEUES_N 32

#define MOXY_REG_MAX_WAIT_N	  10
#define MOXY_REG_DEFAULT_SLEEP_US 10000

#define MOXY_HWADDR_SIZE_BYTES 6

#define MOXY_MASK_32_HI 0xFFFF0000
#define MOXY_MASK_32_LO 0x0000FFFF

#define MOXY_PCI_CLASS_NIC 0x020000

/* EEPROM/Flash Registers Section 8.2.3.2 */
#define MOXY_EEC	 0x10010
#define MOXY_EEC_AUTO_RD 0x00000200 /* 1b when done */

/*======================================================================*/
/* Auto Negotiation Control Register Section 8.2.3.22.19*/
#define MOXY_AUTOC 0x042A0

#define MOXY_AUTOC_LMS		0xE000
#define MOXY_AUTOC_LM_GBE_NOK_1 0x0000 /* 1 GbE link (no backplane auto-negotiation). */
#define MOXY_AUTOC_LM_GBE_KX4_10 \
	0x2000 /* 10 GbE parallel link (KX4 – no backplane auto-negotiation). */
#define MOXY_AUTOC_LM_GBE_CL37_1 \
	0x4000 /*1 GbE link with clause 37 auto-negotiation enable (BX interface). */
#define MOXY_AUTOC_LM_GBE_NOK_SFI_10 \
	0x6000 /* 10 GbE serial link (SFI – no backplane auto-negotiation). */

#define MOXY_AUTOC_10G_PMA_PMD_PARALLEL	     0x180
#define MOXY_AUTOC_10G_PMA_PMD_PARALLEL_XAUI 0x000
#define MOXY_AUTOC_10G_PMA_PMD_PARALLEL_KX4  0x080
#define MOXY_AUTOC_10G_PMA_PMD_PARALLEL_CX4  0x100

#define MOXY_AUTOC_RESTART_AN 0x1000

/* Auto Negotiation Control Register 2 Section 8.2.3.22.22*/
#define MOXY_AUTOC2 0x042A8

#define MOXY_AUTOC2_10G_PMA_PMD_SERIAL	   0x30000
#define MOXY_AUTOC2_10G_PMA_PMD_SERIAL_KR  0x00000
#define MOXY_AUTOC2_10G_PMA_PMD_SERIAL_SFI 0x20000

/*======================================================================*/

/* Link Status Register Section 8.2.3.22.20 */
#define MOXY_LINKS 0x042A4

#define MOXY_LINKS_LINK_SPEED	      0x30000000
#define MOXY_LINKS_LINK_SPEED_MBE_100 0x10000000
#define MOXY_LINKS_LINK_SPEED_GBE_1   0x20000000
#define MOXY_LINKS_LINK_SPEED_GBE_10  0x30000000

#define MOXY_LINKS_LINK_UP 0x40000000

/* Interrupts Section 8.2.3.5*/
#define MOXY_EIMC	       0x00888
#define MOXY_EIMC_INTRMASK_ALL 0x7FFFFFFF
#define MOXY_EIAC	       0x00810

/* CTRL Section 8.2.3.1.1 */
#define MOXY_CTRL      0x0000
#define MOXY_CTRL_RST  (1u << 26)
#define MOXY_CTRL_LRST (1u << 3)

/* Extended Device Control Register 8.2.3.1.3 */
#define MOXY_CTRL_EXT	    0x00018
#define MOXY_CTRL_EXT_NS_DI 0x00010000

/* Recieve Address Section 8.2.3.7.8/9*/
#define MOXY_RAL(n) (0x0A200 + (8 * (n)))
#define MOXY_RAH(n) (0x0A204 + (8 * (n)))

/*======================================================================*/
/* Recieve DMA Registers Section 8.2.3.8 */
#define MOXY_RDBAL(n) (0x01000 + 0x40 * (n))
#define MOXY_RDBAH(n) (0x01004 + 0x40 * (n))
#define MOXY_RDLEN(n) (0x01008 + 0x40 * (n))
#define MOXY_RDH(n)   (0x01010 + 0x40 * (n))
#define MOXY_RDH_MASK 0xFFFF
#define MOXY_RDT(n)   (0x01018 + 0x40 * (n))
#define MOXY_RDT_MASK 0xFFFF

#define MOXY_RXDCTL(n)	   (0x01028 + 0x40 * (n))
#define MOXY_RXDCTL_ENABLE 0x02000000

#define MOXY_SRRCTL(n)		(0x01014 + 0x40 * (n))
#define MOXY_SRRCTL_BSIZEPACKET 0x1F

#define MOXY_SRRCTL_DESCTYPE	    0x0E000000
#define MOXY_SRRCTL_DESCTYPE_LEGACY 0x0
#define MOXY_SRRCTL_DESCTYPE_ADV    0x02000000

#define MOXY_SRRCTL_DROP_EN 0x10000000 /* Set to 1b to drop non-fitting packets */

/* Recieve DMA Control Register Section 8.2.3.8.8 */
#define MOXY_RDRXCTL		 0x02F00
#define MOXY_RDRXCTL_DMAIDONE	 0x00000008 /* 1b when done */
#define MOXY_RDRXCTL_RSCFRSTSIZE 0x003E0000 /* Must set to 0x0 */
#define MOXY_RDRXCTL_CRC_STRIP	 0x1

/* DCA Registers Section 8.2.3.11 */
#define MOXY_DCA_RXCTRL(n)     (0x0100C + 0x40 * (n))
#define MOXY_DCA_RXCTRL_BIT_12 0x00001000

/* Security Rx Status Section 8.2.3.12.6 */ /* RO */
#define MOXY_SECRXSTAT		     0x08D04
#define MOXY_SECRXSTAT_SECRX_RDY     0x1
#define MOXY_SECRXSTAT_SECRX_OFF_SID 0x2
#define MOXY_SECRXSTAT_ECC_RXERR     0x3

/* Security Rx Control Section 8.2.3.12.5 */
#define MOXY_SECRXCTRL		 0x08D00
#define MOXY_SECRXCTRL_SECRX_DIS 0x1
#define MOXY_SECRXCTRL_RX_DIS	 0x2

/* Recieve Control Register Section 8.2.3.8.10 */
#define MOXY_RXCTRL	 0x03000
#define MOXY_RXCTRL_RXEN 0x1

/* RX Statistic Registers Section 8.2.3.23 */ /* Read straight, no flags */
#define MOXY_GPRC    0x04074
#define MOXY_BPRC    0x04078
#define MOXY_PRC1522 0x04070
#define MOXY_RLEC    0x04040
#define MOXY_RXMPC   0x03FA0
#define MOXY_TPR     0x040D0
#define MOXY_QPRC(n) (0x01030 + 0x40 * (n))
#define MOXY_CRCERRS 0x04000
#define MOXY_ILLERRC 0x04004
#define MOXY_ERRBC   0x04008
#define MOXY_MPRC    0x0407C
#define MOXY_RUC     0x040A4
#define MOXY_RFC     0x040A8
#define MOXY_ROC     0x040AC
#define MOXY_RJC     0x040B0
#define MOXY_MNGPRC  0x040B4
#define MOXY_MNGPDC  0x040B8
#define MOXY_RXNFGPC 0x041B0
#define MOXY_RXDGPC  0x02F50

/* Filter Control Section 8.2.3.7.1 */
#define MOXY_FCTRL     0x05080
#define MOXY_FCTRL_SBP 0x2
#define MOXY_FCTRL_MPE 0x100
#define MOXY_FCTRL_UPE 0x200
#define MOXY_FCTRL_BAM 0x400

#define MOXY_DESC_RX_EXT_STATUS_DD    0x1
#define MOXY_DESC_RX_EXT_STATUS_EOP   0x2
#define MOXY_DESC_RX_EXT_STATUS_RSV   0xC
#define MOXY_DESC_RX_EXT_STATUS_NEXTP 0xFFFF0

/*======================================================================*/

#define __moxy_always_inline inline __attribute__((__always_inline__))

typedef uint8_t moxy_mac_t[MOXY_HWADDR_SIZE_BYTES];

/* This acts as the metadata and the payload container for bring in new buffers and describing
 * existing ones */
#define MOXY_RX_BURST_MAX 256

struct moxy_rx_pkt {
	void *data;
	uint32_t cookie; /* upper-layer specific data; for mOS its the buf_idx */
	uint16_t len;	 /* Only populated after the descriptor is read */
};

typedef int (*moxy_alloc_refill)(void *argp, uint32_t requested_count,
				 struct moxy_rx_pkt *buf_idxs);

struct moxy_rx_queue {
	uint8_t is_used;
	uint32_t n_desc; /* Ring buffer size */
	uint32_t rx_next;

	/* These two MUST be the same size rx_pkt is what gets returned to rx() */
	struct moxy_rx_pkt *rx_pkts;
	union descriptor_rx *desc_rx_q;

	moxy_alloc_refill alloc_refill_rx;
	void *alloc_refill_rx_argp;
};

struct moxy_dev {
	uint8_t *regs;

	struct moxy_rx_queue rx_qs[MOXY_MAX_QUEUES_N];

	uint16_t device_id;
	uint16_t vendor_id;
};

/* implemented by the platform glue */
void moxy_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
int moxy_init(struct moxy_dev *dev);
int moxy_get_hwaddr(struct moxy_dev *dev, moxy_mac_t hwaddr);
uint64_t moxy_to_physmem(void *p);
void moxy_dump(struct moxy_dev *dev);

static __moxy_always_inline uint32_t moxy_read(struct moxy_dev *dev, uint32_t reg)
{
	__asm__ volatile("" : : : "memory");
	return *(volatile uint32_t *)(dev->regs + reg);
}

static __moxy_always_inline void moxy_write(struct moxy_dev *dev, uint32_t reg, uint32_t value)
{
	__asm__ volatile("" : : : "memory");
	*((volatile uint32_t *)(dev->regs + reg)) = value;
}

static __moxy_always_inline uint32_t moxy_read_flags(struct moxy_dev *dev, uint32_t reg,
						     uint32_t flags)
{
	return moxy_read(dev, reg) & flags;
}

static __moxy_always_inline void moxy_write_flags(struct moxy_dev *dev, uint32_t reg,
						  uint32_t flags, uint32_t value)
{
	moxy_write(dev, reg, (moxy_read(dev, reg) & ~flags) | (flags & value));
}

static __moxy_always_inline void moxy_clear_flags(struct moxy_dev *dev, int reg, uint32_t flags)
{
	moxy_write(dev, reg, moxy_read(dev, reg) & ~flags);
}

int moxy_read_flags_wait(struct moxy_dev *dev, uint32_t reg, uint32_t flags, uint32_t eq__);
int moxy_read_flags_wait_ex(struct moxy_dev *dev, uint32_t reg, uint32_t flags, uint32_t eq__,
			    uint32_t override_sleep_us__, uint32_t override_counter_max__);

/* Advanced Receive Descriptor-- Write back format Section 7.1.6.2*/
union descriptor_rx {
	struct {
		uint64_t packet_buf_addr;
		uint64_t header_buf_addr;
	} read;

	struct __attribute__((packed)) {
		uint8_t rss_type : 4;
		uint16_t packet_type : 13;
		uint8_t rsc_pkt_count : 4;
		uint16_t hdr_len : 10;
		uint8_t split_hdr : 1;

		uint32_t rss_hash;
		uint32_t ext_status : 20;
		uint32_t ext_error : 12;
		uint16_t pkt_len;
		uint16_t vlan_tag;
	} wb; /* Write back*/
};

_Static_assert(sizeof(union descriptor_rx) == 16, "bad RX descriptor size");

struct moxy_rxq_conf {
	moxy_alloc_refill alloc_refill_rx;
	void *alloc_refill_rx_argp;
};

int moxy_rx_fetch(struct moxy_dev *dev, uint32_t qid, struct moxy_rx_pkt *got, uint32_t max);

int moxy_init_rx(struct moxy_dev *dev);
int moxy_setup_rx_queue(struct moxy_dev *dev, int qid, uint32_t n_desc, struct moxy_rxq_conf *conf);
int moxy_start_rx(struct moxy_dev *dev);

#endif // MOS_MOXY_H
