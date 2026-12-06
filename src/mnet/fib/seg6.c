#include "mos/mnet/srv6/seg6.h"

MLIB_POOL_DEFINE(mnet_fib_seg6_local_pool, struct mnet_fib_seg6_local_entry)
MLIB_POOL_DEFINE(mnet_fib_seg6_encap_pool, struct mnet_fib_seg6_encap_entry)