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

#if (configSUPPORT_STATIC_ALLOCATION == 0)
    #error This QP/C port to FreeRTOS requires configSUPPORT_STATIC_ALLOCATION
#endif

#if (configMAX_PRIORITIES < QF_MAX_ACTIVE)
    #error FreeRTOS configMAX_PRIORITIES must not be less than QF_MAX_ACTIVE
#endif

// critical section for the "FromISR" APIs (port-internal), see NOTE4
#ifndef ESP_PLATFORM

#define QF_ISR_CRIT_STAT_    UBaseType_t uxSavedInterruptStatus;
#define QF_ISR_CRIT_ENTRY_() \
    (uxSavedInterruptStatus = portSET_INTERRUPT_MASK_FROM_ISR())
#define QF_ISR_CRIT_EXIT_()  \
    portCLEAR_INTERRUPT_MASK_FROM_ISR(uxSavedInterruptStatus)

#else // ESP-IDF, see NOTE5 in qp_port.h

#define QF_ISR_CRIT_STAT_
#define QF_ISR_CRIT_ENTRY_() taskENTER_CRITICAL_ISR(&QF_spinlock)
#define QF_ISR_CRIT_EXIT_()  taskEXIT_CRITICAL_ISR(&QF_spinlock)

// the spinlock of all QF critical sections
portMUX_TYPE QF_spinlock = portMUX_INITIALIZER_UNLOCKED;

// set in QF_run(); the AO tasks wait for it, see NOTE5 in qp_port.h
static bool QF_isRunning_;

#endif // ESP_PLATFORM

