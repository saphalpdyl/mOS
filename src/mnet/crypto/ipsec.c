/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/mnet/crypto/ipsec.h"

MLIB_GLT_DEFINE(mnet_ipsec_sad_k_table, mnet_ipsec_sad_k_entry, MNET_IPSEC_SA_MAX_N,
		MLIB_GLT_TYPE_DBL_BUFFER);
MLIB_GLT_DEFINE(mnet_ipsec_sad_c_table, mnet_ipsec_sad_c_entry, MNET_IPSEC_SA_MAX_N,
		MLIB_GLT_TYPE_NO_SEMANTICS);
