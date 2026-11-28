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
#ifndef QS_DUMMY_H_
#define QS_DUMMY_H_

#ifdef Q_SPY
    #error Q_SPY must NOT be defined to include qs_dummy.h
#endif

#ifdef Q_UTEST
    #error Q_UTEST must NOT be defined to include qs_dummy.h
#endif

#define QS_INIT(arg_)                   ((uint8_t)1U)
#define QS_EXIT()                       ((void)0)
#define QS_GLB_FILTER(rec_)             ((void)0)
#define QS_LOC_FILTER(qsId_)            ((void)0)

#define QS_BEGIN_ID(rec_, qsId_)        {
#define QS_END()                        }
#define QS_BEGIN_INCRIT(rec_, qsId_)    {
#define QS_END_INCRIT()                 }

#define QS_I8(width_, data_)            ((void)0)
#define QS_U8(width_, data_)            ((void)0)
#define QS_I16(width_, data_)           ((void)0)
#define QS_U16(width_, data_)           ((void)0)
#define QS_I32(width_, data_)           ((void)0)
#define QS_U32(width_, data_)           ((void)0)
#define QS_F32(width_, data_)           ((void)0)
#define QS_F64(width_, data_)           ((void)0)
#define QS_I64(width_, data_)           ((void)0)
#define QS_U64(width_, data_)           ((void)0)
#define QS_ENUM(group_, value_)         ((void)0)
#define QS_STR(str_)                    ((void)0)
#define QS_MEM(mem_, size_)             ((void)0)
#define QS_SIG(sig_, obj_)              ((void)0)
#define QS_OBJ(obj_)                    ((void)0)
#define QS_FUN(fun_)                    ((void)0)

#define QS_SIG_DICTIONARY(sig_, obj_)   ((void)0)
#define QS_OBJ_DICTIONARY(obj_)         ((void)0)
#define QS_OBJ_ARR_DICTIONARY(obj_, idx_) ((void)0)
#define QS_FUN_DICTIONARY(fun_)         ((void)0)
#define QS_USR_DICTIONARY(rec_)         ((void)0)
#define QS_ENUM_DICTIONARY(value_, group_)  ((void)0)
#define QS_ASSERTION(module_, loc_, delay_) ((void)0)
#define QS_FLUSH()                      ((void)0)

#define QS_TEST_PROBE_DEF(fun_)
#define QS_TEST_PROBE(code_)
#define QS_TEST_PROBE_ID(id_, code_)
#define QS_TEST_PAUSE()                 ((void)0)
#define QS_TEST_POST(sender_, recipient_, e_, status_) ((void)0)

#define QS_OUTPUT()                     ((void)0)
#define QS_RX_INPUT()                   ((void)0)
#define QS_RX_PUT(b_)                   ((void)0)
#define QS_ONLY(code_)                  ((void)0)

#define QS_CRIT_STAT
#define QS_CRIT_ENTRY()                 ((void)0)
#define QS_CRIT_EXIT()                  ((void)0)

//============================================================================
// QS constants (also available when QS is inactive, so that Application code
// such as enumerations of application-specific records need no #ifdef Q_SPY)
// QS record groups (for QS_GLB_FILTER())
#define QS_GRP_ALL  ((int_fast16_t)0xF0)
#define QS_GRP_SM   ((int_fast16_t)0xF1)
#define QS_GRP_AO   ((int_fast16_t)0xF2)
#define QS_GRP_EQ   ((int_fast16_t)0xF3)
#define QS_GRP_MP   ((int_fast16_t)0xF4)
#define QS_GRP_TE   ((int_fast16_t)0xF5)
#define QS_GRP_QF   ((int_fast16_t)0xF6)
#define QS_GRP_SC   ((int_fast16_t)0xF7)
#define QS_GRP_SEM  ((int_fast16_t)0xF8)
#define QS_GRP_MTX  ((int_fast16_t)0xF9)
#define QS_GRP_U0   ((int_fast16_t)0xFA)
#define QS_GRP_U1   ((int_fast16_t)0xFB)
#define QS_GRP_U2   ((int_fast16_t)0xFC)
#define QS_GRP_U3   ((int_fast16_t)0xFD)
#define QS_GRP_U4   ((int_fast16_t)0xFE)
#define QS_GRP_UA   ((int_fast16_t)0xFF)

// QS user record group offsets (for app-specific records)
#define QS_USER     ((enum_t)100)
#define QS_USER0    QS_USER
#define QS_USER1    ((enum_t)(QS_USER + 5))
#define QS_USER2    ((enum_t)(QS_USER + 10))
#define QS_USER3    ((enum_t)(QS_USER + 15))
#define QS_USER4    ((enum_t)(QS_USER + 20))

// QS ID group offsets (for QS_LOC_FILTER())
#define QS_ID_AO   ((uint_fast16_t)0)
#define QS_ID_EP   ((uint_fast16_t)64)
#define QS_ID_EQ   ((uint_fast16_t)80)
#define QS_ID_AP   ((uint_fast16_t)96)

// QS ID groups (for QS_LOC_FILTER())
#define QS_IDS_ALL ((int_fast16_t)0xF0)
#define QS_IDS_AO  ((int_fast16_t)0xF1)
#define QS_IDS_EP  ((int_fast16_t)0xF2)
#define QS_IDS_EQ  ((int_fast16_t)0xF3)
#define QS_IDS_AP  ((int_fast16_t)0xF4)

//============================================================================
// interface used only for internal implementation, but not in applications
#ifdef QP_IMPL
    // predefined QS trace records
    #define QS_BEGIN_PRE(rec_, qsId_)   if (false) {
    #define QS_END_PRE()                }
    #define QS_U8_PRE(data_)            ((void)0)
    #define QS_2U8_PRE(data1_, data2_)  ((void)0)
    #define QS_U16_PRE(data_)           ((void)0)
    #define QS_U32_PRE(data_)           ((void)0)
    #define QS_TIME_PRE()               ((void)0)
    #define QS_SIG_PRE(sig_)            ((void)0)
    #define QS_OBJ_PRE(obj_)            ((void)0)
    #define QS_FUN_PRE(fun_)            ((void)0)
    #define QS_EQC_PRE(ctr_)            ((void)0)
    #define QS_MPC_PRE(ctr_)            ((void)0)
    #define QS_TEC_PRE(ctr_)            ((void)0)

    #define QS_TR_CRIT_ENTRY()           ((void)0)
    #define QS_TR_CRIT_EXIT()            ((void)0)
    #define QS_TR_ISR_ENTRY(isrnest_, prio_) ((void)0)
    #define QS_TR_ISR_EXIT(isrnest_, prio_)  ((void)0)
#endif // QP_IMPL

#endif // QS_DUMMY_H_