//============================================================================
static void task_main(void *pvParameters);  // prototype
static void task_main(void *pvParameters) { // FreeRTOS task signature
    QActive * const act = (QActive *)pvParameters;

#ifdef ESP_PLATFORM
    // wait for the start in QF_run() or QActive_start(), see NOTE4
    (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
#endif

    // the event-loop...
#ifdef QACTIVE_CAN_STOP
    while (act->eQueue != (QueueHandle_t)0) {
#else
    for (;;) { // for-ever
#endif
        QEvt const * const e = QActive_get_(act); // BLOCK for event
        QASM_DISPATCH(act, e, act->prio); // virtual call
#if (QF_MAX_EPOOL > 0U)
        QF_gc(e); // check if the event is garbage, and collect it if so
#endif
    }
#ifdef QACTIVE_CAN_STOP
    QActive_unregister_(act); // remove this object from the framework
    vTaskDelete((TaskHandle_t)0); // delete this FreeRTOS task
#endif
}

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
        uxQueueMessagesWaitingFromISR(me->eQueue) <= me->osObject.nUsed);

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

        // post the following evtPtr to the RTOS event queue, see NOTE3
        QEvtPtr const evtPtr = {
            e
        };
        status = (xQueueSendToBack(
            me->eQueue, (void const *)&evtPtr, 0U) == pdPASS);

        QF_CRIT_ENTRY(); // re-enter crit.sec.

        if (!status) { // refused by FreeRTOS?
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
        uxQueueMessagesWaitingFromISR(me->eQueue) <= me->osObject.nUsed);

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

    // post the following evtPtr to the RTOS event queue, see NOTE3
    QEvtPtr const evtPtr = {
        e
    };
    BaseType_t const err =
        xQueueSendToFront(me->eQueue, (void const *)&evtPtr, 0U);

    QF_CRIT_ENTRY();
    if (err != pdPASS) { // refused by FreeRTOS?
        --me->osObject.nUsed; // give the reserved slot back
    }
    // LIFO posting to FreeRTOS message queue must succeed, see NOTE3
    Q_ASSERT_INCRIT(230, err == pdPASS);
    QF_CRIT_EXIT();
}
//............................................................................
//! @private @memberof QActive
QEvt const *QActive_get_(QActive * const me) {
    // wait for an event (forever)
    QEvtPtr evtPtr;
    BaseType_t const err = xQueueReceive(me->eQueue,
        (void *)&evtPtr, portMAX_DELAY);

    QF_CRIT_STAT
    QF_CRIT_ENTRY();

#ifndef Q_UNSAFE
    Q_ASSERT_INCRIT(310, err == pdPASS); // queue-get must succeed
#else
    Q_UNUSED_PAR(err);
#endif

    // the received event and all events still in the RTOS queue must be
    // counted, see NOTE4 in qp_port.h
    Q_INVARIANT_INCRIT(320,
        uxQueueMessagesWaitingFromISR(me->eQueue) < me->osObject.nUsed);
    --me->osObject.nUsed; // release the slot of the received event

    QS_BEGIN_PRE(QS_QF_ACTIVE_GET, me->prio)
        QS_TIME_PRE();       // timestamp
        QS_SIG_PRE(evtPtr.e->sig); // the signal of this event
        QS_OBJ_PRE(me);      // this active object
        QS_2U8_PRE(evtPtr.e->poolNum_, evtPtr.e->refCtr_);
        QS_EQC_PRE(QActive_nFree_(me)); // # free entries available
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
    // create FreeRTOS message queue
    me->eQueue = xQueueCreateStatic(
        (UBaseType_t)qLen,            // length of the queue
        (UBaseType_t)sizeof(QEvtPtr), // item size
        (uint8_t *)qSto,              // storage buffer
        &me->osObject.queue);         // static queue buffer

    QF_CRIT_STAT
    QF_CRIT_ENTRY();
    // the FreeRTOS queue must be created correctly
    Q_ASSERT_INCRIT(410, me->eQueue != (QueueHandle_t)0);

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

    // task name provided by the user in QActive_setAttr() or default name
    char const * const taskName = (me->osObject.task.pxDummy1 != (void *)0)
        ? (char const *)me->osObject.task.pxDummy1
        : (char const *)"AO";

    // FreeRTOS priority, see NOTE1
    UBaseType_t freertos_prio = (prioSpec >> 8U);
    if (freertos_prio == 0U) {
        freertos_prio = FREERTOS_TASK_PRIO(me->prio);
    }

#ifndef ESP_PLATFORM
    // create the FreeRTOS task for the AO
    me->thread = xTaskCreateStatic(
        &task_main,     // the task function
        taskName,       // the name of the task
        stkSize/sizeof(portSTACK_TYPE), // stack length
        (void *)me,     // the 'pvParameters' parameter
        freertos_prio,  // FreeRTOS priority
        (StackType_t *)stkSto, // stack storage
        &me->osObject.task);   // task buffer

    QF_CRIT_ENTRY();
    // FreeRTOS task must be created correctly
    Q_ASSERT_INCRIT(490, me->thread != (TaskHandle_t)0);
    QF_CRIT_EXIT();
#else // ESP-IDF, see NOTE4
    // create the FreeRTOS task for the AO on the selected core (or any)
    me->thread = xTaskCreateStaticPinnedToCore(
        &task_main,     // the task function
        taskName,       // the name of the task
        stkSize/sizeof(portSTACK_TYPE), // stack size (bytes in ESP-IDF)
        (void *)me,     // the 'pvParameters' parameter
        freertos_prio,  // FreeRTOS priority
        (StackType_t *)stkSto, // stack storage
        &me->osObject.task,    // task buffer
        (me->osObject.core != 0U) // core of the task
            ? (BaseType_t)(me->osObject.core - 1U)
            : (BaseType_t)tskNO_AFFINITY);

    QF_CRIT_ENTRY();
    // FreeRTOS task must be created correctly
    Q_ASSERT_INCRIT(490, me->thread != (TaskHandle_t)0);
    bool const isRunning = QF_isRunning_;
    QF_CRIT_EXIT();

    if (isRunning) { // AO started after QF_run()?
        (void)xTaskNotifyGive(me->thread); // let the task run
    }
#endif // ESP_PLATFORM
}
//............................................................................
#ifdef QACTIVE_CAN_STOP
//! @public @memberof QActive
void QActive_stop(QActive * const me) {
    if (QActive_subscrList_ != nullptr) {
        QActive_unsubscribeAll(me); // unsubscribe from all events
    }
    me->eQueue = (QueueHandle_t)0; // stop thread (see task_main())
}
#endif
//............................................................................
//! @public @memberof QActive
void QActive_setAttr(QActive *const me, uint32_t attr1, void const *attr2) {
    // NOTE: this function must be called *before* QActive_start(),
    // which implies that me->thread.tx_thread_name must not be used yet;
    QF_CRIT_STAT
    QF_CRIT_ENTRY();
    switch (attr1) {
        case TASK_NAME_ATTR:
            // me->osObject must not be used yet
            Q_ASSERT_INCRIT(510, me->osObject.task.pxDummy1 == (void *)0);
            // temporarily store the name, cast 'const' away
            me->osObject.task.pxDummy1 = (void *)attr2;
            break;
#ifdef ESP_PLATFORM
        case TASK_CORE_ATTR: {
            // core number (0 or 1) or tskNO_AFFINITY
            BaseType_t const core = (BaseType_t)(intptr_t)attr2;
            Q_REQUIRE_INCRIT(520, (core == (BaseType_t)tskNO_AFFINITY)
                || ((0 <= core) && (core < (BaseType_t)portNUM_PROCESSORS)));
            me->osObject.core = (core == (BaseType_t)tskNO_AFFINITY)
                ? 0U
                : (uint8_t)(core + 1);
            break;
        }
#endif // ESP_PLATFORM
        // ...
        default:
            break;
    }
    QF_CRIT_EXIT();
}

