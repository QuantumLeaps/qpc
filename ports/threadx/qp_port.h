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

// ThreadX event queue and thread types
#define QACTIVE_EQUEUE_TYPE     TX_QUEUE
#define QACTIVE_THREAD_TYPE     TX_THREAD
#define QACTIVE_OS_OBJ_TYPE     QThreadXCtr // see NOTE4

// QF priority offset within ThreadX priority numbering scheme
#define QF_TX_PRIO_OFFSET       2U

#ifndef QF_MAX_ACTIVE
    #define QF_MAX_ACTIVE    (TX_MAX_PRIORITIES - QF_TX_PRIO_OFFSET)
#else
    #error QF_MAX_ACTIVE shouild not be externally defined in QP-ThreadX port
#endif

// mapping between QF-priority and TX-priority, see NOTE1
#define QF_TO_TX_PRIO_MAP(qp_prio_) \
    (TX_MAX_PRIORITIES - QF_TX_PRIO_OFFSET - (qp_prio_))

// mapping between TX-priority and QF-priority, see NOTE1
#define TX_TO_QF_PRIO_MAP(tx_prio_) \
    (TX_MAX_PRIORITIES - QF_TX_PRIO_OFFSET - (tx_prio_))

// QF critical section for ThreadX, see NOTE3
#define QF_CRIT_STAT     UINT int_ctrl_;
#define QF_CRIT_ENTRY()  (int_ctrl_ = tx_interrupt_control(TX_INT_DISABLE))
#define QF_CRIT_EXIT()   ((void)tx_interrupt_control(int_ctrl_))
#define QF_CRIT_EST()    ((void)tx_interrupt_control(TX_INT_DISABLE))

// include files -------------------------------------------------------------
#include "tx_api.h"        // ThreadX API

// slot accounting for the ThreadX queue of an Active Object, see NOTE4
typedef struct {
    USHORT nUsed; // # events in the queue plus # slots reserved by posters
    USHORT len;   // length of the queue [events]
} QThreadXCtr;

#include "qp.h"            // QP platform-independent public interface

enum ThreadX_ThreadAttrs {
    THREAD_NAME_ATTR
};

//============================================================================
// interface used only inside QF implementation, but not in applications
#ifdef QP_IMPL

// ThreadX-specific scheduler locking
#define QF_SCHED_STAT_ QFSchedLock lockStat_;
#define QF_SCHED_LOCK_(prio_) do {            \
    if (TX_THREAD_GET_SYSTEM_STATE() != 0U) { \
        lockStat_.lockPrio = 0U;              \
    } else {                                  \
        QFSchedLock_(&lockStat_, (prio_));    \
    }                                         \
} while (false)

#define QF_SCHED_UNLOCK_() do {     \
    if (lockStat_.lockPrio != 0U) { \
        QFSchedUnlock_(&lockStat_); \
    }                               \
} while (false)

typedef struct {
    uint_fast8_t lockPrio;   // lock prio [QF numbering scheme]
    UINT prevThre;           // previous preemption threshold
    TX_THREAD *lockHolder;   // the thread holding the lock
} QFSchedLock;

// internal implementation of scheduler locking/unlocking
void QFSchedLock_(QFSchedLock * const lockStat, uint_fast8_t prio);
void QFSchedUnlock_(QFSchedLock const * const lockStat);
// internal TX interrupt counter for TX_THREAD_GET_SYSTEM_STATE()
extern ULONG _tx_thread_system_state;

// QMPool operations
#define QF_EPOOL_TYPE_  QMPool
#define QF_EPOOL_INIT_(p_, poolSto_, poolSize_, evtSize_) \
            (QMPool_init(&(p_), (poolSto_), (poolSize_), (evtSize_)))
#define QF_EPOOL_EVENT_SIZE_(p_)  (QMPool_getBlockSize(&(p_)))
#define QF_EPOOL_GET_(p_, e_, m_, qsId_) \
            ((e_) = (QEvt *)QMPool_get(&(p_), (m_), (qsId_)))
#define QF_EPOOL_PUT_(p_, e_, qsId_) (QMPool_put(&(p_), (e_), (qsId_)))
#define QF_EPOOL_USE_(ePool_)   (QMPool_getUse(ePool_))
#define QF_EPOOL_FREE_(ePool_)  ((uint16_t)(ePool_)->nFree)
#define QF_EPOOL_MIN_(ePool_)   ((uint16_t)(ePool_)->nMin)

#endif // QP_IMPL

//============================================================================
// NOTE1:
// Because the ThreadX priority numbering is "upside down" compared
// to the QP priority numbering, the ThreadX priority for an active object
// thread is calculated as specified in the macro QF_TO_TX_PRIO_MAP(prio_).
// This mapping leaves the QF_TX_PRIO_OFFSET number of lowest-priority
// ThreadX threads NOT available as threads for QP Active Objects. The use
// of such lowest-priority ThreadX threads is, for example, to emulate idle
// thread, etc.
//
// NOTE3:
// The ThreadX critical section must be able to nest, which is the case with
// the tx_interrupt_control() API.
//
// NOTE4:
// The ThreadX queue API must be called outside the QF critical section, so
// the free slots reported by ThreadX can change between checking the margin
// and sending the event. Therefore the port counts the used slots itself:
// nUsed is incremented in the same critical section that checks the margin
// (which reserves the slot *before* the ThreadX call) and is decremented once
// for every received event and for every event refused by ThreadX.
//
// nUsed can exceed len for two reasons: posting with QF_NO_MARGIN is always
// counted, and ThreadX hands an event directly to a waiting thread without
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

