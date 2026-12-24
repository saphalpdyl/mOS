/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include "mos/mctrl/event_loop.h"

#include "mos/common.h"
#include "mos/mlib/core/log.h"

extern const struct mctrl_event_module_register_init __start_mctrl_event_register_init[]
	__attribute__((weak));
extern const struct mctrl_event_module_register_init __stop_mctrl_event_register_init[]
	__attribute__((weak));

void mctrl_el_modules_init(struct mctrl_instance *instance, struct mctrl_event_loop *l)
{
	for (const struct mctrl_event_module_register_init *reg = __start_mctrl_event_register_init;
	     reg < __stop_mctrl_event_register_init; reg++) {
		MLIB_LOG_INFO("event_loop: initializing registered module %s", reg->module_name);
		reg->init_fptr(instance, l);
	}
}

int mctrl_el_schedule_event(struct mctrl_event_loop *l, struct mctrl_event *evt)
{
	if (!(evt->state == MCTRL_EL_EVENT_STATE_NONE)) /* Already queued */
		return -EALREADY;

	evt->q_pos = l->_q.tail;

	if (mctrl_event_q_push(&l->_q, evt) != 0) {
		MLIB_LOG_ERR("failed push event");
		evt->q_pos = UINT32_MAX;
		return -ENOBUFS;
	}

	evt->reg_at = MOS_TIME_NOW_NS();
	evt->deadline = 0;
	evt->state = MCTRL_EL_EVENT_STATE_IN_Q;

	return 0;
}

int mctrl_el_schedule_event_timed(struct mctrl_event_loop *l, struct mctrl_event *evt,
				  uint64_t deadline_nsecs, uint8_t replace_if_queued)
{
	MOS_ASSERT(evt != NULL);

	if (!(evt->state == MCTRL_EL_EVENT_STATE_NONE) && !replace_if_queued)
		return -EALREADY;

	/* We're asserting that an event cannot be cross queue for now */
	MOS_ASSERT(evt->state != MCTRL_EL_EVENT_STATE_IN_Q);

	if (evt->state == MCTRL_EL_EVENT_STATE_NONE) {
		if (l->n__timer_q >= MCTRL_EVENT_LOOP_MAX_N) {
			MLIB_LOG_ERR("event_loop: failed to push timed event; event loop full ");
			return -ENOBUFS;
		}

		/* Only push if the event was not enqueued */
		l->_timer_q[l->n__timer_q] = evt;
		l->n__timer_q++;
	}

	/* No moving required since we scan the whole arr */
	evt->reg_at = MOS_TIME_NOW_NS();
	evt->deadline = deadline_nsecs;
	evt->state = MCTRL_EL_EVENT_STATE_IN_TIMER_Q;

	return 0;
}

static __mos_always_inline __attribute__((__used__)) void
mctrl_el_timer_q_remove_and_swap_last(struct mctrl_event_loop *l, uint32_t i)
{
	uint8_t is_last_ele = i == l->n__timer_q - 1 ? 1 : 0;
	l->_timer_q[i] = NULL;

	if (!is_last_ele) {
		l->_timer_q[i] = l->_timer_q[l->n__timer_q - 1];
		l->_timer_q[l->n__timer_q - 1] = NULL;
	}

	l->n__timer_q--;
}

int mctrl_el_cancel_event(struct mctrl_event_loop *l, struct mctrl_event *evt)
{
	if (evt->state == MCTRL_EL_EVENT_STATE_NONE)
		/* Nothing to cancel */
		return 0;

	switch (evt->state) {
	case MCTRL_EL_EVENT_STATE_IN_Q:
		MOS_ASSERT(evt->q_pos != UINT32_MAX);

		struct mctrl_event **slot = mctrl_event_q_get_item_at(&l->_q, evt->q_pos);
		if (slot && *slot != NULL)
			*slot = NULL;

		evt->q_pos = UINT32_MAX;

		break;

	case MCTRL_EL_EVENT_STATE_IN_TIMER_Q:
		for (uint32_t i = 0; i < l->n__timer_q; i++) {
			if (l->_timer_q[i] != evt)
				continue;

			mctrl_el_timer_q_remove_and_swap_last(l, i);

			evt->deadline = 0;
			break;
		}
		break;
	default:
		MLIB_LOG_ERR("event_loop: cancel hit an unexpected state: state=%d", evt->state);
		return -1;
	}

	evt->state = MCTRL_EL_EVENT_STATE_NONE;
	evt->reg_at = 0;

	return 0;
}

void mctrl_el_poll(struct mctrl_event_loop *l, uint32_t n_max)
{
	/* Drain event queue first */
	uint64_t now = MOS_TIME_NOW_NS();
	for (uint32_t i = l->n__timer_q; i-- > 0;) {
		struct mctrl_event *evt = l->_timer_q[i];
		if (!evt)
			continue;

		MOS_ASSERT(evt->deadline != 0);

		/* Timed event can enqueue more timed events */
		if (evt->deadline <= now && evt->state == MCTRL_EL_EVENT_STATE_IN_TIMER_Q) {

			mctrl_el_timer_q_remove_and_swap_last(l, i);

			MOS_ASSERT(evt->fptr != NULL);
			evt->state = MCTRL_EL_EVENT_STATE_NONE;

			evt->fptr(l, evt);
			l->n_events_processed++;
			l->last_event_at = now;

			/* Callbacks might need to see what the previous deadline was, so we only
			 * zero it after the callback has been called and nothing was rearmed */
			if (evt->state == MCTRL_EL_EVENT_STATE_NONE) {
				evt->deadline = 0;
			}
		}
	}

	uint32_t n_processed = 0;
	struct mctrl_event *evt = NULL;

	/* Ensuring that events queued this pass do not run */
	uint32_t budget = n_max;
	uint32_t q_count = mctrl_event_q_count(&l->_q);
	if (q_count < n_max)
		budget = q_count;

	while (n_processed < budget && mctrl_event_q_pop(&l->_q, &evt) == 0) {
		if (evt == NULL) {
			continue;
		}

		MOS_ASSERT(evt->deadline == 0); /* Ordered events can't be timed */
		MOS_ASSERT(evt->fptr != NULL);

		evt->state = MCTRL_EL_EVENT_STATE_NONE;
		evt->q_pos = UINT32_MAX;

		evt->fptr(l, evt);
		l->last_event_at = now;

		n_processed++;
	}
}