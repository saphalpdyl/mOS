/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_IPSEC_H
#define MOS_IPSEC_H

#include <intel-ipsec-mb.h>

#include "mos/common.h"
#include "mos/mlib/core/table.h"
#include "mos/mnet/ip6/ip6_hdr.h"

#define MNET_IPSEC_SA_MAX_N    1024
#define MNET_IPSEC_SA_SPI_BASE 256 /* 0-255 is reserved by IANA and for local use */

/*
 * We exclude Authentication Header (AH) protocol, and only keep Encapsulating Security Payload
 * (ESP) declarations here. For the why, refer to @RFC 4301 Sec. 3.2
 *
 * UNSUP:
 *	- ESP transport mode
 *	- Multicast-IPSec capability (too much pain); see @RFC 4301 Sec. 4.1 p.3
 */

/*
 * @RFC 4301 Sec. 2 Fig. 2
	0                   1                   2                   3
	0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1
	+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
	|               Security Parameters Index (SPI)                 |
	+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
	|                      Sequence Number                          |
	+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+---
	|                    IV (optional)                              | ^ p
	+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+ | a
	|                    Rest of Payload Data  (variable)           | | y
	~                                                               ~ | l
	|                                                               | | o
	+               +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+ | a
	|               |         TFC Padding * (optional, variable)    | v d
	+-+-+-+-+-+-+-+-+         +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+---
	|                         |        Padding (0-255 bytes)        |
	+-+-+-+-+-+-+-+-+-+-+-+-+-+     +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
	|                               |  Pad Length   | Next Header   |
	+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
	|         Integrity Check Value-ICV   (variable)                |
	~                                                               ~
	|                                                               |
	+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
*/
struct __mos_packed mnet_esp_header {
	uint32_t spi;
	uint32_t seq_number;
};

/* Extended Sequence number @RFC 4303 Sec. 2.2 */
struct __mos_packed mnet_esp_header_esn {
	uint32_t spi;
	uint64_t seq_number;
};

struct __mos_packed mnet_esp_trailer {
	uint8_t pad_length;
	uint8_t next_hdr;
	uint8_t icv[];
};

/* @RFC 4301 Sec. 4.4.2.1 */
struct __attribute__((aligned(MLIB_CACHE_LINE_SIZE))) mnet_ipsec_sad_k_entry {
	uint32_t spi;
	uint32_t tun_ifindex; /* Bound ifindex */

	uint8_t is_bound;
	uint8_t salt[4];
	__attribute__((aligned(64))) struct gcm_key_data key_data;
};

_Static_assert(offsetof(struct mnet_ipsec_sad_k_entry, key_data) % 64 == 0, "");

MLIB_GLT_DECLARE(mnet_ipsec_sad_k_table, mnet_ipsec_sad_k_entry, MNET_IPSEC_SA_MAX_N,
		 MLIB_GLT_TYPE_DBL_BUFFER);

struct __attribute__((aligned(MLIB_CACHE_LINE_SIZE))) mnet_ipsec_sad_c_entry {
	MOS_RCU(uint32_t) anti_replay_window;
	MOS_RCU(uint64_t) seq_number;
	uint8_t seq_counter_overflow;
};

MLIB_GLT_DECLARE(mnet_ipsec_sad_c_table, mnet_ipsec_sad_c_entry, MNET_IPSEC_SA_MAX_N,
		 MLIB_GLT_TYPE_NO_SEMANTICS);

#endif // MOS_IPSEC_H
