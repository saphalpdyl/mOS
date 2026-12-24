/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_EVENT_LOOP_H
#define MOS_EVENT_LOOP_H

#include <stdint.h>

#include "mos/common.h"
#include "mos/mlib/core/fifo.h"

#define MCTRL_EVENT_LOOP_MAX_N		256
#define MCTRL_EL_EVENT_STATE_NONE	0x0
#define MCTRL_EL_EVENT_STATE_IN_Q	0x2
#define MCTRL_EL_EVENT_STATE_IN_TIMER_Q 0x3

MLIB_FIFO_DEFINE(mctrl_event_q, struct mctrl_event *, MCTRL_EVENT_LOOP_MAX_N);

struct mctrl_event_loop;
struct mctrl_instance;

/*
 * Event-driven loop for Control cores (c-cores) of mOS. c-core operations are mutation-heavy
 * So, concurrency bugs run rampant. Single-threaded event-loop design gets rid of a lot of
 * headaches.
 */
struct mctrl_event {
	void (*fptr)(struct mctrl_event_loop *l, struct mctrl_event *evt);
	void *args;
	uint64_t reg_at;
	uint64_t deadline;

	uint8_t state;

	/* IN_Q only fields */
	uint32_t q_pos; /* For O(1) cancelling instead of scanning the list */

	char name[64];
};

struct mctrl_event_loop {
	struct mctrl_event_q_fifo _q;
	struct mctrl_event *_timer_q[MCTRL_EVENT_LOOP_MAX_N];

	uint64_t last_event_at;
	uint64_t n_events_processed;

	uint32_t n__timer_q;
};

typedef int (*mctrl_el_module_init_t)(struct mctrl_instance *instance,
				      struct mctrl_event_loop *master_loop);

struct __attribute__((aligned(16))) mctrl_event_module_register_init {
	const char *module_name;
	mctrl_el_module_init_t init_fptr;
};

#define MCTRL_EVENT_LOOP_MODULE_REGISTER(module_name)                                  \
	__attribute__((section("mctrl_event_register_init"),                           \
		       __used__)) static const struct mctrl_event_module_register_init \
		__init_fn##module_name

void mctrl_el_modules_init(struct mctrl_instance *instance, struct mctrl_event_loop *l);
void mctrl_el_poll(struct mctrl_event_loop *l, uint32_t n_max);
int mctrl_el_schedule_event(struct mctrl_event_loop *l, struct mctrl_event *evt);
int mctrl_el_schedule_event_timed(struct mctrl_event_loop *l, struct mctrl_event *evt,
				  uint64_t deadline_nsecs, uint8_t replace_if_queued);
int mctrl_el_cancel_event(struct mctrl_event_loop *l, struct mctrl_event *evt);

#endif // MOS_EVENT_LOOP_H
