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

// QF configuration for QV -- data members of the QActive class...

// QActive event queue type
#define QACTIVE_EQUEUE_TYPE     QEQueue

// QF interrupt disable/enable, see NOTE2
#ifdef __thumb__  // THUMB mode?

    #define QF_INT_DISABLE()    __asm volatile ("cpsid i" ::: "memory")
    #define QF_INT_ENABLE()     __asm volatile ("cpsie i" ::: "memory")
    #define QF_INT_ENABLE_ALL() __asm volatile ("cpsie if" ::: "memory")

#elif (defined __arm__) // ARM mode?

    #define QF_INT_DISABLE()   \
        __asm volatile ("MSR cpsr_c,#(0x1F | 0x80)" ::: "cc", "memory")
    #define QF_INT_ENABLE() \
        __asm volatile ("MSR cpsr_c,#(0x1F)" ::: "cc", "memory")
    #define QF_INT_ENABLE_ALL() \
        __asm volatile ("MSR cpsr_c,#(0x1F)" ::: "cc", "memory")
#else
    #error Incorrect CPU mode. Must be either __arm__ or __thumb__.
#endif

// Cortex-R provide the CLZ instruction for fast LOG2
#define QF_LOG2(n_) ((uint8_t)(32U - __builtin_clz(n_)))

// QF critical section entry/exit, see NOTE3
#define QF_CRIT_STAT            uint32_t cpsr_;
#define QF_CRIT_ENTRY() do { \
    __asm volatile ("MRS %0,cpsr" : "=r" (cpsr_) :: "cc"); \
    QF_INT_DISABLE(); \
} while (false)

#define QF_CRIT_EXIT() \
    __asm volatile ("MSR cpsr_c,%0" :: "r" (cpsr_) : "cc", "memory")

#define QF_CRIT_EST()          QF_INT_DISABLE()
#define QF_CRIT_EXIT_NOP()     __asm volatile ("ISB" ::: "memory")

// macro to put the CPU to sleep inside QV_onIdle(), see NOTE5
#define QV_CPU_SLEEP() do { \
    __asm volatile ("DSB" ::: "memory"); \
    __asm volatile ("WFI" ::: "memory"); \
    QF_INT_ENABLE(); \
} while (false)

// QV-specific port initialization (clears SCTLR.VE), see NOTE4
#define QV_INIT()   QV_init()

// include files -------------------------------------------------------------
#include "qp.h"        // QP framework
#include "qv.h"        // QV kernel

// prototypes of the QV port functions (qv_port.c)
void QV_init(void);
void QF_IRQ_Handler(void); // IRQ exception handler (dispatcher), NOTE4

//============================================================================
// NOTE2:
// The FIQ-type interrupts are NEVER disabled in this port, so the FIQ is
// a "kernel-unaware" interrupt. If the FIQ is ever used in the application,
// it must be an "ARM FIQ"-type function. For this to work, the FIQ
// stack needs to be initialized.
//
// NOTE3:
// This port implements the "save and restore" interrupt status policy,
// which again never disables the FIQ-type interrupts. This policy allows
// for nesting critical sections, which is necessary inside IRQ-type
// interrupts that run with interrupts (IRQ) disabled.
// The "memory" clobber keeps the compiler from moving memory accesses out of
// the critical section (it is a COMPILER BARRIER only, no instruction).
//
// NOTE4:
// All IRQ-type interrupts are "kernel-aware" and go through the IRQ
// dispatcher QF_IRQ_Handler() (qv_port.c), which must be the target of the
// IRQ exception vector at address 0x18 ("B QF_IRQ_Handler" in the HALCoGen
// file sys_intvecs.asm). QV_init() clears SCTLR.VE ("IRQ offset via VIC"),
// so that the IRQ goes through that vector, and checks the vector. The
// application ISRs are plain C functions (no "interrupt" keyword), registered
// in the VIM RAM, which run with IRQ disabled.
//
// NOTE5:
// QV_CPU_SLEEP() is called with interrupts disabled. The DSB instruction
// completes all outstanding memory accesses before the CPU goes to sleep.
// An interrupt that arrives before or during the DSB stays pending, and WFI
// then returns immediately, so no wake-up is lost.
//

#endif // QP_PORT_H_

