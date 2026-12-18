/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "mos/mlib/core/ring.h"

#include "test_common.h"

#define N 8 /* small ring, so wraps and full come quickly */

/* buf_idx carries a sequence number, so order, gaps and duplicates are easy to check */
static struct mlib_ring_desc desc_of(uint32_t seq)
{
	return (struct mlib_ring_desc){.buf_idx = seq, .metadata = ~seq};
}

static void ring_setup(struct mlib_ring *ring, uint32_t thres)
{
	memset(ring, 0, sizeof(*ring));
	CHECK(mlib_ring_init(ring, N, thres) == 0);
}

static void ring_destroy(struct mlib_ring *ring)
{
	free(ring->data);
	ring->data = NULL;
}

/* Adds n descs numbered from seq; returns what add returned */
static int add_seq(struct mlib_ring *ring, uint32_t seq, uint32_t n)
{
	struct mlib_ring_desc descs[N * 2];
	uint8_t should_clean;

	for (uint32_t i = 0; i < n; i++)
		descs[i] = desc_of(seq + i);

	return mlib_ring_add(ring, descs, n, &should_clean);
}

/* Fetches up to max, checks they are numbered from seq, acks them all; returns how many */
static uint32_t fetch_ack_seq(struct mlib_ring *ring, uint32_t seq, uint32_t max)
{
	struct mlib_ring_desc out[N * 2];

	uint32_t n = mlib_ring_fetch(ring, out, max);
	for (uint32_t i = 0; i < n; i++) {
		CHECK(out[i].buf_idx == seq + i);
		CHECK(out[i].metadata == ~(seq + i));
	}

	CHECK(mlib_ring_ack_fetch(ring, n) == 0);
	return n;
}

/* Cleans up to max, checks they are numbered from seq, acks them all; returns how many */
static uint32_t clean_ack_seq(struct mlib_ring *ring, uint32_t seq, uint32_t max)
{
	uint32_t out[N * 2];

	uint32_t n = mlib_ring_clean(ring, out, max);
	for (uint32_t i = 0; i < n; i++)
		CHECK(out[i] == seq + i);

	mlib_ring_ack_clean(ring, n);
	return n;
}

/* ---------------------------------------------------------------- init */

TEST(test_ring_init_rejects_bad_sizes)
{
	struct mlib_ring ring;

	memset(&ring, 0, sizeof(ring));
	CHECK(mlib_ring_init(&ring, 0, 0) == -EINVAL);
	CHECK(mlib_ring_init(&ring, 12, 0) == -EINVAL);
	CHECK(mlib_ring_init(&ring, 7, 0) == -EINVAL);

	/* Garbage in the struct, as with an uninitialized local */
	memset(&ring, 0xAB, sizeof(ring));
	CHECK(mlib_ring_init(&ring, N, 0) == 0);

	MOS_RCU_MARK_UNSAFE_OKAY();
	CHECK(MOS_RCU_UNSAFE_LOAD(ring.head) == 0);
	CHECK(MOS_RCU_UNSAFE_LOAD(ring.tail) == 0);
	CHECK(ring.clean == 0);
	CHECK(ring.n_desc == N);
	CHECK(ring.data != NULL);

	ring_destroy(&ring);
}

TEST(test_ring_layout_one_line_per_writer)
{
	struct mlib_ring ring;

	/* head (ccore) and tail/clean (dcore) must never share a cache line */
	uintptr_t head_line = (uintptr_t)&ring.head / MLIB_CACHE_LINE_SIZE;
	uintptr_t tail_line = (uintptr_t)&ring.tail / MLIB_CACHE_LINE_SIZE;
	uintptr_t clean_line = (uintptr_t)&ring.clean / MLIB_CACHE_LINE_SIZE;

	CHECK(head_line != tail_line);
	CHECK(tail_line == clean_line);
}

/* ---------------------------------------------------------------- single thread */

TEST(test_ring_empty)
{
	struct mlib_ring ring;
	struct mlib_ring_desc out[N];
	uint32_t cleaned[N];

	ring_setup(&ring, 0);

	CHECK(mlib_ring_fetch(&ring, out, N) == 0);
	CHECK(mlib_ring_clean(&ring, cleaned, N) == 0);

	ring_destroy(&ring);
}

TEST(test_ring_add_fetch_clean_roundtrip)
{
	struct mlib_ring ring;

	ring_setup(&ring, 0);

	CHECK(add_seq(&ring, 100, 3) == 3);
	CHECK(fetch_ack_seq(&ring, 100, N) == 3);
	CHECK(clean_ack_seq(&ring, 100, N) == 3);

	/* Everything handed back: empty again */
	struct mlib_ring_desc out[N];
	uint32_t cleaned[N];
	CHECK(mlib_ring_fetch(&ring, out, N) == 0);
	CHECK(mlib_ring_clean(&ring, cleaned, N) == 0);

	ring_destroy(&ring);
}

