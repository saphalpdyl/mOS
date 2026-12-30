/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2026 saphalpdyl.
 */

#ifndef MOS_RCU_H
#define MOS_RCU_H

/*
 * Guardrails to find basic RCU-related bugs (like forgetting to atomic load) because
 * we are all humans
 */
#define MOS_RCU(T)       \
	struct {         \
		T rcu_v; \
	}
#define MOS_RCU_AS_VAL(v) {.rcu_v = (v)}

#define MOS_RCU_LOAD(f)		    __atomic_load_n(&(f).rcu_v, __ATOMIC_ACQUIRE)
#define MOS_RCU_STORE(f, v)	    __atomic_store_n(&(f).rcu_v, (v), __ATOMIC_RELEASE)
#define MOS_RCU_STORE_RELAXED(f, v) __atomic_store_n(&(f).rcu_v, (v), __ATOMIC_RELAXED)
#define MOS_RCU_STORE_SEQ_CST(f, v) __atomic_store_n(&(f).rcu_v, (v), __ATOMIC_SEQ_CST)

#define MOS_RCU_ADD_FETCH_RELAXED(f, add) \
	__atomic_add_fetch(&(f).rcu_v, add, __ATOMIC_RELAXED) /* lock xadd */
#define MOS_RCU_FETCH_ADD_RELAXED(f, add) __atomic_fetch_add(&(f).rcu_v, add, __ATOMIC_RELAXED)

/*
 * Use this in control plane (repeatdely used scenarios)
 * Since it does hide things, write it explicitly in the dataplane code
 */
#define MOS_RCU_STORE_FENCED(f, v)                                   \
	do {                                                         \
		__atomic_store_n(&(f).rcu_v, (v), __ATOMIC_RELEASE); \
		__atomic_thread_fence(__ATOMIC_SEQ_CST);             \
	} while (0)

#define MOS_RCU_LOAD_ANY(f, ret)	__atomic_load(&(f).rcu_v, ret, __ATOMIC_ACQUIRE)
#define MOS_RCU_STORE_ANY(f, v)		__atomic_store(&(f).rcu_v, (v), __ATOMIC_RELEASE)
#define MOS_RCU_STORE_RELAXED_ANY(f, v) __atomic_store(&(f).rcu_v, (v), __ATOMIC_RELAXED)
#define MOS_RCU_STORE_SEQ_CST_ANY(f, v) __atomic_store(&(f).rcu_v, (v), __ATOMIC_SEQ_CST)

/*
 * Only use when you are absolutely sure that direct access is safe i.e You know what you're doing
 */
#define MOS_RCU_UNSAFE_LOAD(f)	   ((void)__mos_rcu_mark_unsafe_okay, ((f).rcu_v))
#define MOS_RCU_UNSAFE_LOAD_ARR(f) ((void)__mos_rcu_mark_unsafe_okay, &(f)[0].rcu_v)
#define MOS_RCU_UNSAFE_STORE(f, v) ((f).rcu_v) = ((void)__mos_rcu_mark_unsafe_okay, (v))

/* This marker is required at the top of the function/scope the unsafe macros are used in */
#define MOS_RCU_MARK_UNSAFE_OKAY() enum { __mos_rcu_mark_unsafe_okay = 1 }

typedef MOS_RCU(int) mos_atomic_int_t;
typedef MOS_RCU(uint32_t) mos_atomic_u32_t;
typedef MOS_RCU(uint8_t) mos_atomic_u8_t;

#endif // MOS_RCU_H
