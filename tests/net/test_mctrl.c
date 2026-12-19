/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <errno.h>
#include <pb_decode.h>
#include <pb_encode.h>
#include <stdlib.h>
#include <string.h>

#include "mos/mctrl/lifecycle.h"
#include "mos/mctrl/mctrl.h"
#include "mos/mnet/fib/adj.h"
#include "mos/mnet/interface.h"
#include "mos/mnet/mnet.h"

#include "mos.pb.h"
#include "test_common.h"

static struct mctrl_instance *setup(void)
{
	struct mctrl_instance *mi = calloc(1, sizeof(*mi));
	if (!mi || mctrl_lifecycle_init(mi) != 0)
		return NULL;

	struct mnet_interface uk1 = {.name = "uk1", .mtu = 1500};
	mnet_interface_table_set(mi->glts_store.modules[MNET_WM_IFACE_TABLE], 0, &uk1);
	return mi;
}

static void teardown(struct mctrl_instance *mi)
{
	mctrl_lifecycle_deinit(mi);
	free(mi);
}

/* Encodes req, runs it through the handler and decodes the reply; NULL if any step fails */
static mos_reply *call(struct mctrl_instance *mi, mos_request *req)
{
	static uint8_t in[1024];
	static uint8_t out[16384];
	static mos_reply rep;

	pb_ostream_t os = pb_ostream_from_buffer(in, sizeof(in));
	if (!pb_encode(&os, mos_request_fields, req))
		return NULL;

	int n = mctrl_handle_request(mi, in, (uint32_t)os.bytes_written, out, sizeof(out));
	if (n < 0)
		return NULL;

	rep = (mos_reply)mos_reply_init_zero;
	pb_istream_t is = pb_istream_from_buffer(out, (size_t)n);
	if (!pb_decode(&is, mos_reply_fields, &rep))
		return NULL;

	return &rep;
}

/* op: mos_request_adj_set_tag or mos_request_adj_replace_tag */
static mos_reply *send_adj(struct mctrl_instance *mi, pb_size_t op, const char *name,
			   const char *iface)
{
	mos_request req = mos_request_init_zero;
	req.which_op = op;
	mos_adj *a = op == mos_request_adj_set_tag ? &req.op.adj_set : &req.op.adj_replace;
	strcpy(a->name, name);
	strcpy(a->iface_name, iface);
	a->is_static_da = true;
	memcpy(a->far_da, (uint8_t[]){0x02, 0, 0, 0, 0, 0xbb}, 6);
	return call(mi, &req);
}

static mos_reply *send_adj_set(struct mctrl_instance *mi, const char *name, const char *iface)
{
	return send_adj(mi, mos_request_adj_set_tag, name, iface);
}

static mos_reply *send_lko_set(struct mctrl_instance *mi, const char *name, const char *target)
{
	mos_request req = mos_request_init_zero;
	req.which_op = mos_request_lko_set_tag;
	strcpy(req.op.lko_set.name, name);
	req.op.lko_set.type = mos_lko_type_LKO_ADJ;
	strcpy(req.op.lko_set.target_name, target);
	return call(mi, &req);
}

static mos_reply *route(struct mctrl_instance *mi, pb_size_t op, const char *lko)
{
	mos_request req = mos_request_init_zero;
	req.which_op = op;
	mos_route *r = op == mos_request_route_add_tag ? &req.op.route_add : &req.op.route_del;
	r->has_prefix = true;
	memcpy(r->prefix.addr, (uint8_t[]){0x20, 0x01, 0x0d, 0xb8}, 4);
	r->prefix.len = 32;
	strcpy(r->lko_name, lko);
	return call(mi, &req);
}

static mos_reply *del(struct mctrl_instance *mi, pb_size_t op, const char *name)
{
	mos_request req = mos_request_init_zero;
	req.which_op = op;
	/* Every _del is a key, at the same place in the union */
	strcpy(req.op.adj_del.name, name);
	return call(mi, &req);
}

static mos_reply *send_list(struct mctrl_instance *mi, mos_object_type type)
{
	mos_request req = mos_request_init_zero;
	req.which_op = mos_request_list_tag;
	req.op.list.type = type;
	return call(mi, &req);
}

