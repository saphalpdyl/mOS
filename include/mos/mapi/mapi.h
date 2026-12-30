/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_MAPI_H
#define MOS_MAPI_H

#include "mos/config.h"
#include "mos/mlib/graph/worker.h"

/* modules: the table pointers, indexed by MNET_WM_*. 0 or a negative errno */
/* Slots from *_RES_FIRST up belong to mOS itself: the set/replace/clear calls below refuse
 * them with -EPERM. mOS writes them only through the _reserved and _append calls. */
int mapi_iface_set(void **modules, struct mlib_pool *pool, const struct mnet_interface_config *c);
int mapi_lko_set(void **modules, uint32_t slot, const struct mnet_fib_lko_config_static *c);
int mapi_adj_set(void **modules, uint32_t slot, const struct mnet_fib_adj_config_static *c);
int mapi_route_add(void **modules, const struct mnet_fib_route_config_static *c);
int mapi_seg6_local_set(void **modules, uint32_t slot, const struct mnet_fib_seg6_config_static *c);
int mapi_seg6_encap_set(void **modules, uint32_t slot,
			const struct mnet_fib_seg6_encap_config_static *c);
int mapi_ipsec_sas_set(void **modules, uint32_t slot, const struct mnet_ipsec_sad_config_static *c);

/* Like _set, but a used slot is replaced instead of -EEXIST */
int mapi_lko_replace(void **modules, uint32_t slot, const struct mnet_fib_lko_config_static *c);
int mapi_adj_replace(void **modules, uint32_t slot, const struct mnet_fib_adj_config_static *c);
int mapi_seg6_local_replace(void **modules, uint32_t slot,
			    const struct mnet_fib_seg6_config_static *c);
int mapi_seg6_encap_replace(void **modules, uint32_t slot,
			    const struct mnet_fib_seg6_encap_config_static *c);

/* Reserved range only (-EINVAL outside it). A route is mOS's when its lko is reserved */
int mapi_route_add_reserved(void **modules, const struct mnet_fib_route_config_static *c);
int mapi_lko_set_reserved(void **modules, uint32_t slot,
			  const struct mnet_fib_lko_config_static *c);
int mapi_lko_replace_reserved(void **modules, uint32_t slot,
			      const struct mnet_fib_lko_config_static *c);
int mapi_lko_clear_reserved(void **modules, uint32_t slot);
int mapi_adj_set_reserved(void **modules, uint32_t slot,
			  const struct mnet_fib_adj_config_static *c);
int mapi_adj_replace_reserved(void **modules, uint32_t slot,
			      const struct mnet_fib_adj_config_static *c);
int mapi_adj_clear_reserved(void **modules, uint32_t slot);
int mapi_seg6_local_set_reserved(void **modules, uint32_t slot,
				 const struct mnet_fib_seg6_config_static *c);
int mapi_seg6_local_replace_reserved(void **modules, uint32_t slot,
				     const struct mnet_fib_seg6_config_static *c);
int mapi_seg6_local_clear_reserved(void **modules, uint32_t slot);
int mapi_seg6_encap_set_reserved(void **modules, uint32_t slot,
				 const struct mnet_fib_seg6_encap_config_static *c);
int mapi_seg6_encap_replace_reserved(void **modules, uint32_t slot,
				     const struct mnet_fib_seg6_encap_config_static *c);
int mapi_seg6_encap_clear_reserved(void **modules, uint32_t slot);
/* Writes to the first free reserved slot and returns it in out_slot */
int mapi_adj_append(void **modules, const struct mnet_fib_adj_config_static *c, uint32_t *out_slot);

/* -EBUSY while something still points at it */
int mapi_adj_clear(void **modules, uint32_t slot);
int mapi_lko_clear(void **modules, uint32_t slot);
int mapi_seg6_local_clear(void **modules, uint32_t slot);
int mapi_seg6_encap_clear(void **modules, uint32_t slot);
int mapi_route_del(void **modules, const struct mnet_fib_route_config_static *c);

/* Initial mapi API config */
int mapi_apply_static_config(void **modules, struct mos_config *config);

#endif // MOS_MAPI_H
