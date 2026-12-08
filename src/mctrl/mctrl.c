/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/mctrl/mctrl.h"

#include <errno.h>
#include <pb_decode.h>
#include <pb_encode.h>
#include <string.h>

#include "mos/mlib/core/log.h"

#include "mos.pb.h"

/* Implements mctrl.c; For the unikernel, the main is defined in unikraft/main.c*/
int mctrl_handle_request(uint8_t *buf, uint32_t len, uint8_t *reply, uint32_t reply_len)
{
	if (!reply)
		return -EINVAL;

	(void)buf;
	(void)len;
	(void)reply_len;

	mos_request req = mos_request_init_zero;
	mos_reply rep = mos_reply_init_zero;

	pb_istream_t is = pb_istream_from_buffer(buf, len);
	if (!pb_decode(&is, mos_request_fields, &req)) {
		return -EBADMSG;
	}

	switch (req.which_op) {
	case mos_request_adj_del_tag:
		MLIB_LOG_DEBUG("got adj del request! :)");

	case mos_request_adj_set_tag:
		MLIB_LOG_DEBUG("got adj add request! :)");
		break;
	default:
		rep.err = -EOPNOTSUPP;
	}

	rep.id = req.id;

	pb_ostream_t os = pb_ostream_from_buffer(reply, reply_len);
	if (!pb_encode(&os, mos_reply_fields, &rep)) {
		return -EBADMSG;
	}

	return (int)os.bytes_written;
}
