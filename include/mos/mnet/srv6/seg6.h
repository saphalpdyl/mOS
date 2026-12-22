#ifndef MOS_SEG6_H
#define MOS_SEG6_H

#include <stdint.h>

#include "mos/mlib/core/table.h"
#include "mos/mnet/fib/adj.h"
#include "mos/mnet/fib/lko.h"
#include "mos/mnet/ip6/ip6_hdr.h"

#define MNET_FIB_SEG6_MAX_N MNET_FIB_LKO_MAX_N

/* Both seg6 tables: the top RES_N slots belong to mOS itself; mapi refuses them to users */
#define MNET_FIB_SEG6_RES_N	64
#define MNET_FIB_SEG6_RES_FIRST (MNET_FIB_SEG6_MAX_N - MNET_FIB_SEG6_RES_N)

#define MNET_SEG6_LOCAL_END	0x0001
#define MNET_SEG6_LOCAL_END_X	0x0005
#define MNET_SEG6_LOCAL_END_DT4 0x0013
#define MNET_SEG6_LOCAL_END_DT6 0x0012

#define MNET_SEG6_ENCAPS_H	  0x1
#define MNET_SEG6_ENCAPS_H_RED	  0x2
#define MNET_SEG6_ENCAPS_H_L2	  0x3
#define MNET_SEG6_ENCAPS_H_L2_RED 0x4

struct __attribute__((aligned(8))) mnet_fib_seg6_local_entry {
	uint8_t behavior;
	uint16_t adj_idx; // Only for EndX
	uint32_t vrf_idx; // Only for Decap behaviors
};

_Static_assert(MNET_FIB_ADJ_MAX_N <= 65536,
	       "adj_idx in seg6_local_entry depends on the fact that adj_idx is uint16_t");
_Static_assert(
	sizeof(struct mnet_fib_seg6_local_entry) <= 8,
	"seg6_local_entry has to be less than 8 bytes because its replace depends on atomic store");

/*
 * precomputed_header is basically this
	struct mnet_ip6_header;
	struct mnet_ip6_hdr_ext_srh;
*/

#define MNET_SEG6_ENCAP_REWRITE_MAX_SIZE 176
/* 40 + 8 + 9 * 16 > MNET_SEG6_ENCAP_REWRITE_MAX_SIZE */
/* 5 SIDs goes to fast path, >5 goes through the slow path*/
#define MNET_SEG6_ENCAP_REWRITE_SLOW_PATH_THRES_N 5
struct __attribute__((aligned(64))) mnet_fib_seg6_encap_entry {
	uint8_t behavior;
	uint8_t rewrite_hdr[MNET_SEG6_ENCAP_REWRITE_MAX_SIZE];
	uint8_t n_sids;
	uint16_t rewrite_hdr_size;
};

MLIB_GLT_DECLARE(mnet_fib_seg6_local_table, mnet_fib_seg6_local_entry, MNET_FIB_SEG6_MAX_N,
		 MLIB_GLT_TYPE_ATOMIC)
MLIB_GLT_DECLARE(mnet_fib_seg6_encap_table, mnet_fib_seg6_encap_entry, MNET_FIB_SEG6_MAX_N,
		 MLIB_GLT_TYPE_DBL_BUFFER)

#endif // MOS_SEG6_H