//============================================================================
// The "FromISR" QP APIs for the FreeRTOS port...

//............................................................................
//! @private @memberof QActive
bool QActive_postFromISR_(QActive * const me,
    QEvt const * const e,
    uint_fast16_t const margin,
    BaseType_t * const pxHigherPriorityTaskWoken,
    void const * const sender)
{
#ifndef Q_SPY
    Q_UNUSED_PAR(sender);
#endif

    QF_ISR_CRIT_STAT_
    QF_ISR_CRIT_ENTRY_();

    // the event to post must not be NULL
    Q_REQUIRE_INCRIT(600, e != (QEvt *)0);

    // all events in the RTOS queue must be counted, see NOTE4 in qp_port.h
    Q_INVARIANT_INCRIT(610,
        uxQueueMessagesWaitingFromISR(me->eQueue) <= me->osObject.nUsed);

#ifdef Q_SPY
    QEQueueCtr const nFree = QActive_nFree_(me); // # free slots before posting
#endif

    // should we try to post the event?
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

        QS_BEGIN_PRE(QS_QF_ACTIVE_POST, me->prio)
            QS_TIME_PRE();      // timestamp
            QS_OBJ_PRE(sender); // the sender object
            QS_SIG_PRE(e->sig); // the signal of the event
            QS_OBJ_PRE(me);     // this active object (recipient)
            QS_2U8_PRE(e->poolNum_, e->refCtr_); // pool-Num & ref-Count
            QS_EQC_PRE(nFree);  // # free entries available
            QS_EQC_PRE(0U);     // min # free entries (unknown)
        QS_END_PRE()

        // exit crit.sect. before calling RTOS API
        QF_ISR_CRIT_EXIT_();

        // post the following evtPtr to the RTOS event queue, see NOTE3
        QEvtPtr const evtPtr = {
            e
        };
        status = (xQueueSendToBackFromISR(me->eQueue,
            (void const *)&evtPtr, pxHigherPriorityTaskWoken) == pdPASS);

        QF_ISR_CRIT_ENTRY_();

        if (!status) { // refused by FreeRTOS?
            --me->osObject.nUsed; // give the reserved slot back
        }
    }

    if (!status) { // event NOT posted?
        // posting is allowed to fail only when margin != QF_NO_MARGIN
        Q_ASSERT_INCRIT(630, margin != QF_NO_MARGIN);

        QS_BEGIN_PRE(QS_QF_ACTIVE_POST_ATTEMPT, me->prio)
            QS_TIME_PRE();      // timestamp
            QS_OBJ_PRE(sender); // the sender object
            QS_SIG_PRE(e->sig); // the signal of the event
            QS_OBJ_PRE(me);     // this active object (recipient)
            QS_2U8_PRE(e->poolNum_, e->refCtr_); // pool-Num & ref-Count
            QS_EQC_PRE(nFree);  // # free entries available
            QS_EQC_PRE(margin); // margin requested
        QS_END_PRE()

        QF_ISR_CRIT_EXIT_();

#if (QF_MAX_EPOOL > 0U)
        QF_gcFromISR(e); // recycle the event to avoid a leak
#endif
    }
    else {
        QF_ISR_CRIT_EXIT_();
    }

    return status;
}
//............................................................................
//! @private @static @memberof QActive
void QActive_publishFromISR_(
    QEvt const * const e,
    BaseType_t * const pxHigherPriorityTaskWoken,
    void const * const sender)
{
    QF_ISR_CRIT_STAT_
    QF_ISR_CRIT_ENTRY_();

    // the event must be valid
    Q_REQUIRE_INCRIT(700, e != (QEvt *)0);
    QSignal const sig = e->sig;
    // the published signal must be within the configured range
    Q_REQUIRE_INCRIT(710, sig < (QSignal)QActive_maxPubSignal_);

    QS_BEGIN_PRE(QS_QF_PUBLISH, 0U)
        QS_TIME_PRE();          // the timestamp
        QS_OBJ_PRE(sender);     // the sender object
        QS_SIG_PRE(sig);        // the signal of the event
        QS_2U8_PRE(e->poolNum_, e->refCtr_);
    QS_END_PRE()

#if (QF_MAX_EPOOL > 0U)
    // is it a mutable event?
    if (e->poolNum_ != 0U) {
        QEvt_refCtr_inc_(e);
    }
#endif // (QF_MAX_EPOOL > 0U)

    // make a local, modifiable copy of the subscriber set
    QPSet subscrSet = QActive_subscrList_[sig].set;

    QF_ISR_CRIT_EXIT_();

    if (QPSet_notEmpty(&subscrSet)) { // any subscribers?
        // the highest-prio subscriber
        uint_fast8_t p = QPSet_findMax(&subscrSet);

        QF_ISR_CRIT_ENTRY_();

        // no need to lock the scheduler in the ISR context
        QActive *a = QActive_registry_[p];
        // the AO must be registered with the framework
        Q_ASSERT_INCRIT(720, a != (QActive *)0);

        QF_ISR_CRIT_EXIT_();

        //QF_SCHED_LOCK_(p); // no scheduler locking in FreeRTOS
        do { // loop over all subscribers
            // QACTIVE_POST() asserts internally if the queue overflows
            QACTIVE_POST_FROM_ISR(a, e, pxHigherPriorityTaskWoken, sender);

            QPSet_remove(&subscrSet, p); // remove the handled subscriber
            if (QPSet_notEmpty(&subscrSet)) {  // still more subscribers?
                p = QPSet_findMax(&subscrSet); // highest-prio subscriber

                QF_ISR_CRIT_ENTRY_();

                a = QActive_registry_[p];
                // the AO must be registered with the framework
                Q_ASSERT_INCRIT(730, a != (QActive *)0);

                QF_ISR_CRIT_EXIT_();
            }
            else {
                p = 0U; // no more subscribers
            }
        } while (p != 0U);

        QF_ISR_CRIT_ENTRY_();
        Q_ASSERT_INCRIT(590, p == 0U); // all subscribers processed
        QF_ISR_CRIT_EXIT_();

        //QF_SCHED_UNLOCK_(); // no scheduler locking in FreeRTOS
    }

#if (QF_MAX_EPOOL > 0U)
    // The following garbage collection step decrements the reference counter
    // and recycles the event if the counter drops to zero. This covers both
    // cases when the event was published with or without any subscribers.
    QF_gcFromISR(e);
#endif // (QF_MAX_EPOOL > 0U)
}