TEST(test_ring_full)
{
	struct mlib_ring ring;

	ring_setup(&ring, 0);

	/* Free-running counters: all N slots usable, none wasted */
	CHECK(add_seq(&ring, 0, N) == N);
	CHECK(add_seq(&ring, N, 1) == -1);

	/* Consumed but not cleaned still counts as in use */
	CHECK(fetch_ack_seq(&ring, 0, 2) == 2);
	CHECK(add_seq(&ring, N, 1) == -1);

	CHECK(clean_ack_seq(&ring, 0, N) == 2);
	CHECK(add_seq(&ring, N, 2) == 2);
	CHECK(add_seq(&ring, N + 2, 1) == -1);

	ring_destroy(&ring);
}

TEST(test_ring_partial_add)
{
	struct mlib_ring ring;

	ring_setup(&ring, 0);

	CHECK(add_seq(&ring, 0, 5) == 5);
	CHECK(add_seq(&ring, 5, 4) == 3); /* only 3 free */

	CHECK(fetch_ack_seq(&ring, 0, N) == N);

	ring_destroy(&ring);
}

TEST(test_ring_clean_stops_at_head)
{
	struct mlib_ring ring;
	struct mlib_ring_desc out[N];
	uint32_t cleaned[N];

	ring_setup(&ring, 0);

	CHECK(add_seq(&ring, 0, 4) == 4);

	/* ccore holds all 4 but only finished 2: only those 2 may be freed */
	CHECK(mlib_ring_fetch(&ring, out, N) == 4);
	CHECK(mlib_ring_ack_fetch(&ring, 2) == 0);

	CHECK(clean_ack_seq(&ring, 0, N) == 2);
	CHECK(mlib_ring_clean(&ring, cleaned, N) == 0);

	ring_destroy(&ring);
}

TEST(test_ring_max_items_respected)
{
	struct mlib_ring ring;

	ring_setup(&ring, 0);

	CHECK(add_seq(&ring, 0, 6) == 6);
	CHECK(fetch_ack_seq(&ring, 0, 2) == 2);
	CHECK(fetch_ack_seq(&ring, 2, 3) == 3);
	CHECK(fetch_ack_seq(&ring, 5, 3) == 1);

	CHECK(clean_ack_seq(&ring, 0, 4) == 4);
	CHECK(clean_ack_seq(&ring, 4, 4) == 2);

	ring_destroy(&ring);
}

TEST(test_ring_wrap_many_rounds)
{
	struct mlib_ring ring;

	ring_setup(&ring, 0);

	/* 5 per round against 8 slots: every round starts at a different slot */
	uint32_t seq = 0;
	for (int round = 0; round < 1000; round++) {
		CHECK(add_seq(&ring, seq, 5) == 5);
		CHECK(fetch_ack_seq(&ring, seq, N) == 5);
		CHECK(clean_ack_seq(&ring, seq, N) == 5);
		seq += 5;
	}

	MOS_RCU_MARK_UNSAFE_OKAY();
	CHECK(MOS_RCU_UNSAFE_LOAD(ring.tail) == 5000);
	CHECK(MOS_RCU_UNSAFE_LOAD(ring.head) == 5000);
	CHECK(ring.clean == 5000);

	ring_destroy(&ring);
}

TEST(test_ring_should_clean_threshold)
{
	struct mlib_ring ring;
	struct mlib_ring_desc d = desc_of(0);
	uint8_t should_clean = 0xFF;

	ring_setup(&ring, 2); /* ask to clean once 2 or fewer slots are free */

	for (int i = 0; i < 5; i++) {
		CHECK(mlib_ring_add(&ring, &d, 1, &should_clean) == 1);
		CHECK(should_clean == 0); /* 3..7 free */
	}

	CHECK(mlib_ring_add(&ring, &d, 1, &should_clean) == 1);
	CHECK(should_clean == 1); /* 2 free */

	CHECK(mlib_ring_add(&ring, &d, 1, &should_clean) == 1);
	CHECK(should_clean == 1); /* 1 free */

	ring_destroy(&ring);
}

/* The counters are 64-bit: crossing 2^32 must not truncate anything */
TEST(test_ring_counters_past_2_32)
{
	struct mlib_ring ring;

	ring_setup(&ring, 0);

	const uint64_t start = (1ULL << 32) - 3;
	MOS_RCU_MARK_UNSAFE_OKAY();
	MOS_RCU_UNSAFE_STORE(ring.head, start);
	MOS_RCU_UNSAFE_STORE(ring.tail, start);
	ring.clean = start;

	uint32_t seq = 0;
	for (int round = 0; round < 4; round++) {
		CHECK(add_seq(&ring, seq, 5) == 5);
		CHECK(fetch_ack_seq(&ring, seq, N) == 5);
		CHECK(clean_ack_seq(&ring, seq, N) == 5);
		seq += 5;
	}

	CHECK(MOS_RCU_UNSAFE_LOAD(ring.tail) == start + 20);
	CHECK(MOS_RCU_UNSAFE_LOAD(ring.head) == start + 20);
	CHECK(ring.clean == start + 20);

	/* Still knows full and empty on the far side */
	CHECK(add_seq(&ring, seq, N) == N);
	CHECK(add_seq(&ring, seq + N, 1) == -1);

	ring_destroy(&ring);
}

