/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_ARGPARSE_H
#define MOS_ARGPARSE_H

#include <stdint.h>

/* Gets value of key from backend args
 *
 * For a given args "dev=dev0,k2=val2", mio_arg_get(args, keys)
 *	returns a char* if found or NULL if absent.
 *
 */
char *mio_arg_get(const char *args, const char *key);

/*
 * Decimal string to uint32_t. UINT32_MAX on error (NULL, empty, sign, junk, overflow),
 * so UINT32_MAX itself is not accepted.
 */
uint32_t mio_str_to_u32(const char *s);

/* Decimal string to int32_t. INT32_MIN on error, so INT32_MIN itself is not accepted. */
int32_t mio_str_to_i32(const char *s);

#endif // MOS_ARGPARSE_H