//----------------------------------------------------------------------------
// QTimeEvt "fromISR"

//............................................................................
#if (QF_MAX_TICK_RATE > 0U)

//! @private @static @memberof QTimeEvt
void QTimeEvt_tickFromISR_(
    uint_fast8_t const tickRate,
    BaseType_t * const pxHigherPriorityTaskWoken,
    void const * const sender)
{
#ifndef Q_SPY
    Q_UNUSED_PAR(sender);
#endif

    QF_ISR_CRIT_STAT_
    QF_ISR_CRIT_ENTRY_();

    Q_REQUIRE_INCRIT(800, tickRate < Q_DIM(QTimeEvt_timeEvtHead_));

    QTimeEvt *prev = &QTimeEvt_timeEvtHead_[tickRate];

#ifdef Q_SPY
    QS_BEGIN_PRE(QS_QF_TICK, 0U)
        ++prev->ctr;
        QS_TEC_PRE(prev->ctr);   // tick ctr
        QS_U8_PRE(tickRate);     // tick rate
    QS_END_PRE()
#endif // def Q_SPY

    // scan the linked-list of time events at this rate...
    while (true) {
        Q_ASSERT_INCRIT(810, prev != (QTimeEvt *)0); // sanity check

        QTimeEvt *te = prev->next; // advance down the time evt. list

        if (te == (QTimeEvt *)0) { // end of the list?
            // NO any new time events armed since the last QTimeEvt_tick_()?
            if (QTimeEvt_timeEvtHead_[tickRate].act == (void *)0) {
                break; // terminate the for-loop
            }

            prev->next = (QTimeEvt*)QTimeEvt_timeEvtHead_[tickRate].act;
            QTimeEvt_timeEvtHead_[tickRate].act = (void *)0;

            te = prev->next; // switch to the new list
        }

        // the time event 'te' must be valid
        Q_ASSERT_INCRIT(640, te != (QTimeEvt *)0);

        QTimeEvtCtr ctr = te->ctr; // move volatile into temporary

        if (ctr == 0U) { // time event scheduled for removal?
            prev->next = te->next;

            // mark time event 'te' as NOT linked
            te->flags &= (uint8_t)(~QTE_FLAG_IS_LINKED & 0xFFU);
            // do NOT advance the prev pointer

            // exit crit. section to reduce latency
            QF_ISR_CRIT_EXIT_();
        }
        else if (ctr == 1U) { // is time event about to expire?
            QActive * const act = (QActive *)te->act;
            prev = QTimeEvt_expire_(te, prev, act, tickRate);

            QF_ISR_CRIT_EXIT_();

            // QACTIVE_POST_FROM_ISR() asserts if the queue overflows
            QACTIVE_POST_FROM_ISR(act, &te->super,
                                  pxHigherPriorityTaskWoken,
                                  sender);
        }
        else { // time event keeps timing out
            --ctr; // decrement the tick counter
            te->ctr = ctr; // update the original
            prev = te; // advance to this time event

            QF_ISR_CRIT_EXIT_();
        }
        // re-enter crit. section to continue the loop
        QF_ISR_CRIT_ENTRY_();
    }

    QF_ISR_CRIT_EXIT_();
}
#endif // QF_MAX_TICK_RATE > 0U

