/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_NEIGH_H
#define MOS_NEIGH_H

#include "mos/mlib/core/table.h"
#include "mos/mnet/ethernet/mac.h"
#include "mos/mnet/interface.h"
#include "mos/mnet/ip6/icmp6.h"
#include "mos/mnet/ip6/ip6.h"

/* Protocol constants as defined in @RFC Sec. 10 */
#define MNET_NEIGH_CONST_MAX_INITIAL_RTR_ADVERT_INTERVAL_MS 8000 /* Deviation: 8s is better */
#define MNET_NEIGH_CONST_MAX_INITIAL_RTR_ADVERTISEMENTS	    3
#define MNET_NEIGH_CONST_MAX_FINAL_RTR_ADVERTISEMENTS	    3
#define MNET_NEIGH_CONST_MIN_DELAY_BETWEEN_RAS_S	    3
#define MNET_NEIGH_CONST_MAX_RA_DELAY_TIME_MS		    500

#define MNET_NEIGH_CONST_MAX_MULTICAST_SOLICIT	    3
#define MNET_NEIGH_CONST_MAX_UNICAST_SOLICIT	    3
#define MNET_NEIGH_CONST_MAX_ANYCAST_DELAY_TIME_S   1
#define MNET_NEIGH_CONST_MAX_NEIGHBOR_ADVERTISEMENT 3
#define MNET_NEIGH_CONST_REACHABLE_TIME_MS	    30000
#define MNET_NEIGH_CONST_RETRANS_TIMER_MS	    1000
#define MNET_NEIGH_CONST_DELAY_FIRST_PROBE_TIME_S   5
#define MNET_NEIGH_CONST_MIN_RANDOM_FACTOR	    0.5
#define MNET_NEIGH_CONST_MAX_RANDOM_FACTOR	    1.5

#define MNET_ICMP6_TYPE_RS 133
#define MNET_ICMP6_TYPE_RA 134
#define MNET_ICMP6_TYPE_NS 135
#define MNET_ICMP6_TYPE_NA 136

/* RFC 4861 sec. 4.1 Router Solicitation
 *
      0                   1                   2                   3
      0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1
     +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
     |     Type      |     Code      |          Checksum             |
     +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
     |                            Reserved                           |
     +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
*/
/* SA: tx_interface addr or unspecified */
/* DA: all-routes multicast addr */
typedef struct mnet_icmp6_rewrite_header mnet_neigh_rs_hdr_t;

/* RFC 4861 sec. 4.2 Router Advertisement
 *
      0                   1                   2                   3
      0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1
     +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
     |     Type      |     Code      |          Checksum             |
     +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
     | Cur Hop Limit |M|O|  Reserved |       Router Lifetime         |
     +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
     |                         Reachable Time                        |
     +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
     |                          Retrans Timer                        |
     +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
 */

#define MNET_NEIGH_RA_FLAG_MANAGED_ADDR 0x80 /* addrs are available with DHCPv6*/
#define MNET_NEIGH_RA_FLAG_OTHER_CONFIG 0x40 /* other configuration are available with DHCPv6 */

struct mnet_neigh_ra_hdr {
	/* SA: tx_interface link-local */
	/* DA: SA of RS router or all-nodes multicast addr */

	struct mnet_icmp6_header icmp_hdr_common;
	uint8_t cur_hop_limit;
	uint8_t flags;
	uint16_t router_lifetime_s;
	uint32_t reachable_time_ms; /* Time to assume the node stays reachable */
	uint32_t retrans_timer_ms;  /* Time between retransmitted NS messages*/
};

/* RFC 4861 sec. 4.3 Neighbor Solicitation
 *
      0                   1                   2                   3
      0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1
     +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
     |     Type      |     Code      |          Checksum             |
     +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
     |                           Reserved                            |
     +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
     |                                                               |
     +                                                               +
     |                                                               |
     +                       Target Address                          +
     |                                                               |
     +                                                               +
     |                                                               |
     +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
 */
struct mnet_neigh_ns_hdr {
	/* SA: tx_interface or unspecified for DAD*/
	/* DA: solicited multicast addr or target unicast addr*/

	struct mnet_icmp6_header icmp_hdr_common;
	uint32_t _res;

	mnet_ip6_t target_addr;
};

/*
 * RFC 4861 sec. Neighbor Advertisement
       0                   1                   2                   3
       0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1
      +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
      |     Type      |     Code      |          Checksum             |
      +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
      |R|S|O|                     Reserved                            |
      +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
      |                                                               |
      +                                                               +
      |                                                               |
      +                       Target Address                          +
      |                                                               |
      +                                                               +
      |                                                               |
      +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
 */
