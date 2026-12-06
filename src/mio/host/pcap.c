/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/mio/pcap.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "mos/mlib/core/log.h"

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
		MLIB_LOG_ERR("unrecognizable magic number. might be the endianness");
		return -EINVAL;
	}

	uint8_t *header_dump = malloc(sizeof(uint32_t) * 5);
	if (!header_dump)
		return -ENOMEM;
	if (fread(header_dump, sizeof(uint32_t), 5, fptr) != 5) {
		free(header_dump);
		return -EIO;
	}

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

	/* Data only; scratch was set by whoever initialized the buffer */
	buf->data_off = MLIB_BUF_HEADROOM_SIZE;
	buf->data_len = 0;
	uint8_t *data = mlib_buffer_get_data(buf);

	if (fread(data, 1, rec->cap_len, fptr) != rec->cap_len)
		return -EIO;

	buf->data_len = rec->cap_len;
	rec->pkt_data = data;

	return 0;
}

int mio_pcap_write_header(FILE *fptr, const struct mio_pcap_header *hdr)
{
	fseek(fptr, 0, SEEK_SET);

	if (fwrite(&hdr->magic_number, sizeof(uint32_t), 1, fptr) != 1) {
		return -EIO;
	}

	if (fwrite(&hdr->major_version, sizeof(uint16_t), 1, fptr) != 1) {
		return -EIO;
	}

	if (fwrite(&hdr->minor_version, sizeof(uint16_t), 1, fptr) != 1) {
		return -EIO;
	}

	uint32_t link_type = 1; /* Ethernet */
	uint32_t snap_len = 65535;

	fseek(fptr, 8, SEEK_CUR);

	if (fwrite(&snap_len, sizeof(uint32_t), 1, fptr) != 1) {
		return -EIO;
	}

	if (fwrite(&link_type, sizeof(uint32_t), 1, fptr) != 1) {
		return -EIO;
	}

	/* seek to pcap body */
	fseek(fptr, 24, SEEK_SET);

	return 0;
}

int mio_pcap_write_record(FILE *fptr, const struct mlib_buffer *buf)
{
	uint32_t timestamp_s = 0;
	uint32_t timestamp_ss = 0;
	uint32_t pkt_len = buf->data_len;

	/* Timestamp (Seconds) */
	if (fwrite(&timestamp_s, sizeof(uint32_t), 1, fptr) != 1) {
		return -EIO;
	}

	/* Timestamp (Microseconds or Nanoseconds) */
	if (fwrite(&timestamp_ss, sizeof(uint32_t), 1, fptr) != 1) {
		return -EIO;
	}

	/* Captured Packet Length */
	if (fwrite(&pkt_len, sizeof(uint32_t), 1, fptr) != 1) {
		return -EIO;
	}

	/* Observed Packet Length*/
	if (fwrite(&pkt_len, sizeof(uint32_t), 1, fptr) != 1) {
		return -EIO;
	}

	/* Packet Data */
	if (buf->data_len > 0) {
		if (fwrite(mlib_buffer_get_data(buf), sizeof(uint8_t) * buf->data_len, 1, fptr) !=
		    1) {
			return -EIO;
		}
	}

	return 0;
}