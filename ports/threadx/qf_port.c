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
#define QP_IMPL             // this is QP implementation
#include "qp_port.h"        // QP port
#include "qp_pkg.h"         // QP package-scope interface
#include "qsafe.h"          // QP Functional Safety (FuSa) Subsystem
#ifdef Q_SPY                // QS software tracing enabled?
    #include "qs_port.h"    // QS port
    #include "qs_pkg.h"     // QS package-scope internal interface
#else
    #include "qs_dummy.h"   // disable the QS software tracing
#endif // Q_SPY

Q_DEFINE_THIS_MODULE("qf_port")

//----------------------------------------------------------------------------
static void thread_main(ULONG thread_input);  // prototype
static void thread_main(ULONG thread_input) { // ThreadX signature
    QActive * const act = (QActive *)thread_input;

    // the event-loop...
    for (;;) { // for-ever
        QEvt const * const e = QActive_get_(act); // BLOCK for event
        QASM_DISPATCH(act, e, act->prio); // virtual call
#if (QF_MAX_EPOOL > 0U)
        QF_gc(e); // check if the event is garbage, and collect it if so
#endif
    }
#ifdef QACTIVE_CAN_STOP
    //QActive_unregister_(act); // remove this object from the framework
#endif
}

//............................................................................
// # free slots for QS, not counting the slots reserved by other posters.
// NOTE: nUsed can exceed len, see NOTE4 in qp_port.h
#ifdef Q_SPY
static QEQueueCtr QActive_nFree_(QActive const * const me);  // prototype
static QEQueueCtr QActive_nFree_(QActive const * const me) {
    return (me->osObject.nUsed < me->osObject.len)
        ? (QEQueueCtr)(me->osObject.len - me->osObject.nUsed)
        : (QEQueueCtr)0U;
}
#endif // Q_SPY

//============================================================================
// Active Object customization...

