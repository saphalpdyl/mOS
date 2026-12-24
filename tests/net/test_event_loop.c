/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <errno.h>
#include <string.h>

#include "mos/mctrl/event_loop.h"

#include "test_common.h"

#define DUE    1ull
#define FUTURE UINT64_MAX

#define EVT(cb, arg)                                                                      \
	(struct mctrl_event)                                                              \
	{                                                                                 \
		.fptr = (cb), .args = (arg), .state = MCTRL_EL_EVENT_STATE_NONE,          \
		.q_pos = UINT32_MAX                                                       \
	}

static struct mctrl_event_loop loop;

static void reset_loop(void)
{
	memset(&loop, 0, sizeof(loop));
}

static void count_cb(struct mctrl_event_loop *l, struct mctrl_event *evt)
{
	(void)l;
	(*(int *)evt->args)++;
}

/* args: struct self, counts runs of its own event */
struct self {
	int n;
	struct mctrl_event evt;
};

static void requeue_cb(struct mctrl_event_loop *l, struct mctrl_event *evt)
{
	struct self *s = evt->args;
	s->n++;
	mctrl_el_schedule_event(l, evt);
}

static void rearm_cb(struct mctrl_event_loop *l, struct mctrl_event *evt)
{
	struct self *s = evt->args;
	s->n++;
	mctrl_el_schedule_event_timed(l, evt, FUTURE - 1, 0);
}

static int in_timer_q(struct mctrl_event *evt)
{
	int found = 0;
	for (uint32_t i = 0; i < loop.n__timer_q; i++)
		found += loop._timer_q[i] == evt;
	return found;
}

/* q */

TEST(test_el_empty_poll_returns)
{
	reset_loop();
	mctrl_el_poll(&loop, 8);
	CHECK(mctrl_event_q_count(&loop._q) == 0);
}

TEST(test_el_q_runs_once)
{
	reset_loop();
	int n = 0;
	struct mctrl_event e = EVT(count_cb, &n);

	CHECK(mctrl_el_schedule_event(&loop, &e) == 0);
	CHECK(e.state == MCTRL_EL_EVENT_STATE_IN_Q);

	mctrl_el_poll(&loop, 8);
	CHECK(n == 1);
	CHECK(e.state == MCTRL_EL_EVENT_STATE_NONE);

	mctrl_el_poll(&loop, 8);
	CHECK(n == 1);
}

TEST(test_el_q_double_schedule)
{
	reset_loop();
	int n = 0;
	struct mctrl_event e = EVT(count_cb, &n);

	CHECK(mctrl_el_schedule_event(&loop, &e) == 0);
	CHECK(mctrl_el_schedule_event(&loop, &e) == -EALREADY);

	mctrl_el_poll(&loop, 8);
	CHECK(n == 1);
}

TEST(test_el_q_cancel)
{
	reset_loop();
	int n = 0;
	struct mctrl_event e = EVT(count_cb, &n);

	mctrl_el_schedule_event(&loop, &e);
	CHECK(mctrl_el_cancel_event(&loop, &e) == 0);
	CHECK(e.state == MCTRL_EL_EVENT_STATE_NONE);

	mctrl_el_poll(&loop, 8);
	CHECK(n == 0);

	/* Can be scheduled again after a cancel */
	CHECK(mctrl_el_schedule_event(&loop, &e) == 0);
	mctrl_el_poll(&loop, 8);
	CHECK(n == 1);
}

TEST(test_el_q_budget)
{
	reset_loop();
	int a = 0, b = 0, c = 0;
	struct mctrl_event ea = EVT(count_cb, &a);
	struct mctrl_event eb = EVT(count_cb, &b);
	struct mctrl_event ec = EVT(count_cb, &c);

	mctrl_el_schedule_event(&loop, &ea);
	mctrl_el_schedule_event(&loop, &eb);
	mctrl_el_schedule_event(&loop, &ec);

	mctrl_el_poll(&loop, 2);
	CHECK(a == 1 && b == 1 && c == 0);
	CHECK(ec.state == MCTRL_EL_EVENT_STATE_IN_Q);

	mctrl_el_poll(&loop, 2);
	CHECK(c == 1);
}

/* Queued during a pass waits for the next one */
TEST(test_el_q_self_requeue_waits)
{
	reset_loop();
	struct self s = {0};
	s.evt = EVT(requeue_cb, &s);

	mctrl_el_schedule_event(&loop, &s.evt);

	mctrl_el_poll(&loop, 8);
	CHECK(s.n == 1);
	CHECK(s.evt.state == MCTRL_EL_EVENT_STATE_IN_Q);

	mctrl_el_poll(&loop, 8);
	CHECK(s.n == 2);
}

TEST(test_el_q_wraparound)
{
	reset_loop();
	int n = 0;
	struct mctrl_event e = EVT(count_cb, &n);

	for (int i = 0; i < 3 * MCTRL_EVENT_LOOP_MAX_N; i++) {
		mctrl_el_schedule_event(&loop, &e);
		mctrl_el_poll(&loop, 8);
	}
	CHECK(n == 3 * MCTRL_EVENT_LOOP_MAX_N);
}

/* Cancel after the ring wrapped: q_pos must be masked */
TEST(test_el_q_cancel_after_wrap)
{
	reset_loop();
	int n = 0;
	struct mctrl_event e = EVT(count_cb, &n);

	for (int i = 0; i < MCTRL_EVENT_LOOP_MAX_N + 3; i++) {
		mctrl_el_schedule_event(&loop, &e);
		mctrl_el_poll(&loop, 8);
	}
	n = 0;

	mctrl_el_schedule_event(&loop, &e);
	mctrl_el_cancel_event(&loop, &e);
	mctrl_el_poll(&loop, 8);
	CHECK(n == 0);
}

