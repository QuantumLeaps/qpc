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

// true after QF_run() started the AO threads, see NOTE4
static bool QF_isRunning_;

//----------------------------------------------------------------------------
static void thread_main(void *p1, void *p2, void *p3);  // prototype
static void thread_main(void *p1, void *p2, void *p3) { // Zephyr signature
    Q_UNUSED_PAR(p2);
    Q_UNUSED_PAR(p3);
    QActive * const act = (QActive *)p1;

    // the event-loop...
    for (;;) { // for-ever
        QEvt const * const e = QActive_get_(act); // BLOCK for event
        QASM_DISPATCH(act, e, act->prio); // virtual call
#if (QF_MAX_EPOOL > 0U)
        QF_gc(e); // check if the event is garbage, and collect it if so
#endif
    }
#ifdef QACTIVE_CAN_STOP
    //QActive_unregister_(act); // remove this object from the framewrok
#endif
}

//............................................................................
// # free slots for QS, not counting the slots reserved by other posters.
// NOTE: nUsed can exceed len, see NOTE3 in qp_port.h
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

    // all events in the RTOS queue must be counted, see NOTE3 in qp_port.h
    Q_INVARIANT_INCRIT(110,
        me->eQueue.used_msgs <= me->osObject.nUsed);
    // the queue length must agree with the RTOS
    Q_INVARIANT_INCRIT(120, me->osObject.len == me->eQueue.max_msgs);

#ifdef Q_SPY
    QEQueueCtr const nFree = QActive_nFree_(me); // # free slots before posting
#endif

    // NOTE: the sum must not be replaced by (len - nUsed), see NOTE3
    bool status = ((margin == QF_NO_MARGIN)
        || ((me->osObject.nUsed + (uint32_t)margin) < me->osObject.len));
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
        status = (k_msgq_put(&me->eQueue,
            (void const *)&evtPtr, K_NO_WAIT) == 0);

        QF_CRIT_ENTRY(); // re-enter crit.sec.

        if (!status) { // refused by Zephyr?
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

    // the posted event must be be valid (which includes not NULL)
    Q_REQUIRE_INCRIT(200, e != (QEvt *)0);

    // all events in the RTOS queue must be counted, see NOTE3 in qp_port.h
    Q_INVARIANT_INCRIT(210,
        me->eQueue.used_msgs <= me->osObject.nUsed);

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

    // post the following evtPtr to the RTOS queue, see NOTE3
    QEvtPtr const evtPtr = {
        e
    };
    int const err = k_msgq_put_front(&me->eQueue, (void const *)&evtPtr);

    QF_CRIT_ENTRY();
    if (err != 0) { // refused by Zephyr?
        --me->osObject.nUsed; // give the reserved slot back
    }
    // LIFO posting to the RTOS queue must succeed, see NOTE3
    Q_ASSERT_INCRIT(230, err == 0);
    QF_CRIT_EXIT();
}
//............................................................................
//! @private @memberof QActive
QEvt const *QActive_get_(QActive * const me) {
    // wait for an event (forever)
    QEvtPtr evtPtr;
    int const err = k_msgq_get(&me->eQueue, (void *)&evtPtr, K_FOREVER);

    QF_CRIT_STAT
    QF_CRIT_ENTRY();

#ifndef Q_UNSAFE
    Q_ASSERT_INCRIT(310, err == 0); // queue-get must succeed
#else
    Q_UNUSED_PAR(err);
#endif

    // the received event and all events still in the RTOS queue must be
    // counted, see NOTE3 in qp_port.h
    Q_INVARIANT_INCRIT(320,
        me->eQueue.used_msgs < me->osObject.nUsed);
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
    // extract data temporarily saved in QActive_setAttr()
    uint32_t const opt = me->eQueue.used_msgs;
#ifdef CONFIG_THREAD_NAME
    char const * const name = (char const *)me->thread.init_data;
#endif

    // initialize the Zephyr message queue
    k_msgq_init(&me->eQueue, (char *)qSto, sizeof(QEvtPtr), (uint32_t)qLen);

    QF_CRIT_STAT
    QF_CRIT_ENTRY();
    // the queue length must fit in 16 bits with room for nUsed > len
    Q_REQUIRE_INCRIT(420, qLen <= 0xFF00U);

    // must precede the top-most initial tran., which can post to this AO
    me->osObject.nUsed = 0U;
    me->osObject.len   = (uint16_t)qLen;
    QF_CRIT_EXIT();

    me->prio  = (uint8_t)(prioSpec & 0xFFU); // QP-priority
    me->pthre = 0U; // preemption-threshold (not used for AO registration)
    QActive_register_(me); // make QF aware of this AO

    QASM_INIT(me, par, me->prio); // top-most initial tran. (virtual call)
    QS_FLUSH(); // flush the trace buffer to the host

    // Zephyr priority, see NOTE1
    int zephyr_prio = (int)(prioSpec >> 8U);
    if (zephyr_prio == 0) {
        zephyr_prio = (int)(QF_MAX_ACTIVE - me->prio);

        // the implicit Zephyr priority must be preemptive, see NOTE1
        Q_REQUIRE_LOCAL(400, zephyr_prio < CONFIG_NUM_PREEMPT_PRIORITIES);
#if defined(QF_IDLE) || defined(Q_SPY)
        // and must not share the priority of the QF idle loop, see NOTE1
        Q_REQUIRE_LOCAL(410,
            zephyr_prio < (CONFIG_NUM_PREEMPT_PRIORITIES - 1));
#endif
    }

    // create a Zephyr thread for the AO...
    k_thread_create(&me->thread,
                    (k_thread_stack_t *)stkSto,
                    (size_t)stkSize,
                    &thread_main,
                    (void *)me, // p1
                    (void *)0,  // p2
                    (void *)0,  // p3
                    zephyr_prio,// Zephyr priority
                    opt,        // thread options
                    QF_isRunning_ // QF running?
                        ? K_NO_WAIT // start the thread immediately
                        : K_FOREVER); // start the thread in QF_run(), NOTE4

#ifdef CONFIG_THREAD_NAME
    // set the Zephyr thread name, if initialized, or the default name "AO"
    k_thread_name_set(&me->thread, (name != (char *)0) ? name : "AO");
#endif
}
//............................................................................
//! @public @memberof QActive
void QActive_setAttr(QActive *const me, uint32_t attr1, void const *attr2) {
    // see NOTE2
    me->eQueue.used_msgs = attr1; // will be used for thread options
#ifdef CONFIG_THREAD_NAME
    me->thread.init_data = (void *)attr2; // will be used for thread name
#else
    Q_UNUSED_PAR(attr2);
#endif
}