#ifndef NDEBUG
TEST(test_ring_debug_rejects_overruns)
{
	struct mlib_ring ring;

	ring_setup(&ring, 0);

	CHECK(add_seq(&ring, 0, 3) == 3);

	/* Acking more than is waiting is refused and leaves head alone */
	CHECK(mlib_ring_ack_fetch(&ring, 4) == -EINVAL);
	MOS_RCU_MARK_UNSAFE_OKAY();
	CHECK(MOS_RCU_UNSAFE_LOAD(ring.head) == 0);

	/* Cleaning ahead of head is refused and leaves clean alone */
	CHECK(mlib_ring_ack_fetch(&ring, 2) == 0);
	mlib_ring_ack_clean(&ring, 3);
	CHECK(ring.clean == 0);

	ring_destroy(&ring);
}
#endif

/* ---------------------------------------------------------------- two threads */

/*
 * One thread plays the dcore, one the ccore. buf_idx points into a shared payload array that
 * stands in for the dcore's buffer pool:
 *  - producer writes payload[buf] = seq with a plain store, then adds; the ccore must see it
 *    (release/acquire on tail)
 *  - ccore reads payload[buf] twice, before and after its other work, then acks; the producer
 *    only rewrites buf after clean returned it (release/acquire on head). If it ever rewrote
 *    early, the ccore's two reads would differ
 */
#define STRESS_RING  64
#define STRESS_BUFS  (STRESS_RING * 2)
#define STRESS_ITEMS 10000000u
#define STRESS_BATCH 16

struct stress {
	struct mlib_ring ring;
	uint64_t payload[STRESS_BUFS];

	/* Written by one thread each, read only after join */
	uint64_t producer_errors;
	uint64_t consumer_errors;
	uint64_t consumer_received;
};

static void *stress_producer(void *arg)
{
	struct stress *s = arg;

	/* Free buffer stack, private to the producer, like a dcore's pool */
	uint32_t free_bufs[STRESS_BUFS];
	uint32_t n_free = STRESS_BUFS;
	for (uint32_t i = 0; i < STRESS_BUFS; i++)
		free_bufs[i] = i;

	uint32_t cleaned[STRESS_BATCH];
	uint64_t seq = 0;

	while (seq < STRESS_ITEMS) {
		uint32_t n_got = mlib_ring_clean(&s->ring, cleaned, STRESS_BATCH);
		for (uint32_t i = 0; i < n_got; i++)
			free_bufs[n_free++] = cleaned[i];
		mlib_ring_ack_clean(&s->ring, n_got);

		if (n_free == 0)
			continue;

		uint32_t buf = free_bufs[--n_free];
		s->payload[buf] = seq;

		struct mlib_ring_desc d = {.buf_idx = buf, .metadata = (uint32_t)seq};
		uint8_t should_clean;
		int res = mlib_ring_add(&s->ring, &d, 1, &should_clean);
		if (res == 1) {
			seq++;
		} else if (res == -1) {
			free_bufs[n_free++] = buf; /* full; clean and try again */
		} else {
			s->producer_errors++;
			break;
		}
	}

	return NULL;
}

static void *stress_consumer(void *arg)
{
	struct stress *s = arg;
	struct mlib_ring_desc batch[STRESS_BATCH];
	uint64_t expect = 0;

	while (expect < STRESS_ITEMS) {
		uint32_t n = mlib_ring_fetch(&s->ring, batch, STRESS_BATCH);
		if (n == 0)
			continue;

		uint64_t first_read[STRESS_BATCH];
		for (uint32_t i = 0; i < n; i++) {
			first_read[i] = s->payload[batch[i].buf_idx];
			if (batch[i].metadata != (uint32_t)(expect + i) ||
			    first_read[i] != expect + i)
				s->consumer_errors++;
		}

		/* Still ours until acked: the producer must not have touched them */
		for (uint32_t i = 0; i < n; i++) {
			if (s->payload[batch[i].buf_idx] != first_read[i])
				s->consumer_errors++;
		}

		if (mlib_ring_ack_fetch(&s->ring, n) != 0)
			s->consumer_errors++;

		expect += n;
		s->consumer_received += n;
	}

	return NULL;
}

TEST(test_ring_spsc_two_threads)
{
	struct stress *s = aligned_alloc(MLIB_CACHE_LINE_SIZE, sizeof(*s));
	CHECK(s != NULL);
	if (!s)
		return;

	memset(s, 0, sizeof(*s));
	CHECK(mlib_ring_init(&s->ring, STRESS_RING, 0) == 0);

	pthread_t producer, consumer;
	CHECK(pthread_create(&consumer, NULL, stress_consumer, s) == 0);
	CHECK(pthread_create(&producer, NULL, stress_producer, s) == 0);
	pthread_join(producer, NULL);
	pthread_join(consumer, NULL);

	CHECK(s->producer_errors == 0);
	CHECK(s->consumer_errors == 0);
	CHECK(s->consumer_received == STRESS_ITEMS);

	free(s->ring.data);
	free(s);
}
