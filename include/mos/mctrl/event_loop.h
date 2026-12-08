/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_EVENT_LOOP_H
#define MOS_EVENT_LOOP_H

#include <sys/socket.h>

/*
 * Event-driven loop for Control cores (c-cores) of mOS. c-core operations are mutation-heavy
 * So, concurrency bugs run rampant. Single-threaded event-loop design gets rid of a lot of
 * headaches.
 */

struct mctrl_event_loop {};

#endif // MOS_EVENT_LOOP_H
