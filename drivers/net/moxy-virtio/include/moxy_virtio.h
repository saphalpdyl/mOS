/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_MOXY_VIRTIO_H
#define MOS_MOXY_VIRTIO_H

#include <stddef.h>
#include <stdint.h>

typedef uint16_t m_le16;
typedef uint32_t m_le32;
typedef uint64_t m_le64;

typedef uint16_t m_be16;
typedef uint32_t m_be32;
typedef uint64_t m_be64;

#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
#define m_le16_to_cpu(x) (x)
#define m_le32_to_cpu(x) (x)
#define m_le64_to_cpu(x) (x)
#else
#define m_le16_to_cpu(x) __builtin_bswap16(x)
#define m_le32_to_cpu(x) __builtin_bswap32(x)
#define m_le64_to_cpu(x) __builtin_bswap64(x)
#endif

/* Device Status Field Sec. 2.1 */
#define MOXY_VIRTIO_DEV_STATUS_ACK	   1
#define MOXY_VIRTIO_DEV_STATUS_DRIVER	   2
#define MOXY_VIRTIO_DEV_STATUS_FAILED	   128
#define MOXY_VIRTIO_DEV_STATUS_FEATURES_OK 8
#define MOXY_VIRTIO_DEV_STATUS_DRIVER_OK   4
#define MOXY_VIRTIO_DEV_STATUS_NEEDS_RESET 64 /* Forcibly reset when this is set*/

/* Reserved feature bits Sec. 6 */
#define MOXY_VIRTIO_F_VERSION_1	      32
#define MOXY_VIRTIO_F_ACCESS_PLATFORM 33
#define MOXY_VIRTIO_F_RING_PACKED     34
#define MOXY_VIRTIO_F_IN_ORDER	      35
#define MOXY_VIRTIO_F_ORDER_PLATFORM  36

/* Network feature bits Sec. 5.1.3 */
/* See dependencies in Sec. 5.1.3.1 */
#define MOXY_VIRTIO_NET_F_CSUM		      0
#define MOXY_VIRTIO_NET_F_GUEST_CSUM	      1
#define MOXY_VIRTIO_NET_F_CTRL_GUEST_OFFLOADS 2
#define MOXY_VIRTIO_NET_F_MTU		      3 /* In use */
#define MOXY_VIRTIO_NET_F_MAC		      5 /* In use */
#define MOXY_VIRTIO_NET_F_GUEST_TSO4	      7
#define MOXY_VIRTIO_NET_F_GUEST_TSO6	      8
#define MOXY_VIRTIO_NET_F_GUEST_ECN	      9
#define MOXY_VIRTIO_NET_F_GUEST_UFO	      10
#define MOXY_VIRTIO_NET_F_HOST_TSO4	      11
#define MOXY_VIRTIO_NET_F_HOST_TSO6	      12
#define MOXY_VIRTIO_NET_F_HOST_ECN	      13
#define MOXY_VIRTIO_NET_F_HOST_UFO	      14
#define MOXY_VIRTIO_NET_F_MRG_RXBUF	      15
#define MOXY_VIRTIO_NET_F_STATUS	      16 /* In Use */
#define MOXY_VIRTIO_NET_F_CTRL_VQ	      17 /* Control virtqueue, in use */
#define MOXY_VIRTIO_NET_F_CTRL_RX	      18
#define MOXY_VIRTIO_NET_F_CTRL_VLAN	      19
#define MOXY_VIRTIO_NET_F_GUEST_ANNOUNCE      21
#define MOXY_VIRTIO_NET_F_MQ 22 /* Maybe in use, required for max_virtqueue_pairs to exist */

#define MOXY_VIRTIO_NET_F_CTRL_MAC_ADDR 23
#define MOXY_VIRTIO_NET_F_HOST_USO	56
#define MOXY_VIRTIO_NET_F_HASH_REPORT	57
#define MOXY_VIRTIO_NET_F_GUEST_HDRLEN	59
#define MOXY_VIRTIO_NET_F_RSS		60
#define MOXY_VIRTIO_NET_F_RSC_EXT	61
#define MOXY_VIRTIO_NET_F_STANDBY	62
#define MOXY_VIRTIO_NET_F_SPEED_DUPLEX	63 /* Device speed in Mbps; duplex=0x01 for full duplex */

struct moxy_pvirtq_desc {
	/* Buffer Address. */
	m_le64 addr;
	/* Buffer Length. */
	m_le32 len;
	/* Buffer ID. */
	m_le16 id;

#define MOXY_VIRTQ_DESC_F_AVAIL (1 << 7)
#define MOXY_VIRTQ_DESC_F_USED	(1 << 15)
	/* The flags depending on descriptor type as indicated above. */
	m_le16 flags;
};

