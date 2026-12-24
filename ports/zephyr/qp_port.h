//============================================================================
// QP/C Real-Time Event Framework (RTEF)
//
// Copyright (C) 2005 Quantum Leaps, LLC. All rights reserved.
//
//                    Q u a n t u m  L e a P s
//                    ------------------------
//                    Modern Embedded Software
//
// SPDX-License-Identifier: GPL-3.0-or-later OR LicenseRef-QL-commercial
//
// This software is dual-licensed under the terms of the open-source GNU
// General Public License, version 3 or later (GPL-3.0-or-later), or,
// alternatively, under the terms of one of the closed-source Quantum Leaps
// commercial licenses.
//
// Redistributions in source code must retain this top-level comment block.
//
// NOTE:
// The GPL does NOT permit distributing this code as part of proprietary
// (closed-source) programs. For such use, please contact Quantum Leaps for
// a commercial license, which is an alternative to the GPL designed
// explicitly for closed-source distribution.
//
// Quantum Leaps contact information:
// <www.state-machine.com/licensing>
// <info@state-machine.com>
//============================================================================
#ifndef QP_PORT_H_
#define QP_PORT_H_

#include "qp_config.h"     // QP configuration from the application

#ifdef __cplusplus
    // no-return function specifier (C++11 Standard)
    #define Q_NORETURN  [[ noreturn ]] void

    // static assertion (C++11 Standard)
    #define Q_ASSERT_STATIC(expr_)  static_assert((expr_), "QP static assert")
#else
    // no-return function specifier (C11 Standard)
    #define Q_NORETURN   _Noreturn void

    // static assertion (C11 Standard)
    #define Q_ASSERT_STATIC(expr_)  _Static_assert((expr_), "QP static assert")
#endif

// QActive event queue and thread types
#define QACTIVE_EQUEUE_TYPE  struct k_msgq
#define QACTIVE_THREAD_TYPE  struct k_thread
#define QACTIVE_OS_OBJ_TYPE  QZephyrCtr // see NOTE3

// QF critical section entry/exit for Zephyr, see NOTE1
#define QF_CRIT_STAT         k_spinlock_key_t key_;
#define QF_CRIT_ENTRY()      ((key_) = k_spin_lock(&QF_spinlock))
#define QF_CRIT_EXIT()       k_spin_unlock(&QF_spinlock, key_)
#define QF_CRIT_EST()        ((void)k_spin_lock(&QF_spinlock))

// Q_PRINTK() macro to avoid conflicts with Zephyr's printk()
// when Q_SPY configuration is used
#ifndef Q_SPY
#define Q_PRINTK(fmt_, ...)  printk(fmt_, ##__VA_ARGS__)
#else
#define Q_PRINTK(dummy, ...) ((void)0)
#endif

// include files -------------------------------------------------------------
#include <zephyr/kernel.h> // Zephyr kernel API

// slot accounting for the Zephyr queue of an Active Object, see NOTE3
typedef struct {
    uint16_t nUsed; // # events in the queue plus # slots reserved by posters
    uint16_t len;   // length of the queue [events]
} QZephyrCtr;

#include "qp.h"            // QP platform-independent public interface

// Zephyr spinlock for QF critical section
extern struct k_spinlock QF_spinlock;

#if defined(QF_IDLE) || defined(Q_SPY)
void QF_onIdle(void);
#endif

//============================================================================
// interface used only inside QF implementation, but not in applications
#ifdef QP_IMPL

// scheduler locking, see NOTE2
#define QF_SCHED_STAT_
#define QF_SCHED_LOCK_(dummy) do { \
    if (!k_is_in_isr()) { \
        k_sched_lock();   \
    }                     \
} while (false)

#define QF_SCHED_UNLOCK_() do { \
    if (!k_is_in_isr()) { \
        k_sched_unlock(); \
    }                     \
} while (false)

// QMPool operations
#define QF_EPOOL_TYPE_  QMPool
#define QF_EPOOL_INIT_(p_, poolSto_, poolSize_, evtSize_) \
            (QMPool_init(&(p_), (poolSto_), (poolSize_), (evtSize_)))
#define QF_EPOOL_EVENT_SIZE_(p_)  (QMPool_getBlockSize(&(p_)))
#define QF_EPOOL_GET_(p_, e_, m_, qsId_) \
            ((e_) = (QEvt *)QMPool_get(&(p_), (m_), (qsId_)))
#define QF_EPOOL_PUT_(p_, e_, qsId_) (QMPool_put(&(p_), (e_), (qsId_)))
#define QF_EPOOL_USE_(ePool_)     (QMPool_getUse(ePool_))
#define QF_EPOOL_FREE_(ePool_)    ((uint16_t)(ePool_)->nFree)
#define QF_EPOOL_MIN_(ePool_)     ((uint16_t)(ePool_)->nMin)

#endif // QP_IMPL

//============================================================================
// NOTE1:
// This QP port to Zephyr assumes that Active Objects will use only the
// preemptive Zephyr priorities [0..(CONFIG_NUM_PREEMPT_PRIORITIES - 1U)].
// In this priority numbering, the QP AO priority p maps to the Zephyr
// priority (QF_MAX_ACTIVE - p). The highest QP priority QF_MAX_ACTIVE maps
// to Zephyr priority 0 (highest) and the QP priority 1 (lowest) maps to
// (QF_MAX_ACTIVE - 1). With the QF idle loop (QF_IDLE or Q_SPY), the lowest
// preemptive priority (CONFIG_NUM_PREEMPT_PRIORITIES - 1U) is reserved for
// the idle loop (see QActive_start() in qf_port.c).
//
// NOTE2:
// Zephyr does not support selective scheduler locking up to a given
// priority ceiling. Therefore, this port uses global Zephyr scheduler lock.
// CAUTION: In an SMP configuration (CONFIG_SMP), k_sched_lock() prevents
// preemption only on the calling CPU, so threads on the other CPUs keep
// running. The QF scheduler lock is then NOT a lock across the CPUs. The
// QF critical section (k_spin_lock()) remains safe on SMP.
//
// NOTE3:
// The Zephyr queue API is called outside the QF critical section, so the
// free slots reported by Zephyr can change between checking the margin and
// sending the event. Therefore the port counts the used slots itself: nUsed
// is incremented in the same critical section that checks the margin (which
// reserves the slot *before* the Zephyr call) and is decremented once for
// every received event and for every event refused by Zephyr.
//
// nUsed can exceed len for two reasons: posting without margin is always
// counted, and Zephyr hands an event directly to a waiting thread without
// using a slot, while nUsed counts the event until the thread runs. For that
// reason (len - nUsed) must not be used without checking.
// Both members are 16-bit, which is the largest range of the native QEQueue
// (QEQueueCtr), regardless of QF_EQUEUE_CTR_SIZE. QActive_start()
// limits the queue length, so that nUsed cannot overflow.
//
// nUsed must never be smaller than the number of events in the RTOS queue,
// which is checked by assertions at every post and get. nUsed can be larger,
// because of the slots reserved by posters, so equality cannot be checked.
// Applications must not access the RTOS queue of an AO directly: events sent
// that way trip the assertions, but events removed that way (e.g., flushing
// the queue) are not detected and make posting with margin fail too early.
//

#endif // QP_PORT_H_