//----------------------------------------------------------------------------
#if (QF_MAX_EPOOL > 0U)

QEvt *QF_newXFromISR_(
    uint_fast16_t const evtSize,
    uint_fast16_t const margin,
    enum_t const sig)
{
    // find the pool number that fits the requested event size...
    uint8_t poolNum = 0U; // zero-based poolNum initially
    for (; poolNum < QF_priv_.maxPool_; ++poolNum) {
        if (evtSize <= QF_EPOOL_EVENT_SIZE_(QF_priv_.ePool_[poolNum])) {
            break;
        }
    }

    QF_ISR_CRIT_STAT_
    QF_ISR_CRIT_ENTRY_();

    // precondition:
    // - cannot run out of registered pools
    Q_REQUIRE_INCRIT(700, poolNum < QF_priv_.maxPool_);

    ++poolNum; // convert to 1-based poolNum

    QF_ISR_CRIT_EXIT_();

    // get event e (port-dependent)...
    QEvt *e;
#ifdef Q_SPY
    e = QMPool_getFromISR(&QF_priv_.ePool_[poolNum - 1U],
                  ((margin != QF_NO_MARGIN) ? margin : 0U),
                  (uint_fast8_t)QS_ID_EP + poolNum);
#else
    e = QMPool_getFromISR(&QF_priv_.ePool_[poolNum - 1U],
                      ((margin != QF_NO_MARGIN) ? margin : 0U), 0U);
#endif

    if (e != (QEvt *)0) { // was e allocated correctly?
        e->sig      = (QSignal)sig; // set the signal
        e->poolNum_ = poolNum;
        e->refCtr_  = 0U;

#ifdef Q_SPY
        QF_ISR_CRIT_ENTRY_();
        QS_BEGIN_PRE(QS_QF_NEW, (uint_fast8_t)QS_ID_EP + poolNum)
            QS_TIME_PRE();        // timestamp
            QS_U16_PRE(evtSize);  // the size of the event
            QS_SIG_PRE(sig);      // the signal of the event
        QS_END_PRE()
        QF_ISR_CRIT_EXIT_();
#endif // def Q_SPY
    }
    else { // event was not allocated
        QF_ISR_CRIT_ENTRY_();

        // This assertion means that the event allocation failed,
        // and this failure cannot be tolerated. The most frequent
        // reason is an event leak in the application.
        Q_ASSERT_INCRIT(720, margin != QF_NO_MARGIN);

        QS_BEGIN_PRE(QS_QF_NEW_ATTEMPT,
                (uint_fast8_t)QS_ID_EP + poolNum)
            QS_TIME_PRE();        // timestamp
            QS_U16_PRE(evtSize);  // the size of the event
            QS_SIG_PRE(sig);      // the signal of the event
        QS_END_PRE()

        QF_ISR_CRIT_EXIT_();
    }

    // the returned event e is guaranteed to be valid (not NULL)
    // if we can't tolerate failed allocation
    return e;
}
//............................................................................
void QF_gcFromISR(QEvt const * const e) {
    QF_ISR_CRIT_STAT_
    QF_ISR_CRIT_ENTRY_();

    Q_REQUIRE_INCRIT(900, e != (QEvt *)0);

    uint8_t const poolNum = e->poolNum_;

    if (poolNum != 0U) { // is it a pool event (mutable)?

        if (e->refCtr_ > 1U) { // isn't this the last reference?

            QS_BEGIN_PRE(QS_QF_GC_ATTEMPT,
                    (uint_fast8_t)QS_ID_EP + poolNum)
                QS_TIME_PRE();       // timestamp
                QS_SIG_PRE(e->sig);  // the signal of the event
                QS_2U8_PRE(poolNum, e->refCtr_);
            QS_END_PRE()

            Q_ASSERT_INCRIT(805, e->refCtr_ > 0U);
            QEvt_refCtr_dec_(e); // decrement the ref counter

            QF_ISR_CRIT_EXIT_();
        }
        else { // this is the last reference to this event, recycle it

            QS_BEGIN_PRE(QS_QF_GC,
                    (uint_fast8_t)QS_ID_EP + poolNum)
                QS_TIME_PRE();       // timestamp
                QS_SIG_PRE(e->sig);  // the signal of the event
                QS_2U8_PRE(poolNum, e->refCtr_);
            QS_END_PRE()

            // pool number must be in range
            Q_ASSERT_INCRIT(910, (poolNum <= QF_priv_.maxPool_)
                                  && (poolNum <= QF_MAX_EPOOL));
            QF_ISR_CRIT_EXIT_();

            // NOTE: casting 'const' away is legit because 'e' is a pool event
#ifdef Q_SPY
            // cast 'const' away in (QEvt *)e is OK because it's a pool event
            QMPool_putFromISR(&QF_priv_.ePool_[poolNum - 1U], (QEvt *)e,
                              (uint_fast8_t)QS_ID_EP + e->poolNum_);
#else
            QMPool_putFromISR(&QF_priv_.ePool_[poolNum - 1U], (QEvt *)e, 0U);
#endif
        }
    }
    else {
        QF_ISR_CRIT_EXIT_();
    }
}
#endif // (QF_MAX_EPOOL > 0U)

