/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/io/pcap.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

int mio_pcap_parse_header(FILE *fptr, struct mio_pcap_header *header)
{
	// Reset in-case somebody was naughty
	if (fseek(fptr, 0, SEEK_SET) != 0) {
		return -EINVAL;
	}

	size_t n_read = fread(&header->magic_number, sizeof(header->magic_number), 1, fptr);
	if (n_read != 1) {
		return -EINVAL;
	}

	uint32_t timestamp_in_ms_magic_number = 0xA1B2C3D4;
	uint32_t timestamp_in_ns_magic_number = 0xA1B23C4D;

	if (memcmp(&header->magic_number, &timestamp_in_ms_magic_number,
		   sizeof(timestamp_in_ms_magic_number)) == 0) {
		header->is_timestamp_microsecond = 1;
	} else if (memcmp(&header->magic_number, &timestamp_in_ns_magic_number,
			  sizeof(timestamp_in_ns_magic_number)) == 0) {
		header->is_timestamp_microsecond = 0;
	} else {
		fprintf(stderr, "pcap: unrecognizable magic number. might be the endianness\n");
		return -EINVAL;
	}

	uint8_t *header_dump = malloc(sizeof(uint32_t) * 6);
	fread(header_dump, sizeof(uint32_t), 6, fptr);

	memcpy(&header->major_version, header_dump, sizeof(uint16_t));
	memcpy(&header->minor_version, header_dump + 2, sizeof(uint16_t));

	free(header_dump);

	if (fseek(fptr, 24, SEEK_SET) != 0) {
		return -EINVAL;
	}

	return 0;
}

int mio_pcap_read_record(FILE *fptr, struct mlib_buffer *buf, struct mio_pcap_pkt_record *rec)
{
	if (!fptr || !buf || !rec)
		return -EINVAL;

	if (fread(&rec->timestamp_s, sizeof(uint32_t), 1, fptr) != 1)
		return -ENODATA;

	if (fread(&rec->timestamp_ss, sizeof(uint32_t), 1, fptr) != 1)
		return -ENODATA;

	if (fread(&rec->cap_len, sizeof(uint32_t), 1, fptr) != 1)
		return -ENODATA;

	if (fread(&rec->org_len, sizeof(uint32_t), 1, fptr) != 1)
		return -ENODATA;

	if (rec->cap_len > MLIB_BUF_DATA_SIZE) {
		if (fseek(fptr, rec->cap_len, SEEK_CUR) != 0)
			return -EIO;

		return -EMSGSIZE;
	}

	if (rec->cap_len < rec->org_len) {
		if (fseek(fptr, rec->cap_len, SEEK_CUR) != 0)
			return -EIO;

		return -EMSGSIZE;
	}

	mlib_buffer_init(buf);
	uint8_t *data = mlib_buffer_get_data(buf);

	if (fread(data, 1, rec->cap_len, fptr) != rec->cap_len)
		return -EIO;

	buf->data_len = rec->cap_len;
	rec->pkt_data = data;

	return 0;
}
