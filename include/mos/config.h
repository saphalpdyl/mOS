/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_CONFIG_H
#define MOS_CONFIG_H

struct mio_pcap_rx_config {
	const char *pcap_file_path;
};

struct mio_pcap_tx_config {
	const char *pcap_file_path;
};

struct mos_config {
	struct mio_pcap_rx_config pcap_rx;
	struct mio_pcap_tx_config pcap_tx;
};

#endif // MOS_CONFIG_H
