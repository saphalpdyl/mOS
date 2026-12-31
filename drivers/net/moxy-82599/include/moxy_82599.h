/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_MOXY_82599_H
#define MOS_MOXY_82599_H

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>

#define MOXY_82599_MAX_DEVS_N	  8
#define MOXY_82599_MAX_QUEUES_N 32

#define MOXY_82599_REG_MAX_WAIT_N	  10
#define MOXY_82599_REG_DEFAULT_SLEEP_US 10000

#define MOXY_82599_HWADDR_SIZE_BYTES 6

#define MOXY_82599_MASK_32_HI 0xFFFF0000
#define MOXY_82599_MASK_32_LO 0x0000FFFF

#define MOXY_82599_PCI_CLASS_NIC 0x020000

/* EEPROM/Flash Registers Section 8.2.3.2 */
#define MOXY_82599_EEC	 0x10010
#define MOXY_82599_EEC_AUTO_RD 0x00000200 /* 1b when done */

/*======================================================================*/
/* Auto Negotiation Control Register Section 8.2.3.22.19*/
#define MOXY_82599_AUTOC 0x042A0

#define MOXY_82599_AUTOC_LMS		0xE000
#define MOXY_82599_AUTOC_LM_GBE_NOK_1 0x0000 /* 1 GbE link (no backplane auto-negotiation). */
#define MOXY_82599_AUTOC_LM_GBE_KX4_10 \
	0x2000 /* 10 GbE parallel link (KX4 – no backplane auto-negotiation). */
#define MOXY_82599_AUTOC_LM_GBE_CL37_1 \
	0x4000 /*1 GbE link with clause 37 auto-negotiation enable (BX interface). */
#define MOXY_82599_AUTOC_LM_GBE_NOK_SFI_10 \
	0x6000 /* 10 GbE serial link (SFI – no backplane auto-negotiation). */

#define MOXY_82599_AUTOC_10G_PMA_PMD_PARALLEL	     0x180
#define MOXY_82599_AUTOC_10G_PMA_PMD_PARALLEL_XAUI 0x000
#define MOXY_82599_AUTOC_10G_PMA_PMD_PARALLEL_KX4  0x080
#define MOXY_82599_AUTOC_10G_PMA_PMD_PARALLEL_CX4  0x100

#define MOXY_82599_AUTOC_RESTART_AN 0x1000

/* Auto Negotiation Control Register 2 Section 8.2.3.22.22*/
#define MOXY_82599_AUTOC2 0x042A8

#define MOXY_82599_AUTOC2_10G_PMA_PMD_SERIAL	   0x30000
#define MOXY_82599_AUTOC2_10G_PMA_PMD_SERIAL_KR  0x00000
#define MOXY_82599_AUTOC2_10G_PMA_PMD_SERIAL_SFI 0x20000

/*======================================================================*/

/* Link Status Register Section 8.2.3.22.20 */
#define MOXY_82599_LINKS 0x042A4

#define MOXY_82599_LINKS_LINK_SPEED	      0x30000000
#define MOXY_82599_LINKS_LINK_SPEED_MBE_100 0x10000000
#define MOXY_82599_LINKS_LINK_SPEED_GBE_1   0x20000000
#define MOXY_82599_LINKS_LINK_SPEED_GBE_10  0x30000000

#define MOXY_82599_LINKS_LINK_UP 0x40000000

/* Interrupts Section 8.2.3.5*/
#define MOXY_82599_EIMC	       0x00888
#define MOXY_82599_EIMC_INTRMASK_ALL 0x7FFFFFFF
#define MOXY_82599_EIAC	       0x00810

/* CTRL Section 8.2.3.1.1 */
#define MOXY_82599_CTRL      0x0000
#define MOXY_82599_CTRL_RST  (1u << 26)
#define MOXY_82599_CTRL_LRST (1u << 3)

/* Extended Device Control Register 8.2.3.1.3 */
#define MOXY_82599_CTRL_EXT	    0x00018
#define MOXY_82599_CTRL_EXT_NS_DI 0x00010000