/* timer_q */

TEST(test_el_timer_future_not_run)
{
	reset_loop();
	int n = 0;
	struct mctrl_event e = EVT(count_cb, &n);

	CHECK(mctrl_el_schedule_event_timed(&loop, &e, FUTURE, 0) == 0);

	mctrl_el_poll(&loop, 8);
	CHECK(n == 0);
	CHECK(e.state == MCTRL_EL_EVENT_STATE_IN_TIMER_Q);
	CHECK(in_timer_q(&e) == 1);
}

TEST(test_el_timer_due_runs_once)
{
	reset_loop();
	int n = 0;
	struct mctrl_event e = EVT(count_cb, &n);

	mctrl_el_schedule_event_timed(&loop, &e, DUE, 0);

	mctrl_el_poll(&loop, 8);
	CHECK(n == 1);
	CHECK(e.state == MCTRL_EL_EVENT_STATE_NONE);
	CHECK(loop.n__timer_q == 0);

	mctrl_el_poll(&loop, 8);
	CHECK(n == 1);
}

TEST(test_el_timer_mixed)
{
	reset_loop();
	int a = 0, b = 0, c = 0;
	struct mctrl_event ea = EVT(count_cb, &a);
	struct mctrl_event eb = EVT(count_cb, &b);
	struct mctrl_event ec = EVT(count_cb, &c);

	mctrl_el_schedule_event_timed(&loop, &ea, DUE, 0);
	mctrl_el_schedule_event_timed(&loop, &eb, FUTURE, 0);
	mctrl_el_schedule_event_timed(&loop, &ec, DUE, 0);

	mctrl_el_poll(&loop, 8);
	CHECK(a == 1 && b == 0 && c == 1);
	CHECK(loop.n__timer_q == 1);
	CHECK(in_timer_q(&eb) == 1);
}

/* Due event in the middle re-arms itself: nothing may be lost or doubled */
TEST(test_el_timer_rearm_in_middle)
{
	reset_loop();
	int a = 0, c = 0;
	struct self s = {0};
	struct mctrl_event ea = EVT(count_cb, &a);
	struct mctrl_event ec = EVT(count_cb, &c);
	s.evt = EVT(rearm_cb, &s);

	mctrl_el_schedule_event_timed(&loop, &ea, FUTURE, 0);
	mctrl_el_schedule_event_timed(&loop, &s.evt, DUE, 0);
	mctrl_el_schedule_event_timed(&loop, &ec, FUTURE, 0);

	mctrl_el_poll(&loop, 8);
	CHECK(s.n == 1);
	CHECK(loop.n__timer_q == 3);
	CHECK(in_timer_q(&ea) == 1 && in_timer_q(&s.evt) == 1 && in_timer_q(&ec) == 1);
	CHECK(s.evt.state == MCTRL_EL_EVENT_STATE_IN_TIMER_Q);
	CHECK(s.evt.deadline == FUTURE - 1);

	mctrl_el_poll(&loop, 8);
	CHECK(s.n == 1);
}

TEST(test_el_timer_cancel_middle)
{
	reset_loop();
	int a = 0, b = 0, c = 0;
	struct mctrl_event ea = EVT(count_cb, &a);
	struct mctrl_event eb = EVT(count_cb, &b);
	struct mctrl_event ec = EVT(count_cb, &c);

	mctrl_el_schedule_event_timed(&loop, &ea, DUE, 0);
	mctrl_el_schedule_event_timed(&loop, &eb, DUE, 0);
	mctrl_el_schedule_event_timed(&loop, &ec, DUE, 0);

	CHECK(mctrl_el_cancel_event(&loop, &eb) == 0);
	CHECK(eb.state == MCTRL_EL_EVENT_STATE_NONE);
	CHECK(loop.n__timer_q == 2);
	CHECK(in_timer_q(&eb) == 0);

	mctrl_el_poll(&loop, 8);
	CHECK(a == 1 && b == 0 && c == 1);
}

TEST(test_el_timer_replace)
{
	reset_loop();
	int n = 0;
	struct mctrl_event e = EVT(count_cb, &n);

	mctrl_el_schedule_event_timed(&loop, &e, FUTURE, 0);
	CHECK(mctrl_el_schedule_event_timed(&loop, &e, FUTURE - 5, 0) == -EALREADY);
	CHECK(mctrl_el_schedule_event_timed(&loop, &e, DUE, 1) == 0);
	CHECK(loop.n__timer_q == 1);

	mctrl_el_poll(&loop, 8);
	CHECK(n == 1);
}

TEST(test_el_timer_full)
{
	reset_loop();
	int n = 0;
	static struct mctrl_event evts[MCTRL_EVENT_LOOP_MAX_N + 1];

	for (int i = 0; i <= MCTRL_EVENT_LOOP_MAX_N; i++)
		evts[i] = EVT(count_cb, &n);

	for (int i = 0; i < MCTRL_EVENT_LOOP_MAX_N; i++)
		CHECK(mctrl_el_schedule_event_timed(&loop, &evts[i], FUTURE, 0) == 0);

	struct mctrl_event *last = &evts[MCTRL_EVENT_LOOP_MAX_N];
	CHECK(mctrl_el_schedule_event_timed(&loop, last, FUTURE, 0) == -ENOBUFS);
	CHECK(last->state == MCTRL_EL_EVENT_STATE_NONE);
}