//............................................................................
//! @private @memberof QActive
bool QActive_post_(QActive * const me,
    QEvt const * const e,
    uint_fast16_t const margin,
    void const * const sender)
{
#ifndef Q_SPY
    Q_UNUSED_PAR(sender);
#endif

    QF_CRIT_STAT
    QF_CRIT_ENTRY();

    // the event to post must not be NULL
    Q_REQUIRE_INCRIT(100, e != (QEvt *)0);

    // all events in the RTOS queue must be counted, see NOTE4 in qp_port.h
    Q_INVARIANT_INCRIT(110,
        me->eQueue.tx_queue_enqueued <= me->osObject.nUsed);
    // the queue length must agree with the RTOS
    Q_INVARIANT_INCRIT(120, me->osObject.len == me->eQueue.tx_queue_capacity);

#ifdef Q_SPY
    QEQueueCtr const nFree = QActive_nFree_(me); // # free slots before posting
#endif

    // NOTE: the sum must not be replaced by (len - nUsed), see NOTE3
    bool status = ((margin == QF_NO_MARGIN)
        || ((me->osObject.nUsed + (ULONG)margin) < me->osObject.len));
    if (status) { // should try to post the event?
        ++me->osObject.nUsed; // reserve the slot *before* the RTOS call

#if (QF_MAX_EPOOL > 0U)
        if (e->poolNum_ != 0U) { // is it a mutable event?
            QEvt_refCtr_inc_(e); // increment the reference counter
        }
#endif // (QF_MAX_EPOOL > 0U)

        // assume that event posting will be successful, see NOTE3
        QS_BEGIN_PRE(QS_QF_ACTIVE_POST, me->prio)
            QS_TIME_PRE();      // timestamp
            QS_OBJ_PRE(sender); // the sender object
            QS_SIG_PRE(e->sig); // the signal of the event
            QS_OBJ_PRE(me);     // this active object (recipient)
            QS_2U8_PRE(e->poolNum_, e->refCtr_); // pool-Num & ref-Count
            QS_EQC_PRE(nFree);  // # free entries available
            QS_EQC_PRE(0U);     // min # free entries (unknown)
        QS_END_PRE()

        QF_CRIT_EXIT(); // exit crit.sect. before calling RTOS API

        // post the following evtPtr to the RTOS queue, see NOTE3
        QEvtPtr const evtPtr = {
            e
        };
        status = (tx_queue_send(&me->eQueue, (VOID *)&evtPtr, TX_NO_WAIT)
                  == TX_SUCCESS);

        QF_CRIT_ENTRY(); // re-enter crit.sec.

        if (!status) { // refused by ThreadX?
            --me->osObject.nUsed; // give the reserved slot back
        }
    }

    if (!status) { // event NOT posted?
        // posting is allowed to fail only when margin != QF_NO_MARGIN
        Q_ASSERT_INCRIT(130, margin != QF_NO_MARGIN);

        QS_BEGIN_PRE(QS_QF_ACTIVE_POST_ATTEMPT, me->prio)
            QS_TIME_PRE();      // timestamp
            QS_OBJ_PRE(sender); // the sender object
            QS_SIG_PRE(e->sig); // the signal of the event
            QS_OBJ_PRE(me);     // this active object (recipient)
            QS_2U8_PRE(e->poolNum_, e->refCtr_); // pool-Num & ref-Count
            QS_EQC_PRE(nFree);  // # free entries
            QS_EQC_PRE(margin); // margin requested
        QS_END_PRE()

        QF_CRIT_EXIT();

#if (QF_MAX_EPOOL > 0U)
        QF_gc(e); // recycle the event to avoid a leak
#endif
    }
    else {
        QF_CRIT_EXIT();
    }

    return status;
}
//............................................................................
//! @private @memberof QActive
void QActive_postLIFO_(QActive * const me, QEvt const * const e) {
    QF_CRIT_STAT
    QF_CRIT_ENTRY();

    // the posted event must be valid (which includes not NULL)
    Q_REQUIRE_INCRIT(200, e != (QEvt *)0);

    // all events in the RTOS queue must be counted, see NOTE4 in qp_port.h
    Q_INVARIANT_INCRIT(210,
        me->eQueue.tx_queue_enqueued <= me->osObject.nUsed);

#if (QF_MAX_EPOOL > 0U)
    if (e->poolNum_ != 0U) { // is it a mutable event?
        QEvt_refCtr_inc_(e); // increment the reference counter
    }
#endif // (QF_MAX_EPOOL > 0U)

    QS_BEGIN_PRE(QS_QF_ACTIVE_POST_LIFO, me->prio)
        QS_TIME_PRE();       // timestamp
        QS_SIG_PRE(e->sig);  // the signal of this event
        QS_OBJ_PRE(me);      // this active object
        QS_2U8_PRE(e->poolNum_, e->refCtr_); // pool-Num & ref-Count
        QS_EQC_PRE(QActive_nFree_(me)); // # free entries
        QS_EQC_PRE(0U);      // min # free entries (unknown)
    QS_END_PRE()

    ++me->osObject.nUsed; // reserve the slot *before* the RTOS call

    QF_CRIT_EXIT(); // exit crit.sect. before calling RTOS API

    QEvtPtr const evtPtr = {
        e
    };
    UINT const err = tx_queue_front_send(&me->eQueue,
        (VOID *)&evtPtr, TX_NO_WAIT);

    QF_CRIT_ENTRY();
    if (err != TX_SUCCESS) { // refused by ThreadX?
        --me->osObject.nUsed; // give the reserved slot back
    }
    // LIFO posting to ThreadX mailbox must succeed, see NOTE3
    Q_ASSERT_INCRIT(230, err == TX_SUCCESS);
    QF_CRIT_EXIT();
}
//............................................................................
//! @private @memberof QActive
QEvt const *QActive_get_(QActive * const me) {
    // wait for an event (forever)
    QEvtPtr evtPtr;
    UINT const err = tx_queue_receive(&me->eQueue,
                     (VOID *)&evtPtr, TX_WAIT_FOREVER);

    QF_CRIT_STAT
    QF_CRIT_ENTRY();

#ifndef Q_UNSAFE
    Q_ASSERT_INCRIT(310, err == TX_SUCCESS); // queue-get must succeed
#else
    Q_UNUSED_PAR(err);
#endif

    // the received event and all events still in the RTOS queue must be
    // counted, see NOTE4 in qp_port.h
    Q_INVARIANT_INCRIT(320,
        me->eQueue.tx_queue_enqueued < me->osObject.nUsed);
    --me->osObject.nUsed; // release the slot of the received event

    QS_BEGIN_PRE(QS_QF_ACTIVE_GET, me->prio)
        QS_TIME_PRE();       // timestamp
        QS_SIG_PRE(evtPtr.e->sig); // the signal of this event
        QS_OBJ_PRE(me);      // this active object
        QS_2U8_PRE(evtPtr.e->poolNum_, evtPtr.e->refCtr_);
        QS_EQC_PRE(QActive_nFree_(me)); // # free entries
    QS_END_PRE()

    QF_CRIT_EXIT();

    return evtPtr.e;
}
//............................................................................
//! @static @public @memberof QActive
uint16_t QActive_getQueueUse(uint_fast8_t const prio) {
    Q_UNUSED_PAR(prio);
    return 0U; // current use level in a queue not supported in this RTOS
}
//............................................................................
//! @static @public @memberof QActive
uint16_t QActive_getQueueFree(uint_fast8_t const prio) {
    Q_UNUSED_PAR(prio);
    return 0U; // current use level in a queue not supported in this RTOS
}
//............................................................................
//! @static @public @memberof QActive
uint16_t QActive_getQueueMin(uint_fast8_t const prio) {
    Q_UNUSED_PAR(prio);
    return 0U; // minimum free entries in a queue not supported in this RTOS
}