/* Recieve Address Section 8.2.3.7.8/9*/
#define MOXY_82599_RAL(n) (0x0A200 + (8 * (n)))
#define MOXY_82599_RAH(n) (0x0A204 + (8 * (n)))

/*======================================================================*/
/* Recieve DMA Registers Section 8.2.3.8 */
#define MOXY_82599_RDBAL(n) (0x01000 + 0x40 * (n))
#define MOXY_82599_RDBAH(n) (0x01004 + 0x40 * (n))
#define MOXY_82599_RDLEN(n) (0x01008 + 0x40 * (n))
#define MOXY_82599_RDH(n)   (0x01010 + 0x40 * (n))
#define MOXY_82599_RDH_MASK 0xFFFF
#define MOXY_82599_RDT(n)   (0x01018 + 0x40 * (n))
#define MOXY_82599_RDT_MASK 0xFFFF

#define MOXY_82599_RXDCTL(n)	   (0x01028 + 0x40 * (n))
#define MOXY_82599_RXDCTL_ENABLE 0x02000000

#define MOXY_82599_SRRCTL(n)		(0x01014 + 0x40 * (n))
#define MOXY_82599_SRRCTL_BSIZEPACKET 0x1F

#define MOXY_82599_SRRCTL_DESCTYPE	    0x0E000000
#define MOXY_82599_SRRCTL_DESCTYPE_LEGACY 0x0
#define MOXY_82599_SRRCTL_DESCTYPE_ADV    0x02000000

#define MOXY_82599_SRRCTL_DROP_EN 0x10000000 /* Set to 1b to drop non-fitting packets */

/* Recieve DMA Control Register Section 8.2.3.8.8 */
#define MOXY_82599_RDRXCTL		 0x02F00
#define MOXY_82599_RDRXCTL_DMAIDONE	 0x00000008 /* 1b when done */
#define MOXY_82599_RDRXCTL_RSCFRSTSIZE 0x003E0000 /* Must set to 0x0 */
#define MOXY_82599_RDRXCTL_CRC_STRIP	 0x1

/* DCA Registers Section 8.2.3.11 */
#define MOXY_82599_DCA_RXCTRL(n)     (0x0100C + 0x40 * (n))
#define MOXY_82599_DCA_RXCTRL_BIT_12 0x00001000

/* Security Rx Status Section 8.2.3.12.6 */ /* RO */
#define MOXY_82599_SECRXSTAT		     0x08D04
#define MOXY_82599_SECRXSTAT_SECRX_RDY     0x1
#define MOXY_82599_SECRXSTAT_SECRX_OFF_SID 0x2
#define MOXY_82599_SECRXSTAT_ECC_RXERR     0x3

/* Security Rx Control Section 8.2.3.12.5 */
#define MOXY_82599_SECRXCTRL		 0x08D00
#define MOXY_82599_SECRXCTRL_SECRX_DIS 0x1
#define MOXY_82599_SECRXCTRL_RX_DIS	 0x2

/* Recieve Control Register Section 8.2.3.8.10 */
#define MOXY_82599_RXCTRL	 0x03000
#define MOXY_82599_RXCTRL_RXEN 0x1

/* RX Statistic Registers Section 8.2.3.23 */ /* Read straight, no flags */
#define MOXY_82599_GPRC    0x04074
#define MOXY_82599_GORCL   0x04088 /* rx bytes DA..CRC, low 32; read before GORCH */
#define MOXY_82599_GORCH   0x0408C /* high 4 bits */
#define MOXY_82599_BPRC    0x04078
#define MOXY_82599_PRC1522 0x04070
#define MOXY_82599_RLEC    0x04040
#define MOXY_82599_RXMPC   0x03FA0
#define MOXY_82599_TPR     0x040D0
#define MOXY_82599_QPRC(n) (0x01030 + 0x40 * (n))
#define MOXY_82599_QPRDC(n) (0x01430 + 0x40 * (n))
#define MOXY_82599_CRCERRS 0x04000
#define MOXY_82599_ILLERRC 0x04004
#define MOXY_82599_ERRBC   0x04008
#define MOXY_82599_MPRC    0x0407C

