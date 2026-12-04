#ifndef MOS_SEG6_H
#define MOS_SEG6_H

#include <stdint.h>

#include "mos/lib/core/pool.h"
#include "mos/net/fib/lko.h"

#define MNET_FIB_SEG6_MAX_N MNET_FIB_LKO_MAX_N

#define MNET_SEG6_LOCAL_END	0x1
#define MNET_SEG6_LOCAL_END_X	0x2
#define MNET_SEG6_LOCAL_END_DT4 0x3
#define MNET_SEG6_LOCAL_END_DT6 0x4

struct __attribute__((aligned(16))) mnet_fib_seg6_local_entry {
	uint8_t behavior;
	uint32_t adj_idx; // Only for EndX
	uint32_t vrf_idx; // Only for Decap behaviors
};

MLIB_POOL_DECLARE(mnet_fib_seg6_local_pool, struct mnet_fib_seg6_local_entry, MLIB_POOL_IDX_INVALID)

#endif // MOS_SEG6_H