//............................................................................
// NOTE: QMPool can be also used without event pools (QF_MAX_EPOOL == 0U)
void *QMPool_getFromISR(QMPool * const me,
    uint_fast16_t const margin,
    uint_fast8_t const qsId)
{
#ifndef Q_SPY
    Q_UNUSED_PAR(qsId);
#endif

    QF_ISR_CRIT_STAT_
    QF_ISR_CRIT_ENTRY_();

    // get volatile into temporaries
    void * *pfb = me->freeHead; // pointer to free block
    QMPoolCtr nFree = me->nFree;

    // have more free blocks than the requested margin?
    if (nFree > (QMPoolCtr)margin) {
        Q_ASSERT_INCRIT(1010, pfb != (void**)0);

        void ** const pfb_next = pfb[0]; // fast temporary

        --nFree; // one less free block
        if (nFree == 0U) { // is the pool becoming empty?
            // pool is becoming empty, so the next free block must be NULL
            Q_ASSERT_INCRIT(920, pfb_next == (void**)0);

            me->nFree = 0U; // no more free blocks
            me->nMin  = 0U; // remember that the pool got empty
        }
        else { // the pool is NOT empty

            // the next free-block pointer must be in range
            Q_ASSERT_INCRIT(930,
                (me->start <= pfb_next) && (pfb_next <= me->end));

            me->nFree = nFree; // update the original
            if (me->nMin > nFree) { // is this the new minimum?
                me->nMin = nFree; // remember the minimum so far
            }
        }

        me->freeHead = pfb_next; // set the head to the next free block

        // change the allocated block contents so that it is different
        // than a free block inside the pool.
        pfb[0] = &me->end[1]; // invalid location beyond the end

        QS_BEGIN_PRE(QS_QF_MPOOL_GET, qsId)
            QS_TIME_PRE();         // timestamp
            QS_OBJ_PRE(me);        // this memory pool
            QS_MPC_PRE(nFree);     // # free blocks in the pool
            QS_MPC_PRE(me->nMin);  // min # free blocks ever in the pool
        QS_END_PRE()
    }
    else { // don't have enough free blocks at this point
        pfb = (void**)0;

        QS_BEGIN_PRE(QS_QF_MPOOL_GET_ATTEMPT, qsId)
            QS_TIME_PRE();         // timestamp
            QS_OBJ_PRE(me);        // this memory pool
            QS_MPC_PRE(nFree);     // # free blocks in the pool
            QS_MPC_PRE(margin);    // the requested margin
        QS_END_PRE()
    }

    QF_ISR_CRIT_EXIT_();

    return (void *)pfb; // return the block or NULL pointer to the caller
}
//............................................................................
void QMPool_putFromISR(
    QMPool * const me, void *block,
    uint_fast8_t const qsId)
{
#ifndef Q_SPY
    Q_UNUSED_PAR(qsId);
#endif

    void * * const pfb = (void * *)block; // pointer to free block

    QF_ISR_CRIT_STAT_
    QF_ISR_CRIT_ENTRY_();

    // get volatile into temporaries
    void * * const freeHead = me->freeHead;
    QMPoolCtr nFree = me->nFree;

    Q_REQUIRE_INCRIT(1000, nFree < me->nTot);
    Q_REQUIRE_INCRIT(1010, (me->start <= pfb) && (pfb <= me->end));

    ++nFree; // one more free block in this pool

    me->freeHead = pfb; // set as new head of the free list
    me->nFree = nFree;
    pfb[0] = freeHead; // link into the list
#ifndef Q_UNSAFE
    pfb[1] = freeHead; // update Duplicate Storage (NOT inverted)
#endif

    QS_BEGIN_PRE(QS_QF_MPOOL_PUT, qsId)
        QS_TIME_PRE();         // timestamp
        QS_OBJ_PRE(me);        // this memory pool
        QS_MPC_PRE(nFree);     // the # free blocks in the pool
    QS_END_PRE()

    QF_ISR_CRIT_EXIT_();
}

