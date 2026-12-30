/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_MCTRL_H
#define MOS_MCTRL_H

#include <stdint.h>

#include "mos/config.h"
#include "mos/mctrl/lifecycle.h"

#include "mos.pb.h"

int iface_by_name(void **modules, const char *name);
uint32_t free_slot(const uint8_t *used, uint32_t n_max);
int lko_target_module(uint32_t lko_type);
int iface_add_addr(struct mctrl_instance *mi, const mos_interface_add_addr *a);
int iface_set(struct mctrl_instance *mi, const mos_interface *i, uint32_t *out_slot);
int iface_del(struct mctrl_instance *mi, const char *name);
/* replace 0: -EEXIST for an existing name; 1: replace it */
int adj_set(struct mctrl_instance *mi, const mos_adj *a, int replace, uint32_t *out_slot);
int lko_set(struct mctrl_instance *mi, const mos_lko *l, int replace, uint32_t *out_slot);
int seg6_local_set(struct mctrl_instance *mi, const mos_seg6_local *s, int replace,
		   uint32_t *out_slot);
int seg6_encap_set(struct mctrl_instance *mi, const mos_seg6_encap *e, int replace,
		   uint32_t *out_slot);
int ipsec_sa_add(struct mctrl_instance *mi, const mos_ipsec_sa_add *a, uint32_t *out_slot);
int ipsec_tun_protect(struct mctrl_instance *mi, const mos_ipsec_tun_protect *p);

int route_from_msg(struct mctrl_instance *mi, const mos_route *r, int with_lko,
		   struct mnet_fib_route_config_static *c);
int route_add(struct mctrl_instance *mi, const mos_route *r);
int route_add_batch(struct mctrl_instance *mi, const mos_route_batch *r, uint32_t *count);
int route_del(struct mctrl_instance *mi, const mos_route *r);
int route_show(struct mctrl_instance *mi, const mos_route *r, mos_reply *rep);
int named_del(struct mctrl_instance *mi, uint8_t module, const mos_key *key,
	      int (*clear)(void **modules, uint32_t slot));
void list_ifaces(struct mctrl_instance *mi, uint32_t cursor, mos_reply *rep);
void list_adjs(struct mctrl_instance *mi, uint32_t cursor, mos_reply *rep);
void list_lkos(struct mctrl_instance *mi, uint32_t cursor, mos_reply *rep);
void list_routes(struct mctrl_instance *mi, uint32_t cursor, mos_reply *rep);
void list_seg6_locals(struct mctrl_instance *mi, uint32_t cursor, mos_reply *rep);
void list_seg6_encaps(struct mctrl_instance *mi, uint32_t cursor, mos_reply *rep);
void list_neighs(struct mctrl_instance *mi, uint32_t cursor, mos_reply *rep);
int list(struct mctrl_instance *mi, const mos_list *l, mos_reply *rep);
int dcores_get_runtime(struct mctrl_instance *mi, mos_reply *rep);
int el_get_state(struct mctrl_instance *mi, mos_reply *rep);

/* Control plane initiated functions Non-CRUD (pings, BFD init, etc.) */
int ping_route(struct mctrl_instance *instance, const mos_ping_session_request *p, mos_reply *rep);
int ping_poll(struct mctrl_instance *instance, const mos_ping_poll_request *p, mos_reply *rep);

int mctrl_handle_request(struct mctrl_instance *instance, uint8_t *buf, uint32_t len,
			 uint8_t *reply, uint32_t reply_len);

#endif // MOS_MCTRL_H