//............................................................................
//! @public @memberof QActive
void QActive_start(QActive * const me,
    QPrioSpec const prioSpec,
    QEvtPtr * const qSto, uint_fast16_t const qLen,
    void * const stkSto, uint_fast16_t const stkSize,
    void const * const par)
{
    // create the ThreadX message queue for the AO
    UINT err = tx_queue_create(&me->eQueue,
        me->thread.tx_thread_name,
        TX_1_ULONG,
        (VOID *)qSto,
        (ULONG)(qLen * sizeof(QEvtPtr)));

    QF_CRIT_STAT
    QF_CRIT_ENTRY();
    // the ThreadX queue must be created correctly
    Q_ASSERT_INCRIT(400, err == TX_SUCCESS);

    // the queue length must fit in 16 bits with room for nUsed > len
    Q_REQUIRE_INCRIT(420, qLen <= 0xFF00U);

    // must precede the top-most initial tran., which can post to this AO
    me->osObject.nUsed = 0U;
    me->osObject.len   = (USHORT)qLen;
    QF_CRIT_EXIT();

    me->prio  = (uint8_t)(prioSpec & 0xFFU); // QP-priority
    me->pthre = (uint8_t)(prioSpec >> 8U); // QF preemption-threshold
    QActive_register_(me); // make QF aware of this AO

    QASM_INIT(me, par, me->prio); // top-most initial tran. (virtual call)
    QS_FLUSH(); // flush the trace buffer to the host

    // ThreadX priority, see NOTE1
    UINT tx_prio = QF_TO_TX_PRIO_MAP(me->prio);
    UINT tx_pt   = QF_TO_TX_PRIO_MAP(me->pthre);
    err = tx_thread_create(
        &me->thread, // ThreadX thread control block
        me->thread.tx_thread_name, // unique thread name
        &thread_main,            // thread function
        (ULONG)me,               // thread parameter
        stkSto,                  // stack start
        stkSize,                 // stack size in bytes
        tx_prio,                 // ThreadX priority
        tx_pt,                   // ThreadX preempt-threshold, see NOTE1
        TX_NO_TIME_SLICE,
        TX_AUTO_START);

    QF_CRIT_ENTRY();
    // ThreadX task must be created correctly
    Q_ASSERT_INCRIT(490, err == TX_SUCCESS);
    QF_CRIT_EXIT();

#ifdef Q_UNSAFE
    Q_UNUSED_PAR(err);
#endif
}
//............................................................................
//! @public @memberof QActive
void QActive_setAttr(QActive *const me, uint32_t attr1, void const *attr2) {
    // NOTE: this function must be called *before* QActive_start(),
    // which implies that me->thread.tx_thread_name must not be used yet;
    QF_CRIT_STAT
    QF_CRIT_ENTRY();
    Q_REQUIRE_INCRIT(500, me->thread.tx_thread_name == (char *)0);

    switch (attr1) {
        case THREAD_NAME_ATTR:
            // temporarily store the name, cast 'const' away
            me->thread.tx_thread_name = (char *)attr2;
            break;
        // ...
        default:
            break;
    }
    QF_CRIT_EXIT();
}

//============================================================================
// QF customization

