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

#include "qp_config.h"  // QP configuration from the application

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

// QActive event queue type
#define QACTIVE_EQUEUE_TYPE  QEQueue
// QACTIVE_OS_OBJ_TYPE  not used in this port
// QACTIVE_THREAD_TYPE  not used in this port

// QF critical section (save-and-restore form; checks and error ids as in ARM Cortex-M)
#define QF_CRIT_STAT         QCritStatus critStat_;
#define QF_CRIT_ENTRY()      (critStat_ = QF_critEntry())
#define QF_CRIT_EXIT()       (QF_critExit(critStat_))
#define QF_CRIT_EST()        ((void)QF_critEntry())

// QF "interrupt disabling/enabling" (checks and error ids as in ARM Cortex-M ports)
#define QF_INT_DISABLE()     (QF_intDisable())
#define QF_INT_ENABLE()      (QF_intEnable())

// QF_LOG2 - built-in for ARMv7M+ architectures
#if (__ARM_ARCH > 6)
    #define QF_LOG2(n_)  ((uint_fast8_t)(32 - __builtin_clz((unsigned)(n_))))
#endif // (__ARM_ARCH > 6)

// include files -------------------------------------------------------------
#include "qp.h"        // QP platform-independent public interface

typedef uint_fast8_t QCritStatus;
void QF_intDisable(void);
void QF_intEnable(void);
QCritStatus QF_critEntry(void);
void QF_critExit(QCritStatus critStat);

//============================================================================
// interface used only inside QF implementation, but not in applications

#ifdef QP_IMPL

// QUTest scheduler locking
#define QF_SCHED_STAT_ QSchedStatus lockStat_;
#define QF_SCHED_LOCK_(ceil_) (lockStat_ = QF_schedLock((ceil_)))
#define QF_SCHED_UNLOCK_()    (QF_schedUnlock(lockStat_))

typedef uint_fast8_t QSchedStatus;
QSchedStatus QF_schedLock(uint_fast8_t const ceiling);
void QF_schedUnlock(QSchedStatus const prevCeil);

// native QEQueue operations
#define QACTIVE_EQUEUE_WAIT_(me_) ((void)0)

// QUTest stub scheduler: mark the AO as ready to run (see qf_stub.c)
void QF_readySetInsert_(uint_fast8_t const prio);
#define QACTIVE_EQUEUE_SIGNAL_(me_) \
    (QF_readySetInsert_((uint_fast8_t)(me_)->prio))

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

#endif // QP_PORT_H_

