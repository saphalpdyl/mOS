/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <intel-ipsec-mb.h>

#include "test_common.h"

static void hex2bin(const char *hex, uint8_t *out, size_t n)
{
	if (memcmp(hex, "", n) == 0) {
		memset(out, 0, n);
		return;
	}

	for (size_t i = 0; i < n; i++)
		sscanf(hex + 2 * i, "%2hhx", &out[i]);
}

#define SETUP_MGR()                        \
	IMB_MGR *mb_mgr = alloc_mb_mgr(0); \
	CHECK(mb_mgr != NULL);             \
	init_mb_mgr_auto(mb_mgr, NULL);    \
	CHECK(imb_get_errno(mb_mgr) == 0)

/* Arrays are +1: C has no zero-length arrays (case I has no P/C, cases I-III no A) */
#define SETUP_TEST_VECTOR_VARS(C_char, P_char, P_size, T_compare_char, K_char, IV_char, A_char, \
			       A_size)                                                          \
	uint8_t P[P_size + 1] = {0};                                                            \
	hex2bin(P_char, P, P_size);                                                             \
	uint8_t C[P_size + 1] = {0};                                                            \
	hex2bin(C_char, C, P_size);                                                             \
                                                                                                \
	uint8_t P_dst[P_size + 1];                                                              \
                                                                                                \
	uint8_t A[A_size + 1] = {0};                                                            \
	hex2bin(A_char, A, A_size);                                                             \
                                                                                                \
	uint8_t K[16] = {0};                                                                    \
	hex2bin(K_char, K, sizeof(K));                                                          \
	uint8_t IV[12] = {0};                                                                   \
	hex2bin(IV_char, IV, sizeof(IV));                                                       \
                                                                                                \
	uint8_t T_dst[16];                                                                      \
	uint8_t T_compare[16];                                                                  \
	hex2bin(T_compare_char, T_compare, sizeof(T_compare));                                  \
                                                                                                \
	const uint64_t P_len = P_size;                                                          \
	const uint64_t A_len = A_size;                                                          \
                                                                                                \
	struct gcm_key_data gcm_data;                                                           \
	IMB_AES128_GCM_PRE(mb_mgr, &K, &gcm_data);                                              \
	CHECK(imb_get_errno(mb_mgr) == 0)

#define ENC_AND_COMPARE()                                                                          \
	struct gcm_context_data ctx_data;                                                          \
                                                                                                   \
	IMB_AES128_GCM_ENC(mb_mgr, &gcm_data, &ctx_data, &P_dst, &P, P_len, &IV, A, A_len, &T_dst, \
			   sizeof(T_dst));                                                         \
	CHECK(imb_get_errno(mb_mgr) == 0);                                                         \
                                                                                                   \
	CHECK(memcmp(T_dst, T_compare, sizeof(T_compare)) == 0);                                   \
	CHECK(memcmp(P_dst, C, P_len) == 0);

/* Decrypt C back: must give P and the same tag */
#define DEC_AND_COMPARE()                                                                      \
	uint8_t P_dec[P_len + 1];                                                              \
	uint8_t T_dec[16];                                                                     \
                                                                                               \
	IMB_AES128_GCM_DEC(mb_mgr, &gcm_data, &ctx_data, P_dec, C, P_len, IV, A, A_len, T_dec, \
			   sizeof(T_dec));                                                     \
	CHECK(imb_get_errno(mb_mgr) == 0);                                                     \
                                                                                               \
	CHECK(memcmp(T_dec, T_compare, sizeof(T_compare)) == 0);                               \
	CHECK(memcmp(P_dec, P, P_len) == 0);

/*
 * The test vectors are copied from "The Galois/Counter Mode of Operation (GCM)" [McGrew-Viega]
 * https://csrc.nist.rip/groups/ST/toolkit/BCM/documents/proposedmodes/gcm/gcm-revised-spec.pdf
 */

TEST(test_ipsec_mb_against_test_vector_case_I)
{
	SETUP_MGR();
	SETUP_TEST_VECTOR_VARS("", "", 0, "58e2fccefa7e3061367f1d57a4e7455a", "", "", "", 0);
	ENC_AND_COMPARE()
	DEC_AND_COMPARE()

	free_mb_mgr(mb_mgr);
}

TEST(test_ipsec_mb_against_test_vector_case_II)
{
	SETUP_MGR();
	SETUP_TEST_VECTOR_VARS("0388dace60b6a392f328c2b971b2fe78", "", 16,
			       "ab6e47d42cec13bdf53a67b21257bddf", "", "", "", 0);
	ENC_AND_COMPARE()
	DEC_AND_COMPARE()

	free_mb_mgr(mb_mgr);
}

TEST(test_ipsec_mb_against_test_vector_case_III)
{
	SETUP_MGR();
	SETUP_TEST_VECTOR_VARS("42831ec2217774244b7221b784d0d49ce3aa212f2c02a4e035c17e2329aca12e21d"
			       "514b25466931c7d8f6a5aac84aa051ba30b396a0aac973d58e091473f5985",
			       "d9313225f88406e5a55909c5aff5269a86a7a9531534f7da2e4c303d8a318a721c3"
			       "c0c95956809532fcf0e2449a6b525b16aedf5aa0de657ba637b391aafd255",
			       64, "4d5c2af327cd64a62cf35abd2ba6fab4",
			       "feffe9928665731c6d6a8f9467308308", "cafebabefacedbaddecaf888", "",
			       0);
	ENC_AND_COMPARE()
	DEC_AND_COMPARE()

	free_mb_mgr(mb_mgr);
}

TEST(test_ipsec_mb_against_test_vector_case_IV)
{
	SETUP_MGR();
	SETUP_TEST_VECTOR_VARS("42831ec2217774244b7221b784d0d49ce3aa212f2c02a4e035c17e2329aca12e21d"
			       "514b25466931c7d8f6a5aac84aa051ba30b396a0aac973d58e091",
			       "d9313225f88406e5a55909c5aff5269a86a7a9531534f7da2e4c303d8a318a721c3"
			       "c0c95956809532fcf0e2449a6b525b16aedf5aa0de657ba637b39",
			       60, "5bc94fbc3221a5db94fae95ae7121a47",
			       "feffe9928665731c6d6a8f9467308308", "cafebabefacedbaddecaf888",
			       "feedfacedeadbeeffeedfacedeadbeefabaddad2", 20);
	ENC_AND_COMPARE()
	DEC_AND_COMPARE()

	free_mb_mgr(mb_mgr);
}
