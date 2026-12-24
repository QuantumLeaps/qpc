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
// only build when Q_UTEST is defined
#ifdef Q_UTEST

#define QP_IMPL       // this is QP implementation
#include "qp_port.h"  // QP port
#include "qp_pkg.h"   // QP package-scope interface
#include "qsafe.h"    // QP Functional Safety (FuSa) Subsystem
#include "qs_port.h"  // QS port
#include "qs_pkg.h"   // QS package-scope internal interface

//============================================================================
//! @cond INTERNAL

Q_DEFINE_THIS_MODULE("qf_stub")

// QP-stub for QUTest
// NOTE: The QP-stub is needed for unit testing QP Applications,
// but might NOT be needed for testing QP itself.

//----------------------------------------------------------------------------
void QF_INIT_CFGCHK_(void) {
#if (QF_MAX_TICK_RATE > 0U)
    QTimeEvt_init(); // initialize QTimeEvts
#endif
}

//............................................................................
void QF_stop(void) {
    QS_onReset();
}
//............................................................................
// NOTE: The interrupt disabling/enabling and the critical section are
// emulated with one lock counter (QS_tstPriv_.intLock), which plays the role
// of PRIMASK/BASEPRI in the ARM Cortex-M ports. The checks and the error
// identifiers are the same as in the ARM Cortex-M ports:
// 100 interrupts disabled while already disabled,
// 101 interrupts enabled while not disabled,
// 110 critical section entered while already inside,
// 111 critical section exited while not inside.
void QF_intDisable(void) {
#ifndef Q_UNSAFE
    if (QS_tstPriv_.intLock != 0U) {
        Q_onError(&Q_this_module_[0], 100);
    }
#endif
    ++QS_tstPriv_.intLock;
}
//............................................................................
void QF_intEnable(void) {
#ifndef Q_UNSAFE
    if (QS_tstPriv_.intLock == 0U) {
        Q_onError(&Q_this_module_[0], 101);
    }
#endif
    --QS_tstPriv_.intLock;
}
//............................................................................
QCritStatus QF_critEntry(void) {
#ifndef Q_UNSAFE
    if (QS_tstPriv_.intLock != 0U) {
        Q_onError(&Q_this_module_[0], 110);
    }
#endif
    QCritStatus const critStat = QS_tstPriv_.intLock;
    ++QS_tstPriv_.intLock;
    return critStat;
}
//............................................................................
void QF_critExit(QCritStatus critStat) {
#ifndef Q_UNSAFE
    if (QS_tstPriv_.intLock == 0U) {
        Q_onError(&Q_this_module_[0], 111);
    }
#endif
    QS_tstPriv_.intLock = (uint8_t)critStat; // restore the saved status
}
//............................................................................
QSchedStatus QF_schedLock(uint_fast8_t const ceiling) {
    QF_CRIT_STAT
    QF_CRIT_ENTRY();

    // first store the previous lock prio
    QSchedStatus stat = 0xFFU; // assume scheduler NOT locked
    if (ceiling > QS_tstPriv_.lockCeil) { // raising the lock ceiling?
        QS_BEGIN_PRE(QS_SCHED_LOCK, 0U)
            QS_TIME_PRE();   // timestamp
            // the previous lock ceiling & new lock ceiling
            QS_2U8_PRE(QS_tstPriv_.lockCeil,
                       (uint8_t)ceiling);
        QS_END_PRE()

        // previous status of the lock
        stat = (QSchedStatus)QS_tstPriv_.lockCeil;

        // new status of the lock
        QS_tstPriv_.lockCeil = ceiling;
    }
    QF_CRIT_EXIT();

    return stat; // return the status to be saved in a stack variable
}
//............................................................................
void QF_schedUnlock(QSchedStatus const prevCeil) {
    // has the scheduler been actually locked by the last QF_schedLock()?
    if (prevCeil != 0xFFU) {
        QF_CRIT_STAT
        QF_CRIT_ENTRY();

        Q_REQUIRE_INCRIT(200, QS_tstPriv_.lockCeil > prevCeil);

        QS_BEGIN_PRE(QS_SCHED_UNLOCK, 0U)
            QS_TIME_PRE(); // timestamp
            // current lock ceiling (old), previous lock ceiling (new)
            QS_2U8_PRE(QS_tstPriv_.lockCeil,
                       (uint8_t)prevCeil);
        QS_END_PRE()

        // restore the previous lock ceiling
        QS_tstPriv_.lockCeil = prevCeil;

        QF_CRIT_EXIT();
    }
}
//............................................................................
void QF_readySetInsert_(uint_fast8_t const prio) {
    // NOTE: called inside a critical section (QACTIVE_EQUEUE_SIGNAL_())
    QPSet_insert(&QS_tstPriv_.readySet, prio);
}
//............................................................................
int_t QF_run(void) {
    // function dictionaries for the standard API
    QS_FUN_DICTIONARY(&QActive_post_);
    QS_FUN_DICTIONARY(&QActive_postLIFO_);
    QS_FUN_DICTIONARY(&QS_processTestEvts_);

    QS_CRIT_STAT
    QS_CRIT_ENTRY();

    // produce the QS_QF_RUN trace record
    QS_BEGIN_PRE(QS_QF_RUN, 0U)
    QS_END_PRE()

    QS_CRIT_EXIT();

    QS_processTestEvts_(); // process all events posted so far
    QS_onTestLoop();  // run the test loop
    QS_onCleanup();   // application cleanup
    return 0; // return no error
}

//----------------------------------------------------------------------------
//! @private @memberof QActive
void QActive_start(QActive * const me,
    QPrioSpec const prioSpec,
    QEvtPtr * const qSto,
    uint_fast16_t const qLen,
    void * const stkSto,
    uint_fast16_t const stkSize,
    void const * const par)
{
    Q_UNUSED_PAR(stkSto);
    Q_UNUSED_PAR(stkSize);

    me->prio  = (uint8_t)(prioSpec & 0xFFU); // prio. of the AO
    me->pthre = (uint8_t)(prioSpec >> 8U);   // preemption-thre.
    QActive_register_(me); // make QF aware of this AO

    QEQueue_init(&me->eQueue, qSto, qLen);

    QASM_INIT(me, par, me->prio); // top-most initial tran. (virtual call)
}

//............................................................................
#ifdef QACTIVE_CAN_STOP
//! @protected @memberof QActive
void QActive_stop(QActive * const me) {
    if (QActive_subscrList_ != (QSubscrList *)0) {
        QActive_unsubscribeAll(me); // unsubscribe from all events
    }
    QActive_unregister_(me);    // un-register this active object
}
#endif // def QACTIVE_CAN_STOP

//! @endcond

#endif // Q_UTEST
