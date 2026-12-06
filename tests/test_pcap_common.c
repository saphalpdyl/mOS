/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "test_pcap_common.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "mos/mio/pcap.h"

#include "test_common.h"

static int read_next_packet(FILE *fptr, struct mlib_buffer *buf)
{
	struct mio_pcap_pkt_record rec;

	mlib_buffer_init(buf, NULL);

	int res = mio_pcap_read_record(fptr, buf, &rec);
	while (res == -EMSGSIZE) {
		res = mio_pcap_read_record(fptr, buf, &rec);
	}

	return res;
}

uint32_t compare_pcaps(const char *in_path, const char *out_path)
{
	FILE *in = fopen(in_path, "rb");
	CHECK(in != NULL);
	if (!in)
		return 0;

	FILE *out = fopen(out_path, "rb");
	CHECK(out != NULL);
	if (!out) {
		fclose(in);
		return 0;
	}

	struct mio_pcap_header in_hdr;
	struct mio_pcap_header out_hdr;
	CHECK(mio_pcap_parse_header(in, &in_hdr) == 0);
	CHECK(mio_pcap_parse_header(out, &out_hdr) == 0);

	struct mlib_buffer in_buf;
	struct mlib_buffer out_buf;
	uint32_t n_same = 0;

	while (1) {
		int in_res = read_next_packet(in, &in_buf);
		int out_res = read_next_packet(out, &out_buf);

		if (in_res != 0 || out_res != 0) {
			CHECK(in_res == -ENODATA);
			CHECK(out_res == -ENODATA);
			break;
		}

		CHECK(in_buf.data_len == out_buf.data_len);
		if (in_buf.data_len != out_buf.data_len)
			break;

		CHECK(memcmp(mlib_buffer_get_data(&in_buf), mlib_buffer_get_data(&out_buf),
			     in_buf.data_len) == 0);
		n_same++;
	}

	fclose(in);
	fclose(out);

	return n_same;
}

int read_pcap_frame(const char *path, uint32_t n, struct mlib_buffer *buf)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		return -ENOENT;

	struct mio_pcap_header hdr;
	int res = mio_pcap_parse_header(f, &hdr);
	for (uint32_t i = 0; res == 0 && i <= n; i++)
		res = read_next_packet(f, buf);

	fclose(f);
	return res;
}

int count_pcap_frames(const char *path)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		return -ENOENT;

	struct mio_pcap_header hdr;
	struct mlib_buffer buf;
	int n = 0;
	int res = mio_pcap_parse_header(f, &hdr);
	while (res == 0 && (res = read_next_packet(f, &buf)) == 0)
		n++;

	fclose(f);
	return res == -ENODATA ? n : res;
}