#define MNET_NEIGH_NA_FLAG_ROUTER_FLAG	  0x80
#define MNET_NEIGH_NA_FLAG_SOLICITED_FLAG 0x40
#define MNET_NEIGH_NA_FLAG_OVERRIDE_FLAG  0x20

struct mnet_neigh_na_hdr {
	/* SA: tx_interface addr */
	/* DA: SA of NS router or all-nodes multicast addr if NS.SA == unspecified */

	struct mnet_icmp6_header icmp_hdr_common;
	uint8_t flags;
	uint8_t _res_;
	uint16_t _res__;
	mnet_ip6_t target_addr; /* no multicast addr */
};

/* Redirect will not be implemented for now */
/* TODO: REDIRECT */

/* Options RFC 4861 sec. 4.6 */
#define MNET_NEIGH_OPTIONS_TYPE_SOURCE_LL_ADDR 1
#define MNET_NEIGH_OPTIONS_TYPE_TARGET_LL_ADDR 2
#define MNET_NEIGH_OPTIONS_TYPE_PREFIX_INFO    3
#define MNET_NEIGH_OPTIONS_TYPE_REDIRECTED_HDR 4
#define MNET_NEIGH_OPTIONS_TYPE_MTU	       5

#define MNET_NEIGHT_OPTIONS_MAX_WALK_N 4

struct __mos_packed mnet_neigh_options_common {
	uint8_t type;
	uint8_t len;
};

struct mnet_neigh_options_ll_addr {
	struct mnet_neigh_options_common common;
	uint8_t addr[]; /* common.len (in units of 8 octets) defines the length */
};

#define MNET_NEIGH_OPTIONS_PREFIX_INFO_FLAG_ON_LINK	0x80
#define MNET_NEIGH_OPTIONS_PREFIX_INFO_FLAG_AUTO_CONFIG 0x40

struct mnet_neigh_options_prefix_info {
	struct mnet_neigh_options_common common;
	uint8_t prefix_len;
	uint8_t flags;
	uint32_t valid_lifetime;
	uint32_t preferred_lifetime;
	uint32_t _res;
	mnet_ip6_t prefix;
};

/* Redirected Header and MTU options will not be implemented */
/* TODO: OPTIONS [REDIRECTED_HDR and MTU]*/

/* GLT definition */
#define MNET_NEIGH_CACHE_STATE_REACHABLE  0x1
#define MNET_NEIGH_CACHE_STATE_STALE	  0x2
#define MNET_NEIGH_CACHE_STATE_INCOMPLETE 0x3
#define MNET_NEIGH_CACHE_STATE_PROBE	  0x4
#define MNET_NEIGH_CACHE_STATE_DELAY	  0x5

#define MNET_NEIGH_CACHE_MAX_N 64

struct mnet_neigh_cache_entry {
	mnet_ip6_t neigh_addr;
	mnet_ether_mac_t neigh_mac;
	uint32_t adj_idx;
	uint8_t is_router;
	uint8_t state;
	uint32_t ifindex;
};

MLIB_GLT_DECLARE(mnet_neigh_cache_table, mnet_neigh_cache_entry, MNET_NEIGH_CACHE_MAX_N,
		 MLIB_GLT_TYPE_NO_SEMANTICS)

struct mlib_buffer;

void mnet_neigh_config_default_init(struct mnet_interface *iface,
				    struct mnet_interface_nd_config *c,
				    uint8_t advertise_all_addresses);

/* Packet builders; the caller owns the buffer and sends it */
void mnet_neigh_create_ra_pkt(struct mlib_buffer *ra_buf, mnet_ip6_t *source_addr, uint32_t tx_if,
			      mnet_ether_mac_t *slla);
void mnet_neigh_create_na_pkt(struct mlib_buffer *na_buf, struct mnet_neigh_cache_entry *nh_entry,
			      mnet_ip6_t *source_addr, uint8_t send_na_unsoliticed,
			      mnet_ip6_t *solicited_na_ip6_sa, uint32_t tx_if,
			      mnet_ether_mac_t *tx_mac);
void mnet_neigh_create_ns_probe_pkt(struct mlib_buffer *ns_buf, mnet_ip6_t *source_addr,
				    mnet_ether_mac_t *tx_mac,
				    struct mnet_neigh_cache_entry *nh_entry);

#endif // MOS_NEIGH_H
