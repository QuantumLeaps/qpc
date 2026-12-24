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

Q_DEFINE_THIS_MODULE("qutest")

QSTestAttr QS_tstPriv_;

//----------------------------------------------------------------------------
Q_NORETURN Q_onError(
    char const * const module,
    int_t const id)
{
    // NOTE: called in a critical section
    QS_assertion_pre_(module, id, 0U);
    QS_onReset();   // reset to prevent the code from continuing
    for (;;) { // QS_onReset() should not return, but to ensure no-return
    }
}

//----------------------------------------------------------------------------
void QS_test_pause_(void) {
    QS_beginRec_((uint_fast8_t)QS_TEST_PAUSED);
    QS_endRec_();
    QS_onTestLoop();
}

//............................................................................
uint32_t QS_getTestProbe_(QSpyFunPtr const api) {
    uint32_t data = 0U;

    // one short critical section per Test-Probe entry
    QS_CRIT_STAT
    for (uint_fast8_t i = 0U;
         i < (uint_fast8_t)Q_DIM(QS_tstPriv_.tpBuf);
         ++i)
    {
        QS_CRIT_ENTRY();
        bool done = (i >= QS_tstPriv_.tpNum); // no more Test-Probes?
        if (done) {
            // end of the Test-Probes (no Test-Probe for this API)
        }
        else if (QS_tstPriv_.tpBuf[i].addr == (QSFun)api) {
            data = QS_tstPriv_.tpBuf[i].data;

            QS_beginRec_((uint_fast8_t)QS_TEST_PROBE_GET);
                QS_TIME_PRE();    // timestamp
                QS_FUN_PRE(api);  // the calling API
                QS_U32_PRE(data); // the Test-Probe data
            QS_endRec_();

            QS_REC_DONE(); // user callback (if defined)

            --QS_tstPriv_.tpNum; // one less Test-Probe
            // move all remaining entries in the buffer up by one
            for (uint_fast8_t j = i; j < QS_tstPriv_.tpNum; ++j) {
                QS_tstPriv_.tpBuf[j] = QS_tstPriv_.tpBuf[j + 1U];
            }
            done = true; // Test-Probe retrieved
        }
        else {
            // keep searching
        }
        QS_CRIT_EXIT();

        if (done) {
            break;
        }
    }

    return data;
}

//............................................................................
QSTimeCtr QS_onGetTime(void) {
    return (++QS_tstPriv_.testTime);
}

//............................................................................
void QS_processTestEvts_(void) {
    QS_TEST_PROBE_DEF(&QS_processTestEvts_)

    // return immediately (do nothing) for Test Probe != 0
    QS_TEST_PROBE(return;)

    QF_CRIT_STAT
    for (;;) {
        QF_CRIT_ENTRY();
        if (QPSet_isEmpty(&QS_tstPriv_.readySet)) { // nothing to process?
            QF_CRIT_EXIT();
            break;
        }
        uint_fast8_t const p = QPSet_findMax(&QS_tstPriv_.readySet);
        QActive * const a = QActive_registry_[p];
        QF_CRIT_EXIT();

        QEvt const * const e = QActive_get_(a); // queue not empty
        QASM_DISPATCH(a, e, a->prio); // virtual call
#if (QF_MAX_EPOOL > 0U)
        QF_gc(e); // check if the event is garbage, and collect it if so
#endif
        QF_CRIT_ENTRY();
        if (a->eQueue.frontEvt.e == (QEvt *)0) { // empty queue?
            QPSet_remove(&QS_tstPriv_.readySet, p);
        }
        QF_CRIT_EXIT();
    }
}
//............................................................................
void QS_testPost_(
    void const * const sender,
    QActive * const recipient,
    QEvt const * const e,
    bool const status)
{
    bool const isOn = QS_LOC_CHECK_(recipient->prio);
    if (isOn) { // local filter for the recipient set?
        QS_onTestPost(sender, recipient, e, status); // QUTest callback
    }
}

