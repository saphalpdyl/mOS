/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_MULTIPROCESSING_H
#define MOS_MULTIPROCESSING_H

/*
 * Multiprocessing helpers for Dataplane cores (d-cores) of mOS. On linux, the implementation is
 * through Linux threads (pthread). On Unikraft, the c-core (boot core) wakes the d-cores and runs
 * the worker functions (ukplat_lcpu_run).
 */

int mctrl_dcore_launch(unsigned core, void (*fn)(void *), void *arg);
int mctrl_dcore_wait_all(void);

#endif // MOS_MULTIPROCESSING_H