/* TX Statistic Registers Section 8.2.3.23 */
#define MOXY_82599_GPTC    0x04080
#define MOXY_82599_QPTC(n) (0x08680 + 0x4 * (n))
#define MOXY_82599_RUC     0x040A4
#define MOXY_82599_RFC     0x040A8
#define MOXY_82599_ROC     0x040AC
#define MOXY_82599_RJC     0x040B0
#define MOXY_82599_MNGPRC  0x040B4
#define MOXY_82599_MNGPDC  0x040B8
#define MOXY_82599_RXNFGPC 0x041B0
#define MOXY_82599_RXDGPC  0x02F50

/* Filter Control Section 8.2.3.7.1 */
#define MOXY_82599_FCTRL     0x05080
#define MOXY_82599_FCTRL_SBP 0x2
#define MOXY_82599_FCTRL_MPE 0x100
#define MOXY_82599_FCTRL_UPE 0x200
#define MOXY_82599_FCTRL_BAM 0x400

#define MOXY_82599_DESC_RX_EXT_STATUS_DD    0x1
#define MOXY_82599_DESC_RX_EXT_STATUS_EOP   0x2
#define MOXY_82599_DESC_RX_EXT_STATUS_RSV   0xC
#define MOXY_82599_DESC_RX_EXT_STATUS_NEXTP 0xFFFF0

/*======================================================================*/

/*======================================================================*/

/* MAC Core Control 0 Register Section 8.2.3.22.8 */
#define MOXY_82599_HLREG0		 0x04240
#define MOXY_82599_HLREG0_RXCRCSTRP	 0x2
#define MOXY_82599_HLREG0_TXPADEN	 0x400
#define MOXY_82599_HLREG0_LPBK	 0x8000
#define MOXY_82599_HLREG0_MDCSPD	 0x10000
#define MOXY_82599_HLREG0_CONTMDC	 0x20000
#define MOXY_82599_HLREG0_PREPEND	 0xF00000
#define MOXY_82599_HLREG0_RXLNGTHERREN 0x8000000
#define MOXY_82599_HLREG0_RXPADSTRIPEN 0x10000000

/* DMA Tx Control Section 8.2.3.9.2 */
#define MOXY_82599_DMATXCTL	 0x04A80
#define MOXY_82599_DMATXCTL_TE 0x1

#define MOXY_82599_DTXTCPFLGH 0x04A8C
#define MOXY_82599_DTXTCPFLGL 0x04A88

/* DCB Transmit Descriptor Plan Control and Status Section 8.2.3.10.2 */
#define MOXY_82599_RTTDCS	    0x04900
#define MOXY_82599_RTTDCS_TDPAC   0x1
#define MOXY_82599_RTTDCS_VMPAC   0x2
#define MOXY_82599_RTTDCS_ARBDIS  0x40
#define MOXY_82599_RTTDCS_LTTDESC 0xE0000

/* Transmit Registers Section 8.2.3.9 */
#define MOXY_82599_TDBAL(n) (0x06000 + 0x40 * (n))
#define MOXY_82599_TDBAH(n) (0x06004 + 0x40 * (n))
#define MOXY_82599_TDLEN(n) (0x06008 + 0x40 * (n))
#define MOXY_82599_TDH(n)   (0x06010 + 0x40 * (n))
#define MOXY_82599_TDH_MASK 0xFFFF
#define MOXY_82599_TDT(n)   (0x06018 + 0x40 * (n))
#define MOXY_82599_TDT_MASK 0xFFFF

