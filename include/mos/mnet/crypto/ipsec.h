/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_IPSEC_H
#define MOS_IPSEC_H

#include <intel-ipsec-mb.h>

#include "mos/common.h"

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

#endif // MOS_IPSEC_H
