/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_PCAP_H
#define MOS_PCAP_H
#include <stdint.h>
#include <stdio.h>

#include "mos/mlib/core/buffer.h"

/*
	1                   2                   3
	0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1
	+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
	0 |                          Magic Number                         |
	+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
	4 |          Major Version        |         Minor Version         |
	+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
	8 |                           Reserved1                           |
	+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
	12 |                           Reserved2                           |
	+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
	16 |                            SnapLen                            |
	+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
	20 | FCS |f|                   LinkType                            |
	+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
*/
struct mio_pcap_header {
	uint32_t magic_number;
	uint16_t major_version;
	uint16_t minor_version;
	uint8_t is_timestamp_microsecond;
};

/*
	1                   2                   3
	0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1
	+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
	0 |                      Timestamp (Seconds)                      |
	+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
	4 |            Timestamp (Microseconds or nanoseconds)            |
	+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
	8 |                    Captured Packet Length                     |
	+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
	12 |                    Original Packet Length                     |
	+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
	16 /                                                               /
	/                          Packet Data                          /
	/                        variable length                        /
	/                                                               /
	+---------------------------------------------------------------+
*/
struct mio_pcap_pkt_record {
	uint32_t timestamp_s;
	uint32_t timestamp_ss; // microseconds or nanoseconds
	uint32_t cap_len;      // Captured packet length
	uint32_t org_len;      // Original packet length
	void *pkt_data;
};

struct mio_pcap {
	struct mio_pcap_header header;
	struct mio_pcap_pkt_record *records;
	uint32_t n_records;
};

int mio_pcap_parse_header(FILE *fptr, struct mio_pcap_header *header);

int mio_pcap_read_record(FILE *fptr, struct mlib_buffer *buf, struct mio_pcap_pkt_record *rec);

int mio_pcap_write_header(FILE *fptr, const struct mio_pcap_header *hdr);

int mio_pcap_write_record(FILE *fptr, const struct mlib_buffer *buf);

#endif // MOS_PCAP_H