//============================================================================
#if (QF_MAX_TICK_RATE > 0U)

//............................................................................
//! @private @memberof QTimeEvt
void QTimeEvt_tick1_(
    uint_fast8_t const tickRate,
    void const * const sender)
{
    QS_CRIT_STAT
    QS_CRIT_ENTRY();

    // the tick rate must be in range
    Q_REQUIRE_INCRIT(400, tickRate < Q_DIM(QTimeEvt_timeEvtHead_));

    QTimeEvt *prev = &QTimeEvt_timeEvtHead_[tickRate];
    ++prev->ctr;

    QS_BEGIN_PRE(QS_QF_TICK, 0U)
        QS_TEC_PRE(prev->ctr);   // tick ctr
        QS_U8_PRE(tickRate);     // tick rate
    QS_END_PRE()
    QS_CRIT_EXIT();

    // is current Time Event object provided?
    QTimeEvt *te = (QTimeEvt *)QS_getCurrObj(QS_OBJ_TE);
    if (te != (QTimeEvt *)0) {
        QS_CRIT_ENTRY();

        // the time event must be armed
        Q_ASSERT_INCRIT(410, te->ctr != 0U);

        QActive * const act = (QActive *)(te->act);

        // the recipient AO must be provided
        Q_ASSERT_INCRIT(420, act != (QActive *)0);

        // periodic time evt?
        if (te->interval != 0U) {
            te->ctr = te->interval; // rearm the time event
        }
        else { // one-shot time event: automatically disarm
            te->ctr = 0U; // auto-disarm

            // mark time event 'te' as NOT linked
            te->flags &= (uint8_t)(~QTE_FLAG_IS_LINKED & 0xFFU);

            QS_BEGIN_PRE(QS_QF_TIMEEVT_AUTO_DISARM, act->prio)
                QS_OBJ_PRE(te);      // this time event object
                QS_OBJ_PRE(act);     // the target AO
                QS_U8_PRE(tickRate); // tick rate
            QS_END_PRE()
        }

        // the timeout is posted, but not acknowledged yet
        // NOTE: the counter saturates. Its range is that of the native event
        // queue (QF_EQUEUE_CTR_SIZE), so this matters only for applications
        // that never acknowledge timeouts with QTimeEvt_wasDisarmed()
        if (te->nPosted < QTE_MAX_POSTED) {
            ++te->nPosted;
        }

        QS_BEGIN_PRE(QS_QF_TIMEEVT_POST, act->prio)
            QS_TIME_PRE();            // timestamp
            QS_OBJ_PRE(te);           // the time event object
            QS_SIG_PRE(te->super.sig);// signal of this time event
            QS_OBJ_PRE(act);          // the target AO
            QS_U8_PRE(tickRate);      // tick rate
        QS_END_PRE()

        QS_CRIT_EXIT(); // exit critical section before posting

        // asserts if queue overflows
        QACTIVE_POST(act, &te->super, sender);
    }

    QS_CRIT_ENTRY();
    // update the linked list of time events
    for (;;) {
        te = prev->next; // advance down the time evt. list

        // end of the list?
        if (te == (QTimeEvt *)0) {

            // any new time events armed since the last QTimeEvt_tick_()?
            if (QTimeEvt_timeEvtHead_[tickRate].act != (void *)0) {

                // sanity check
                Q_ASSERT_INCRIT(430, prev != (QTimeEvt *)0);
                prev->next = (QTimeEvt *)QTimeEvt_timeEvtHead_[tickRate].act;
                QTimeEvt_timeEvtHead_[tickRate].act = (void *)0;
                te = prev->next;  // switch to the new list
            }
            else {
                break; // all currently armed time evts. processed
            }
        }

        // time event scheduled for removal?
        if (te->ctr == 0U) {
            prev->next = te->next;

            // mark time event 'te' as NOT linked
            te->flags &= (uint8_t)(~QTE_FLAG_IS_LINKED & 0xFFU);
            // do NOT advance the prev pointer

            QS_CRIT_EXIT(); // exit crit. section to reduce latency
        }
        else {
            prev = te; // advance to this time event

            QS_CRIT_EXIT(); // exit crit. section to reduce latency
        }
        QS_CRIT_ENTRY(); // re-enter crit. section to continue
    }

    QS_CRIT_EXIT();
}