//============================================================================
void QF_INIT_CFGCHK_(void) {
#if (QF_MAX_TICK_RATE > 0U)
    QTimeEvt_init(); // initialize QTimeEvts
#endif
#ifdef ESP_PLATFORM
    QF_isRunning_ = false; // the AO tasks wait for QF_run()
#endif
}
//............................................................................
int_t QF_run(void) {
    QF_onStartup(); // the startup callback

    // produce the QS_QF_RUN trace record
#ifdef Q_SPY
    QS_CRIT_STAT
    QS_CRIT_ENTRY();
    QS_BEGIN_PRE(QS_QF_RUN, 0U)
    QS_END_PRE()
    QS_CRIT_EXIT();
#endif // Q_SPY

#ifndef ESP_PLATFORM
    vTaskStartScheduler(); // start the FreeRTOS scheduler--should never return
#else // ESP-IDF: the scheduler runs already, see NOTE4
    QF_CRIT_STAT
    QF_CRIT_ENTRY();
    QF_isRunning_ = true; // AOs started from now on run at once
    QF_CRIT_EXIT();

    vTaskSuspendAll(); // start all AO tasks together (this core only)
    for (uint_fast8_t p = QF_MAX_ACTIVE; p > 0U; --p) { // from high prio
        QF_CRIT_ENTRY();
        QActive * const a = QActive_registry_[p];
        TaskHandle_t const thread = (a != (QActive *)0)
            ? a->thread
            : (TaskHandle_t)0;
        QF_CRIT_EXIT();
        if (thread != (TaskHandle_t)0) { // AO with a task?
            (void)xTaskNotifyGive(thread); // let the task run
        }
    }
    (void)xTaskResumeAll();
#endif // ESP_PLATFORM

    return 0; // ESP-IDF: app_main() may return; otherwise unreachable
}
//............................................................................
void QF_stop(void) {
    QF_onCleanup(); // cleanup callback
}