#define MOXY_82599_TXDCTL(n)	    (0x06028 + 0x40 * (n))
#define MOXY_82599_TXDCTL_PTHRESH 0x7F
#define MOXY_82599_TXDCTL_HTHRESH 0x7F00
#define MOXY_82599_TXDCTL_WTHRESH 0x7F0000
#define MOXY_82599_TXDCTL_ENABLE  0x2000000
#define MOXY_82599_TXDCTL_SWFLSH  0x4000000

#define MOXY_82599_TDWBAL(n)	       (0x06038 + 0x40 * (n))
#define MOXY_82599_TDWBAL_HEAD_WB_EN 0x1
#define MOXY_82599_TDWBAL_HEADWB_LOW 0xFFFFFFFC

#define MOXY_82599_TDWBAH(n) (0x0603C + 0x40 * (n))

#define MOXY_82599_TXPBSIZE(n)   (0x0CC00 + 0x40 * (n)) /* Units of KB */
#define MOXY_82599_TXPBSIZE_SIZE 0xFFC00

#define MOXY_82599_DTXMXSZRQ	    0x08100
#define MOXY_82599_DTXMXSZRQ_MASK 0xFFF

/*======================================================================*/

#define __moxy_always_inline inline __attribute__((__always_inline__))

typedef uint8_t moxy_82599_mac_t[MOXY_82599_HWADDR_SIZE_BYTES];

/* This acts as the metadata and the payload container for bring in new buffers and describing
 * existing ones */
#define MOXY_82599_RX_BURST_MAX 256
#define MOXY_82599_TX_BURST_MAX 256

struct moxy_82599_rx_pkt {
	void *data;
	uint32_t cookie; /* upper-layer specific data; for mOS its the buf_idx */
	uint16_t len;	 /* Only populated after the descriptor is read */
};

struct moxy_82599_tx_pkt {
	void *data;
	uint32_t cookie; /* Used to derive buf_id after write back to free */
	uint32_t len;
};

typedef int (*moxy_82599_alloc_refill_t)(void *argp, uint32_t requested_count,
				   struct moxy_82599_rx_pkt *rx_pkts);

typedef int (*moxy_82599_tx_free_buffer_t)(void *argp, uint32_t requested_count, void *tx_pkts_idx);

struct moxy_82599_rx_queue {
	uint8_t is_used;
	uint32_t n_desc; /* Ring buffer size */
	uint32_t rx_next;

	/* These two MUST be the same size rx_pkt is what gets returned to rx() */
	struct moxy_82599_rx_pkt *rx_pkts;
	union descriptor_rx *desc_rx_q;

	moxy_82599_alloc_refill_t alloc_refill_rx;
	void *alloc_refill_rx_argp;
};

struct moxy_82599_tx_queue {
	uint8_t is_used;
	uint32_t n_desc;
	uint32_t tx_next;
	uint32_t tx_next_last_dd; /* The last DD=0 that we know of; oldest slot yet to be freed */

	struct moxy_82599_tx_pkt *tx_pkts;
	union descriptor_tx *desc_tx_q;

	moxy_82599_tx_free_buffer_t free_buffer;
	void *tx_free_buffer_argp;
};

struct moxy_82599_dev {
	uint8_t *regs;

	struct moxy_82599_rx_queue rx_qs[MOXY_82599_MAX_QUEUES_N];
	struct moxy_82599_tx_queue tx_qs[MOXY_82599_MAX_QUEUES_N];

	uint16_t device_id;
	uint16_t vendor_id;
};

/* implemented by the platform glue */
void moxy_82599_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
int moxy_82599_init(struct moxy_82599_dev *dev);
int moxy_82599_get_hwaddr(struct moxy_82599_dev *dev, moxy_82599_mac_t hwaddr);
uint64_t moxy_82599_to_physmem(void *p);
void moxy_82599_dump(struct moxy_82599_dev *dev);

static __moxy_always_inline uint32_t moxy_82599_read(struct moxy_82599_dev *dev, uint32_t reg)
{
	__asm__ volatile("" : : : "memory");
	return *(volatile uint32_t *)(dev->regs + reg);
}