#endif // (QF_MAX_TICK_RATE > 0U)

//! @endcond

//============================================================================
//! @public @memberof QHsmDummy
void QHsmDummy_ctor(QHsmDummy * const me) {
    static struct QAsmVtable const vtable = {
        &QHsmDummy_init_,
        &QHsmDummy_dispatch_,
        &QHsmDummy_isIn_,
        &QHsmDummy_getStateHandler_
    };
    me->super.vptr = &vtable;  // hook the vptr
    me->super.state.fun = &QHsmDummy_dummyHandler; // dummy signature
}

//............................................................................
//! @private @memberof QHsmDummy
QState QHsmDummy_dummyHandler(void * const me, QEvt const * const e) {
    Q_UNUSED_PAR(me);
    Q_UNUSED_PAR(e);

    QF_CRIT_STAT
    QF_CRIT_ENTRY();
    Q_ERROR_INCRIT(610);
    QF_CRIT_EXIT();
    return 0U;
}

//............................................................................
//! @private @memberof QHsmDummy
void QHsmDummy_init_(
    QAsm * const me,
    void const * const par,
    uint_fast8_t const qsId)
{
    Q_UNUSED_PAR(par);

    QS_CRIT_STAT

    // find out if QS dictionary needed
    bool need_dict = false;
    QS_CRIT_ENTRY();
    if (!QS_isFlagSet(0U)) { // dictionary not produced yet?
        QS_flagSet(0U); // mark the QHsm_top dictionary as produced
        need_dict = true;
    }
    QS_CRIT_EXIT();

    // produce QS dictionary for QHsm_top outside critical section
    if (need_dict) {
        QS_FUN_DICTIONARY(&QHsm_top);
    }

    QS_CRIT_ENTRY();
    QS_BEGIN_PRE(QS_QEP_STATE_INIT, qsId)
        QS_OBJ_PRE(me);            // this state machine object
        QS_FUN_PRE(&QHsm_top);        // the source state
        QS_FUN_PRE(Q_STATE_CAST(0));  // the target of the initial tran.
    QS_END_PRE()
    QS_CRIT_EXIT();
}
//............................................................................
//! @private @memberof QHsmDummy
void QHsmDummy_dispatch_(
    QAsm * const me,
    QEvt const * const e,
    uint_fast8_t const qsId)
{
    QS_CRIT_STAT
    QS_CRIT_ENTRY();
    QS_BEGIN_PRE(QS_QEP_DISPATCH, qsId)
        QS_TIME_PRE();             // time stamp
        QS_SIG_PRE(e->sig);        // the signal of the event
        QS_OBJ_PRE(me);            // this state machine object
        QS_FUN_PRE(Q_STATE_CAST(0)); // the current state
    QS_END_PRE()
    QS_CRIT_EXIT();
}
//............................................................................
//! @private @memberof QHsmDummy
bool QHsmDummy_isIn_(
    QAsm * const me,
    QStateHandler const stateHndl)
{
    Q_UNUSED_PAR(me);
    Q_UNUSED_PAR(stateHndl);
    return false;
}
//............................................................................
//! @private @memberof QHsmDummy
QStateHandler QHsmDummy_getStateHandler_(QAsm const * const me) {
    return me->state.fun;
}