TEST(test_mctrl_adj_set_reuses_slot_by_name)
{
	struct mctrl_instance *mi = setup();
	CHECK(mi != NULL);

	mos_reply *rep = send_adj_set(mi, "nh1", "uk1");
	CHECK(rep && rep->err == 0 && rep->result.set.index == 1);

	/* set never overwrites; replace keeps the name's slot */
	rep = send_adj_set(mi, "nh1", "uk1");
	CHECK(rep && rep->err == -EEXIST);
	rep = send_adj(mi, mos_request_adj_replace_tag, "nh1", "uk1");
	CHECK(rep && rep->err == 0 && rep->result.set.index == 1);

	rep = send_adj_set(mi, "nh2", "uk1");
	CHECK(rep && rep->err == 0 && rep->result.set.index == 2);

	rep = send_adj_set(mi, "nh3", "nope");
	CHECK(rep && rep->err == -ENOENT);

	rep = send_list(mi, mos_object_type_OBJECT_ADJ);
	CHECK(rep && rep->err == 0 && rep->result.adjs.adjs_count == 2 &&
	      rep->result.adjs.next_cursor == 0);
	CHECK(rep && strcmp(rep->result.adjs.adjs[0].name, "nh1") == 0 &&
	      strcmp(rep->result.adjs.adjs[1].name, "nh2") == 0);
	CHECK(rep && strcmp(rep->result.adjs.adjs[0].iface_name, "uk1") == 0 &&
	      rep->result.adjs.adjs[0].far_da[5] == 0xbb);

	rep = del(mi, mos_request_adj_del_tag, "nh2");
	CHECK(rep && rep->err == 0);
	rep = del(mi, mos_request_adj_del_tag, "nh2");
	CHECK(rep && rep->err == -ENOENT);

	/* The name is free at once; the slot only after reclaim (no dcores: no grace period) */
	mnet_fib_adj_table_reclaim(mi->glts_store.modules[MNET_WM_ADJ_TABLE]);
	rep = send_adj_set(mi, "nh2", "uk1");
	CHECK(rep && rep->err == 0 && rep->result.set.index == 2);

	teardown(mi);
}

TEST(test_mctrl_delete_refused_while_referenced)
{
	struct mctrl_instance *mi = setup();
	CHECK(mi != NULL);

	CHECK(send_adj_set(mi, "nh1", "uk1")->err == 0);
	CHECK(send_lko_set(mi, "via", "nh1")->err == 0);
	CHECK(send_lko_set(mi, "bad", "nope")->err == -ENOENT);
	CHECK(route(mi, mos_request_route_add_tag, "via")->err == 0);

	CHECK(del(mi, mos_request_adj_del_tag, "nh1")->err == -EBUSY);
	CHECK(del(mi, mos_request_lko_del_tag, "via")->err == -EBUSY);

	mos_reply *rep = send_list(mi, mos_object_type_OBJECT_ROUTE);
	CHECK(rep && rep->result.routes.routes_count == 1 &&
	      rep->result.routes.routes[0].prefix.len == 32);
	CHECK(rep && strcmp(rep->result.routes.routes[0].lko_name, "via") == 0);

	CHECK(route(mi, mos_request_route_del_tag, "")->err == 0);
	CHECK(route(mi, mos_request_route_del_tag, "")->err == -ENOENT);
	CHECK(del(mi, mos_request_lko_del_tag, "via")->err == 0);
	CHECK(del(mi, mos_request_adj_del_tag, "nh1")->err == 0);

	teardown(mi);
}

TEST(test_mctrl_encap_lists_back_its_sids)
{
	struct mctrl_instance *mi = setup();
	CHECK(mi != NULL);

	mos_request req = mos_request_init_zero;
	req.which_op = mos_request_seg6_encap_set_tag;
	mos_seg6_encap *e = &req.op.seg6_encap_set;
	strcpy(e->name, "pol");
	e->behavior = mos_seg6_encap_behavior_SEG6_ENCAP_H_RED;
	e->encap_sa[15] = 0x01;
	e->sids_count = 3;
	for (int i = 0; i < 3; i++)
		e->sids[i][15] = (uint8_t)(0xa0 + i);

	mos_reply *rep = call(mi, &req);
	CHECK(rep && rep->err == 0 && rep->result.set.index == 1);

	rep = send_list(mi, mos_object_type_OBJECT_SEG6_ENCAP);
	CHECK(rep && rep->result.seg6_encaps.seg6_encaps_count == 1);
	CHECK(rep && rep->result.seg6_encaps.seg6_encaps[0].encap_sa[15] == 0x01 &&
	      rep->result.seg6_encaps.seg6_encaps[0].sids_count == 3);
	for (int i = 0; rep && i < 3; i++)
		CHECK(rep->result.seg6_encaps.seg6_encaps[0].sids[i][15] == 0xa0 + i);

	teardown(mi);
}

TEST(test_mctrl_iface_set_is_not_supported)
{
	struct mctrl_instance *mi = setup();
	CHECK(mi != NULL);

	mos_request req = mos_request_init_zero;
	req.which_op = mos_request_iface_set_tag;
	strcpy(req.op.iface_set.name, "uk2");

	mos_reply *rep = call(mi, &req);
	CHECK(rep && rep->err == -EOPNOTSUPP);

	teardown(mi);
}