//............................................................................
void QF_INIT_CFGCHK_(void) {
#if (QF_MAX_TICK_RATE > 0U)
    QTimeEvt_init(); // initialize QTimeEvts
#endif
}
//............................................................................
int_t QF_run(void) {
    QF_onStartup(); // QF callback

    // produce the QS_QF_RUN trace record
#ifdef Q_SPY
    QS_CRIT_STAT
    QS_CRIT_ENTRY();
    QS_BEGIN_PRE(QS_QF_RUN, 0U)
    QS_END_PRE()
    QS_CRIT_EXIT();
#endif // Q_SPY

    return 0; // return success
}
//............................................................................
void QF_stop(void) {
    QF_onCleanup(); // cleanup callback
}
//............................................................................
void QFSchedLock_(QFSchedLock * const lockStat, uint_fast8_t prio) {

    lockStat->lockHolder = tx_thread_identify();

    QF_CRIT_STAT
    QF_CRIT_ENTRY();
    // must be in thread context, so current TX thread must be valid
    Q_REQUIRE_INCRIT(800, lockStat->lockHolder != (TX_THREAD *)0);
    QF_CRIT_EXIT();

    // change the preemption threshold of the current thread
    UINT const err = tx_thread_preemption_change(lockStat->lockHolder,
                     QF_TO_TX_PRIO_MAP(prio),
                     &lockStat->prevThre);

    if (err == TX_SUCCESS) {
        lockStat->lockPrio = prio;

        QS_CRIT_ENTRY();
        QS_BEGIN_PRE(QS_SCHED_LOCK, 0U)
            QS_TIME_PRE(); // timestamp
            QS_2U8_PRE(TX_TO_QF_PRIO_MAP(lockStat->prevThre),
                        prio); // new lock prio
        QS_END_PRE()
        QS_CRIT_EXIT();
    }
    else if (err == TX_THRESH_ERROR) {
        // threshold was greater than (lower prio) than the current prio
        lockStat->lockPrio = 0U; // threshold not changed
    }
    else {
        // no other errors are tolerated
        QF_CRIT_ENTRY();
        Q_ERROR_INCRIT(810);
        //QF_CRIT_EXIT();
    }
}
//............................................................................
void QFSchedUnlock_(QFSchedLock const * const lockStat) {

    QF_CRIT_STAT
    QF_CRIT_ENTRY();
    // the lock holder must be valid and the scheduler must be locked
    Q_REQUIRE_INCRIT(900, (lockStat->lockHolder != (TX_THREAD *)0)
                          && (lockStat->lockPrio != 0U));

    QS_BEGIN_PRE(QS_SCHED_UNLOCK, 0U)
        QS_TIME_PRE(); // timestamp
        QS_2U8_PRE(lockStat->lockPrio, // prev lock prio
                    TX_TO_QF_PRIO_MAP(lockStat->prevThre)); // new lock prio
    QS_END_PRE()
    QF_CRIT_EXIT();

    // restore the preemption threshold of the lock holder
    UINT old_thre;
    UINT const err = tx_thread_preemption_change(lockStat->lockHolder,
                     lockStat->prevThre,
                     &old_thre);
    QF_CRIT_ENTRY();
    Q_ASSERT_INCRIT(910, err == TX_SUCCESS);
    QF_CRIT_EXIT();
}

//============================================================================
// NOTE1:
// When QF preemption threshold is NOT specified (upper byte of prio is 0),
// QActive_register_() will set me->pthre equal to me->prio, which means
// that tx_pt == tx_prio. In that case the call to ThreadX tx_thread_create()
// will disable the ThreadX preemption-threshold for this thread.
//
// NOTE3:
// The event posting to ThreadX message queue occurs OUTSIDE critical section,
// which means that interrupts and other threads can preempt the event posting
// after checking the margin, but before actually posting the event to the
// queue. To guarantee the margin anyway, the slot is reserved by incrementing
// nUsed inside the critical section that checks the margin (see also NOTE4 in
// qp_port.h). A poster running in between sees the slot as already used.
//
// Posting with QF_NO_MARGIN always counts, and it can take a slot that was
// reserved, but not used yet, by a preempted posting with margin. In that case
// ThreadX refuses the posting with margin, which is a legal outcome. Posting
// with QF_NO_MARGIN fails only when the ThreadX queue is really full.
//
// A thread terminated between reserving the slot and calling ThreadX never
// gives the slot back. Posting with margin is then refused too early, but
// never too late.
//