//============================================================================
//! @public @memberof QActiveDummy
void QActiveDummy_ctor(QActiveDummy * const me) {
    // superclass' ctor
    QActive_ctor(&me->super, Q_STATE_CAST(0));

    static struct QAsmVtable const vtable = {
        &QActiveDummy_init_,
        &QActiveDummy_dispatch_,
        &QHsm_isIn_,
        &QHsm_getStateHandler_
    };
    me->super.super.vptr = &vtable;  // hook the vptr
    me->super.super.state.fun = &QHsmDummy_dummyHandler; // dummy signature
}

//............................................................................
//! @private @memberof QActiveDummy
void QActiveDummy_init_(
    QAsm * const me,
    void const * const par,
    uint_fast8_t const qsId)
{
    Q_UNUSED_PAR(qsId);

    QHsmDummy_init_(me, par, ((QActive const *)me)->prio);
}

//............................................................................
//! @private @memberof QActiveDummy
void QActiveDummy_dispatch_(
    QAsm * const me,
    QEvt const * const e,
    uint_fast8_t const qsId)
{
    Q_UNUSED_PAR(qsId);

    QHsmDummy_dispatch_(me, e, ((QActive const *)me)->prio);
}
//............................................................................
//! @private @memberof QActiveDummy
bool QActiveDummy_fakePost_(
    QActive * const me,
    QEvt const * const e,
    uint_fast16_t const margin,
    void const * const sender)
{
    QF_CRIT_STAT
    QF_CRIT_ENTRY();

    // the dummy AO always accepts the event (it is not really posted)
    bool const status = true;

    // is it a mutable event?
    if (e->poolNum_ != 0U) {
        QEvt_refCtr_inc_(e);
    }

    QS_BEGIN_PRE(QS_QF_ACTIVE_POST, me->prio)
        QS_TIME_PRE();      // timestamp
        QS_OBJ_PRE(sender); // the sender object
        QS_SIG_PRE(e->sig); // the signal of the event
        QS_OBJ_PRE(me);     // this active object
        QS_2U8_PRE(e->poolNum_, e->refCtr_);
        QS_EQC_PRE(0U);     // # free entries
        QS_EQC_PRE(margin); // margin requested
    QS_END_PRE()

    QF_CRIT_EXIT();

    // callback to examine the posted event under the same conditions
    // as producing the #QS_QF_ACTIVE_POST trace record, which are:
    // the local filter for this AO ('me->prio') is set
    if (QS_LOC_CHECK_(me->prio)) {
        QS_onTestPost(sender, me, e, status);
    }

    // recycle the event immediately, because it was not really posted
#if (QF_MAX_EPOOL > 0U)
    QF_gc(e);
#endif

    return status; // the event is "posted" correctly
}
//............................................................................
//! @private @memberof QActiveDummy
void QActiveDummy_fakePostLIFO_(
    QActive * const me,
    QEvt const * const e)
{
    QF_CRIT_STAT
    QF_CRIT_ENTRY();

    // is it a mutable event?
    if (e->poolNum_ != 0U) {
        QEvt_refCtr_inc_(e);
    }

    QS_BEGIN_PRE(QS_QF_ACTIVE_POST_LIFO, me->prio)
        QS_TIME_PRE();      // timestamp
        QS_SIG_PRE(e->sig); // the signal of this event
        QS_OBJ_PRE(me);     // this active object
        QS_2U8_PRE(e->poolNum_, e->refCtr_);
        QS_EQC_PRE(0U);     // # free entries
        QS_EQC_PRE(0U);     // min # free entries
    QS_END_PRE()

    QF_CRIT_EXIT();

    // callback to examine the posted event under the same conditions
    // as producing the #QS_QF_ACTIVE_POST trace record, which are:
    // the local filter for this AO ('me->prio') is set
    if (QS_LOC_CHECK_(me->prio)) {
        QS_onTestPost((QActive *)0, me, e, true);
    }
    // recycle the event immediately, because it was not really posted
#if (QF_MAX_EPOOL > 0U)
    QF_gc(e);
#endif
}

#endif // Q_UTEST
