/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/mapi/mapi.h"
#include "mos/mctrl/mctrl.h"
#include "mos/mnet/mnet.h"

#include "mos.pb.h"
#include "pb_decode.h"
#include "pb_encode.h"

/* _set and _replace answer with the object's index */
static uint32_t *set_index(mos_reply *rep)
{
	rep->which_result = mos_reply_set_tag;
	return &rep->result.set.index;
}

/* Implements mctrl.c; For the unikernel, the main is defined in unikraft/main.c*/
int mctrl_handle_request(struct mctrl_instance *instance, uint8_t *buf, uint32_t len,
			 uint8_t *reply, uint32_t reply_len)
{
	if (!instance || !reply)
		return -EINVAL;

	/* Static: too big for the stack, and requests are handled one at a time */
	static mos_request req;
	static mos_reply rep;
	req = (mos_request)mos_request_init_zero;
	rep = (mos_reply)mos_reply_init_zero;

	pb_istream_t is = pb_istream_from_buffer(buf, len);
	if (!pb_decode(&is, mos_request_fields, &req)) {
		return -EBADMSG;
	}

	int res;
	switch (req.which_op) {
	case mos_request_iface_set_tag:
		res = iface_set(instance, &req.op.iface_set, set_index(&rep));
		break;
	case mos_request_iface_del_tag:
		res = iface_del(instance, req.op.iface_del);
		break;
	case mos_request_iface_add_addr_tag:
		res = iface_add_addr(instance, &req.op.iface_add_addr);
		break;
	case mos_request_adj_set_tag:
		res = adj_set(instance, &req.op.adj_set, 0, set_index(&rep));
		break;
	case mos_request_adj_replace_tag:
		res = adj_set(instance, &req.op.adj_replace, 1, set_index(&rep));
		break;
	case mos_request_adj_del_tag:
		res = named_del(instance, MNET_WM_ADJ_TABLE, &req.op.adj_del, mapi_adj_clear);
		break;
	case mos_request_lko_set_tag:
		res = lko_set(instance, &req.op.lko_set, 0, set_index(&rep));
		break;
	case mos_request_lko_replace_tag:
		res = lko_set(instance, &req.op.lko_replace, 1, set_index(&rep));
		break;
	case mos_request_lko_del_tag:
		res = named_del(instance, MNET_WM_LKO_TABLE, &req.op.lko_del, mapi_lko_clear);
		break;
	case mos_request_route_add_tag:
		res = route_add(instance, &req.op.route_add);
		break;
	case mos_request_route_batch_tag:
		rep.which_result = mos_reply_batch_tag;
		res = route_add_batch(instance, &req.op.route_batch, &rep.result.batch.count);
		break;
	case mos_request_route_del_tag:
		res = route_del(instance, &req.op.route_del);
		break;
	case mos_request_route_show_tag:
		res = route_show(instance, &req.op.route_show, &rep);
		break;
	case mos_request_seg6_local_set_tag:
		res = seg6_local_set(instance, &req.op.seg6_local_set, 0, set_index(&rep));
		break;
	case mos_request_seg6_local_replace_tag:
		res = seg6_local_set(instance, &req.op.seg6_local_replace, 1, set_index(&rep));
		break;
	case mos_request_seg6_local_del_tag:
		res = named_del(instance, MNET_WM_SEG6_LOCAL_TABLE, &req.op.seg6_local_del,
				mapi_seg6_local_clear);
		break;
	case mos_request_seg6_encap_set_tag:
		res = seg6_encap_set(instance, &req.op.seg6_encap_set, 0, set_index(&rep));
		break;
	case mos_request_seg6_encap_replace_tag:
		res = seg6_encap_set(instance, &req.op.seg6_encap_replace, 1, set_index(&rep));
		break;
	case mos_request_seg6_encap_del_tag:
		res = named_del(instance, MNET_WM_SEG6_ENCAP_TABLE, &req.op.seg6_encap_del,
				mapi_seg6_encap_clear);
		break;
	case mos_request_list_tag:
		res = list(instance, &req.op.list, &rep);
		break;
	case mos_request_dcores_start_tag:
		MLIB_LOG_INFO("mctrl: start request received. starting dcores...");
		__atomic_store_n(&instance->mctrl__atomic_global_dcores_start, 1, __ATOMIC_RELEASE);
		res = 0;
		break;
	case mos_request_dcores_get_runtime_tag:
		res = dcores_get_runtime(instance, &rep);
		break;
	case mos_request_el_get_state_tag:
		res = el_get_state(instance, &rep);
		break;
	case mos_request_ping_tag:
		res = ping_route(instance, &req.op.ping, &rep);
		break;
	case mos_request_ping_poll_tag:
		res = ping_poll(instance, &req.op.ping_poll, &rep);
		break;
	case mos_request_ipsec_sa_add_tag:
		res = ipsec_sa_add(instance, &req.op.ipsec_sa_add, set_index(&rep));
		break;
	case mos_request_ipsec_tun_protect_tag:
		res = ipsec_tun_protect(instance, &req.op.ipsec_tun_protect);
		break;
	default:
		res = -EOPNOTSUPP;
	}

	rep.id = req.id;
	rep.err = res;

	pb_ostream_t os = pb_ostream_from_buffer(reply, reply_len);
	if (!pb_encode(&os, mos_reply_fields, &rep)) {
		return -EBADMSG;
	}

	return (int)os.bytes_written;
}