#define MOXY_PVIRTQ_EVENT_SUP_DESC_OFF_u16(desc)  (desc & 0x7FFF)
#define MOXY_PVIRTQ_EVENT_SUP_DESC_WRAP_u16(desc) (desc >> 15)

#define MOXY_PVIRTQ_EVENT_SUP_FLAGS_u16(flags) (flags & 0x3)
struct moxy_pvirtq_event_sup {
	m_le16 desc;
	m_le16 flags;
};

/* PCI Configuration Capabilities Sec. 4.1.4*/

struct virtio_pci_cap {
	uint8_t cap_id_vendor; /* Generic PCI field: PCI_CAP_ID_VNDR */
	uint8_t cap_next;      /* Generic PCI field: next ptr. */
	uint8_t cap_len;       /* Generic PCI field: capability length */

	/* Common configuration */
#define MOXY_VIRTIO_PCI_CAP_COMMON_CFG 1
	/* Notifications */
#define MOXY_VIRTIO_PCI_CAP_NOTIFY_CFG 2
	/* ISR Status */
#define MOXY_VIRTIO_PCI_CAP_ISR_CFG 3
	/* Device specific configuration */
#define MOXY_VIRTIO_PCI_CAP_DEVICE_CFG 4
	/* PCI configuration access */
#define MOXY_VIRTIO_PCI_CAP_PCI_CFG 5
	/* Shared memory region */
#define MOXY_VIRTIO_PCI_CAP_SHARED_MEMORY_CFG 8
	/* Vendor-specific data */
#define MOXY_VIRTIO_PCI_CAP_VENDOR_CFG 9
	uint8_t cfg_type; /* Identifies the structure. */

	uint8_t bar;	    /* Where to find it. */
	uint8_t id;	    /* Multiple capabilities of the same type */
	uint8_t padding[2]; /* Pad to full dword. */
	m_le32 offset;	    /* Offset within bar. */
	m_le32 length;	    /* Length of the structure, in bytes. */
};

struct moxy_virtio_pci_common_cfg {
	/* About the whole device. */
	m_le32 device_feature_select; /* read-write */
	m_le32 device_feature;	      /* read-only for driver */
	m_le32 driver_feature_select; /* read-write */
	m_le32 driver_feature;	      /* read-write */
	m_le16 config_msix_vector;    /* read-write */
	m_le16 num_queues;	      /* read-only for driver */
	uint8_t device_status;	      /* read-write */
	uint8_t config_generation;    /* read-only for driver */
	/* About a specific virtqueue. */
	m_le16 queue_select;	  /* read-write */
	m_le16 queue_size;	  /* read-write */
	m_le16 queue_msix_vector; /* read-write */
	m_le16 queue_enable;	  /* read-write */
	m_le16 queue_notify_off;  /* read-only for driver */
	m_le64 queue_desc;	  /* read-write */
	m_le64 queue_driver;	  /* read-write */
	m_le64 queue_device;	  /* read-write */
	m_le16 queue_notify_data; /* read-only for driver */
	m_le16 queue_reset;	  /* read-write */
};

struct moxy_virtio_pci_notify_cap {
	struct virtio_pci_cap cap;
	m_le32 notify_off_multiplier; /* Multiplier for queue_notify_off. */
};

/* Device Configuration Layout Sec. 5.1.4 */
/* Two read-only bits defined for status field which only exists if MOXY_VIRTIO_NET_F_STATUS i set*/
#define MOXY_VIRTIO_NET_S_LINK_UP  1
#define MOXY_VIRTIO_NET_S_ANNOUNCE 2

struct moxy_virtio_config {
	uint8_t mac[6];		    /* Requires F_MAC */
	m_le16 status;		    /* Requires F_STATUS */
	m_le16 max_virtqueue_pairs; /* Requires F_MQ or F_RSS */
	m_le16 mtu;		    /* Requires F_MTU */
	m_le32 speed;		    /* Requires F_SPEED_DUPLEX */
	uint8_t duplex;		    /* Requires F_SPEED_DUPLEX */
	uint8_t rss_max_key_size;
	m_le16 rss_max_indirection_table_length;
	m_le32 supported_hash_types;
};

struct moxy_virtio_dev {
	uint8_t mac[6];
	m_le16 mtu;

	m_le16 device_id;
	m_le16 vendor_id;

	volatile struct moxy_virtio_config *dev_config;

	volatile struct moxy_virtio_pci_common_cfg *common_cfg;
	volatile uint8_t *isr_cap;

	volatile uint8_t *notify_base;
	m_le32 notify_off_multiplier;
};

#endif // MOS_MOXY_VIRTIO_H