static __moxy_always_inline void moxy_82599_write(struct moxy_82599_dev *dev, uint32_t reg, uint32_t value)
{
	__asm__ volatile("" : : : "memory");
	*((volatile uint32_t *)(dev->regs + reg)) = value;
}

static __moxy_always_inline uint32_t moxy_82599_read_flags(struct moxy_82599_dev *dev, uint32_t reg,
						     uint32_t flags)
{
	return moxy_82599_read(dev, reg) & flags;
}

static __moxy_always_inline void moxy_82599_write_flags(struct moxy_82599_dev *dev, uint32_t reg,
						  uint32_t flags, uint32_t value)
{
	moxy_82599_write(dev, reg, (moxy_82599_read(dev, reg) & ~flags) | (flags & value));
}

static __moxy_always_inline void moxy_82599_clear_flags(struct moxy_82599_dev *dev, int reg, uint32_t flags)
{
	moxy_82599_write(dev, reg, moxy_82599_read(dev, reg) & ~flags);
}

int moxy_82599_read_flags_wait(struct moxy_82599_dev *dev, uint32_t reg, uint32_t flags, uint32_t eq__);
int moxy_82599_read_flags_wait_ex(struct moxy_82599_dev *dev, uint32_t reg, uint32_t flags, uint32_t eq__,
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

/* Advanced Transmit Descriptor Section 7.2.3.2.4 */
#define MOXY_82599_DESC_TX_DCMD_RS   0x08
#define MOXY_82599_DESC_TX_DCMD_DEXT 0x20
#define MOXY_82599_DESC_TX_DCMD_EOP  0x1
#define MOXY_82599_DESC_TX_DCMD_IFCS 0x2

#define MOXY_82599_DESC_TX_STA_DD 0x1

union descriptor_tx {
	struct __attribute__((packed)) {
		uint64_t buffer_addr;
		uint16_t dta_len;
		uint8_t rsv : 2;
		uint8_t mac : 2;
		uint8_t dtyp : 4;
		uint8_t dcmd; /* MOXY_82599_DESC_TX_DCMD_* */
		uint8_t sta : 4;
		uint8_t idx : 3;
		uint8_t cc : 1;
		uint8_t popts : 6;
		uint32_t paylen : 18;
	} read;

	struct __attribute__((packed)) {
		uint64_t _rsv;
		uint32_t _rsv_;
		uint8_t sta : 4;
		uint32_t _rsv__ : 28;
	} wb;
};

_Static_assert(sizeof(union descriptor_rx) == 16, "bad RX descriptor size");
_Static_assert(sizeof(union descriptor_tx) == 16, "bad TX descriptor size");

struct moxy_82599_rxq_conf {
	moxy_82599_alloc_refill_t alloc_refill_rx;
	void *alloc_refill_rx_argp;
};

struct moxy_82599_txq_conf {
	moxy_82599_tx_free_buffer_t tx_free_buffer;
	void *tx_free_buffer_argp;
};

int moxy_82599_rx_fetch(struct moxy_82599_dev *dev, uint32_t qid, struct moxy_82599_rx_pkt *got, uint32_t max);
int moxy_82599_tx_send(struct moxy_82599_dev *dev, uint32_t qid, struct moxy_82599_tx_pkt *to_send, uint32_t n);

int moxy_82599_init_rx(struct moxy_82599_dev *dev);
int moxy_82599_setup_rx_queue(struct moxy_82599_dev *dev, int qid, uint32_t n_desc, struct moxy_82599_rxq_conf *conf);
int moxy_82599_start_rx(struct moxy_82599_dev *dev);

int moxy_82599_init_tx(struct moxy_82599_dev *dev);
int moxy_82599_setup_tx_queue(struct moxy_82599_dev *dev, int qid, uint32_t n_desc, struct moxy_82599_txq_conf *conf);
int moxy_82599_start_tx(struct moxy_82599_dev *dev);

#endif // MOS_MOXY_82599_H
