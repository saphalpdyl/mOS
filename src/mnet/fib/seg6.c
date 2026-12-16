#include "mos/mnet/srv6/seg6.h"

MLIB_GLT_DEFINE(mnet_fib_seg6_local_table, mnet_fib_seg6_local_entry, MNET_FIB_SEG6_MAX_N,
		MLIB_GLT_TYPE_ATOMIC)
MLIB_GLT_DEFINE(mnet_fib_seg6_encap_table, mnet_fib_seg6_encap_entry, MNET_FIB_SEG6_MAX_N,
		MLIB_GLT_TYPE_DBL_BUFFER)