//============================================================================
// QF customization

// Zephyr spinlock for QF critical section
struct k_spinlock QF_spinlock = (struct k_spinlock){};

//............................................................................
void QF_INIT_CFGCHK_(void) {
    QF_isRunning_ = false; // AO threads start in QF_run(), see NOTE4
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

    { // start the AO threads created before QF_run(), see NOTE4
        QF_CRIT_STAT
        QF_CRIT_ENTRY();
        QF_isRunning_ = true; // AOs started from now on start immediately
        QF_CRIT_EXIT();
        k_sched_lock(); // start all AO threads at once (on this CPU)
        for (uint_fast8_t p = 1U; p <= QF_MAX_ACTIVE; ++p) {
            QActive * const a = QActive_registry_[p];
            if (a != (QActive *)0) {
                k_thread_start(&a->thread);
            }
        }
        k_sched_unlock();
    }

#if defined(QF_IDLE) || defined(Q_SPY)

#if (CONFIG_NUM_PREEMPT_PRIORITIES > 0)
    // lower the priority of the main thread to the level of idle thread
    k_thread_priority_set(k_current_get(),
        CONFIG_NUM_PREEMPT_PRIORITIES - 1);
#endif

    for (;;) { // idle thread
        QF_onIdle(); // idle processing
    }

#else // QF idle thread not configured
    return 0; // return from the main Zephyr thread
#endif
}
//............................................................................
void QF_stop(void) {
    QF_onCleanup(); // cleanup callback
}

//============================================================================
// NOTE1:
// The Zephyr priority of the AO thread can be specified in two ways:
//
// A. Implicitly based on the AO's priority (Zephyr uses the reverse
//    priority numbering scheme than QP). This option is chosen, when
//    the higher-byte of the prioSpec parameter is set to zero.
//
// B. Explicitly as the higher-byte of the prioSpec parameter.
//    This option is chosen when the prioSpec parameter is not-zero.
//    For example, QF_prioSpec(10U, -1U) will explicitly specify AO priority
//    as 10 and Zephyr priority as -1.
//
// The implicit Zephyr priority must be one of the preemptive priorities
// [0..(CONFIG_NUM_PREEMPT_PRIORITIES - 1)]. When the QF idle loop is used
// (QF_IDLE or Q_SPY), the lowest preemptive priority is taken by the idle
// loop, which never blocks. An AO at that priority would never run, so it is
// rejected (assertion 410). The examples avoid this by defining
// QF_MAX_ACTIVE as (CONFIG_NUM_PREEMPT_PRIORITIES - 1) in qp_config.h.
//
// CAUTION: The explicit Zephyr priority is NOT sanity-checked, so it is the
// responsibility of the application to ensure that it is consistent with the
// QP priority. An example of inconsistent setting would be assigning Zephyr
// priorities that would result in a different relative prioritization of AOs
// than indicated by the QP priorities assigned to the AOs.
//
// NOTE2:
// In the Zephyr port, the generic function QActive_setAttr() is used to set
// the options for the Zephyr thread as follows (see also QActive_start()):
// - attr1 - will be used for thread options in k_thread_create()
// - attr2 - will be used for thread name in k_thread_name_set()
// CAUTION: QActive_setAttr() needs to be called *before* QActive_start() for
// the given AO.
//
// NOTE3:
// The event posting to Zephyr message queue occurs OUTSIDE critical section,
// which means that interrupts and other threads can preempt the event posting
// after checking the margin, but before actually posting the event to the
// queue. To guarantee the margin anyway, the slot is reserved by incrementing
// nUsed inside the critical section that checks the margin (see also NOTE3 in
// qp_port.h). A poster running in between sees the slot as already used.
//
// Posting with QF_NO_MARGIN always counts, and it can take a slot that was
// reserved, but not used yet, by a preempted posting with margin. In that case
// Zephyr refuses the posting with margin, which is a legal outcome. Posting
// with QF_NO_MARGIN fails only when the Zephyr queue is really full.
//
// A thread aborted between reserving the slot and calling Zephyr never
// gives the slot back. Posting with margin is then refused too early, but
// never too late.
//
// NOTE4:
// The AO threads created during the initial transient (from QF_init() till
// QF_run()) are created *suspended* (delay K_FOREVER) and are started only in
// QF_run(), after QF_onStartup(). This ensures that these threads start
// running only after the control is passed to the framework, also on SMP
// (CONFIG_SMP), where locking the Zephyr scheduler would hold back only the
// threads on the calling CPU. AOs started after QF_run() (e.g., from other
// AOs) start immediately.
//
