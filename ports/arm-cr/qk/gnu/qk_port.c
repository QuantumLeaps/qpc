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
#define QP_IMPL 1U
#include "qp_port.h"
#include "qsafe.h"        // QP Functional Safety (FuSa) Subsystem

Q_DEFINE_THIS_MODULE("qk_port")

// TI Hercules VIM (Vectored Interrupt Manager), see NOTE1
#ifndef QF_VIM_IRQINDEX
#define QF_VIM_IRQINDEX  (*(uint32_t const volatile *)0xFFFFFE00U)
#endif
#ifndef QF_VIM_RAM
#define QF_VIM_RAM       ((QF_IsrHandler const volatile *)0xFFF82000U)
#endif
#ifndef QF_IRQ_VECTOR
#define QF_IRQ_VECTOR    (QF_irqVector_())
// read the IRQ exception vector at address 0x18; the empty asm statement
// hides the constant low address from GCC, which would otherwise treat it
// as a NULL-pointer offset (-Warray-bounds, GCC 12 and newer)
static inline uint32_t QF_irqVector_(void) {
    uint32_t const volatile *p = (uint32_t const volatile *)0x00000018U;
    __asm volatile ("" : "+r" (p));
    return *p;
}
#endif

typedef void (*QF_IsrHandler)(void);

// prototypes ----------------------------------------------------------------
void QK_irq_(void);

//============================================================================
// Port-specific initialization of QK, called from QF_init(), see NOTE2
void QK_init(void) {
    // clear the SCTLR.VE bit, so that the IRQ goes through the exception
    // vector (address 0x18) and not directly to the VIM entry
    uint32_t sctlr;
    __asm volatile ("MRC p15, 0, %0, c1, c0, 0" : "=r" (sctlr));
    sctlr &= ~(1U << 24U);
    __asm volatile ("MCR p15, 0, %0, c1, c0, 0\n"
                    " ISB" :: "r" (sctlr) : "memory");

    // the IRQ exception vector must branch to QF_IRQ_Handler, see NOTE2
    uint32_t const offset =
        (((uint32_t)&QF_IRQ_Handler - 0x18U - 8U) >> 2U) & 0x00FFFFFFU;
    QF_CRIT_STAT
    QF_CRIT_ENTRY();
    Q_ASSERT_INCRIT(100, QF_IRQ_VECTOR == (0xEA000000U | offset));
    QF_CRIT_EXIT();
}

//============================================================================
// IRQ dispatcher, C part, called from QF_IRQ_Handler with IRQ DISABLED
__attribute__ ((used, target ("arm")))
void QK_irq_(void) {
    // index of the active IRQ channel + 1 (0 means "no active IRQ")
    uint32_t const idx = QF_VIM_IRQINDEX & 0xFFU;

    // the dispatcher must be entered with an active VIM channel
    Q_REQUIRE_INCRIT(200, idx != 0U);

    // the interrupt nesting counter must not overflow
    Q_REQUIRE_INCRIT(210, QK_priv_.intNest < 0xFFU);

    ++QK_priv_.intNest; // the ISR runs in the ISR context

    // call the application ISR registered in the VIM RAM for this channel.
    // NOTE: the ISR is a plain C function (AAPCS), see NOTE3
    (*QF_VIM_RAM[idx])();

    --QK_priv_.intNest;
    if (QK_priv_.intNest == 0U) { // returning to the task level?
        if (QK_sched_() != 0U) { // preemption needed?
            QK_activate_(); // activate any unlocked AOs (IRQ DISABLED)
        }
    }
}

//============================================================================
// IRQ exception handler (dispatcher), assembly part, see NOTE4
__attribute__ ((naked, target ("arm")))
void QF_IRQ_Handler(void) {
__asm volatile (
    "  SUB     LR, LR, #4\n"       // return address of the preempted code
    "  SRSDB   #31!\n"             // push LR_irq, SPSR_irq on the SYS stack
    "  CPS     #31\n"              // switch to SYS mode (IRQ still disabled)
    "  PUSH    {R0-R3, R12}\n"     // push the AAPCS caller-saved registers
#ifdef __ARM_FP
    "  VMRS    R12, FPSCR\n"       // push the VFP caller-saved context
    "  STMFD   SP!, {R12}\n"
    "  VMRS    R12, FPEXC\n"
    "  STMFD   SP!, {R12}\n"
    "  VPUSH   {D0-D7}\n"
#endif
    "  AND     R3, SP, #4\n"       // align the stack to 8 bytes (AAPCS)
    "  SUB     SP, SP, R3\n"
    "  PUSH    {R3, LR}\n"         // push the alignment and LR_sys
    "  BL      QK_irq_\n"          // C part of the dispatcher (ARM state)
    "  POP     {R3, LR}\n"
    "  ADD     SP, SP, R3\n"       // undo the stack alignment
#ifdef __ARM_FP
    "  VPOP    {D0-D7}\n"          // pop the VFP caller-saved context
    "  LDMFD   SP!, {R12}\n"
    "  VMSR    FPEXC, R12\n"
    "  LDMFD   SP!, {R12}\n"
    "  VMSR    FPSCR, R12\n"
#endif
    "  POP     {R0-R3, R12}\n"
    "  RFEIA   SP!\n"              // return to the preempted code
    );
}

//============================================================================
// NOTE1:
// The dispatcher reads the active IRQ channel from the IRQINDEX register of
// the TI Hercules VIM and calls the ISR registered for this channel in the
// VIM RAM (entry 0 is the phantom vector, entry n+1 is VIM channel n). For a
// Cortex-R MCU with a different interrupt controller, define QF_VIM_IRQINDEX
// and QF_VIM_RAM accordingly (or adapt QK_irq_()).
//
// NOTE2:
// HALCoGen startup code sets SCTLR.VE ("IRQ offset via VIC"), so that the
// CPU branches directly to the VIM entry of the active IRQ. QK_init() clears
// SCTLR.VE, so that every IRQ goes through the IRQ exception vector at
// address 0x18, which must contain the instruction "B QF_IRQ_Handler"
// (in HALCoGen file sys_intvecs.asm). QK_init() checks this instruction
// (error id 100), because a vector that still loads the VIM vector register
// would branch to a plain C function in IRQ mode.
//
// NOTE3:
// All IRQ-type interrupts in this port are "kernel-aware" and go through
// QF_IRQ_Handler. The ISRs registered in the VIM RAM for IRQ channels must
// be plain C functions (no compiler "interrupt" keyword). They run in the
// SYS mode with IRQ disabled; FIQ remains enabled. The FIQ is
// "kernel-unaware" and is handled outside of this dispatcher.
//
// NOTE4:
// QF_IRQ_Handler is a "naked" function that contains only basic assembly,
// which is the only use of a naked function supported by GCC. All C code,
// including the call to the application ISR and the QK scheduler, is in the
// regular C function QK_irq_() (ARM state, so the BL needs no state change),
// which saves the registers R4-R11 that it uses (AAPCS). QF_IRQ_Handler
// saves the registers R0-R3, R12, LR (and D0-D7, FPSCR, FPEXC when the VFP
// is used) on the SYS-mode stack.