//============================================================================
// NOTE1:
// The FreeRTOS priority of the AO thread can be specified in two ways:
//
// A. Implicitly based on the AO's priority (by the formula specified
//    in the macro FREERTOS_TASK_PRIO(), see qp_port.h). This option
//    is chosen, when the higher-byte of the prioSpec parameter is set
//    to zero.
//
// B. Explicitly as the higher-byte of the prioSpec parameter.
//    This option is chosen when the prioSpec parameter is not-zero.
//    For example, QF_prioSpec(10U, 5U) will explicitly specify AO priority
//    as 10 and FreeRTOS priority as 5.
//
// CAUTION: The explicit FreeRTOS priority is NOT sanity-checked, so it is the
// responsibility of the application to ensure that it is consistent with the
// QP priority. An example of inconsistent setting would be assigning FreeRTOS
// priorities that would result in a different relative prioritization of AOs
// than indicated by the QP priorities assigned to the AOs.
//
// NOTE2:
// The port does not ask FreeRTOS for the number of free slots. The official
// API uxQueueSpacesAvailable() does not see the slots reserved by preempted
// posters (see NOTE3) and uses the task-level critical section internally.
//
// NOTE3:
// The event posting to FreeRTOS message queue occurs OUTSIDE critical section,
// which means that interrupts and other tasks can preempt the event posting
// after checking the margin, but before actually posting the event to the
// queue. To guarantee the margin anyway, the slot is reserved by incrementing
// nUsed inside the critical section that checks the margin (see also NOTE4 in
// qp_port.h). A poster running in between sees the slot as already used.
//
// Posting with QF_NO_MARGIN always counts, and it can take a slot that was
// reserved, but not used yet, by a preempted posting with margin. In that case
// FreeRTOS refuses the posting with margin, which is a legal outcome. Posting
// with QF_NO_MARGIN fails only when the FreeRTOS queue is really full.
//
// A task deleted between reserving the slot and calling FreeRTOS never gives
// the slot back. Posting with margin is then refused too early, but never too
// late.
//
// NOTE4:
// ESP-IDF (see also NOTE5 in qp_port.h): all critical sections, also those
// of the "FromISR" APIs, take the spinlock QF_spinlock, so the slot
// reservation of NOTE3 also holds when the posters run on two cores at the
// same time. The ESP-IDF scheduler runs before app_main(), so an AO task
// created in QActive_start() would run at once. Instead, it first waits for
// a task notification, which QF_run() gives to all AO tasks (and
// QActive_start() gives at once to an AO started after QF_run()). The task
// notification (index 0) of the AO tasks must not be used otherwise.
// The stack size is passed in bytes, because StackType_t is uint8_t in
// ESP-IDF FreeRTOS.
//
