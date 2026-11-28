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

#define SCB_SYSPRI   ((uint32_t volatile *)0xE000ED18U)
#define NVIC_IP      ((uint32_t volatile *)0xE000E400U)
#define SCB_CPACR   *((uint32_t volatile *)0xE000ED88U)
#define FPU_FPCCR   *((uint32_t volatile *)0xE000EF34U)

// helper macros to "stringify" values
#define VAL(x) #x
#define STRINGIFY(x) VAL(x)

//============================================================================
// interrupts and critical section...
//
// NOTE:
// The following interrupt disabling/enabling as well as critical section
// entry/exit functions implement the run-time check of the non-nesting
// critical section (error ids 100, 101, 110, 111). They are NOT "weak"
// and must not be replaced at the application level.

extern char const QF_port_module_[];
__attribute__((used)) // prevent removal with link-time optimization
char const QF_port_module_[] = "qv_port";

//............................................................................
// Unconditionally disable interrupts.
// NOTE: this function must NOT use the stack.
//
// Description:
// When QF_USE_BASEPRI is defined, interrupts are disabled with BASEPRI.
// Otherwise interrupts are disabled with the PRIMASK register.
// Additionally, the function also asserts that the interrupts are
// NOT disabled upon the entry to the function, which means that
// this interrupt management policy CANNOT nest.
__attribute__ ((used, naked))
void QF_int_disable_(void) {
__asm volatile (
#ifdef QF_USE_BASEPRI   //--------- use BASEPRI for interrupt disabling?
#ifndef Q_UNSAFE        //--------- check (not in the Q_UNSAFE build)
    "  MRS     r0,PRIMASK       \n" // r0 <- PRIMASK (must not be set)
    "  CBNZ    r0,QF_int_disable_error\n" // assert(PRIMASK == 0) before the erratum bracket
#endif                  //--------- Q_UNSAFE
    "  MRS     r0,BASEPRI       \n" // r0 <- previous BASEPRI
    "  MOVS    r1,#" STRINGIFY(QF_USE_BASEPRI) "\n"
    "  CPSID   i                \n" // Cortex-M7 r0p1 erratum 837070 workaround
    "  MSR     BASEPRI,r1       \n" // raise BASEPRI (with PRIMASK set)
    "  CPSIE   i                \n" // Cortex-M7 r0p1 erratum 837070 workaround
#else                   //--------- use PRIMASK for disabling interrupts
    "  MRS     r0,PRIMASK       \n" // r0 <- previous PRIMASK
    "  CPSID   i                \n" // set PRIMASK
#endif                  //--------- use PRIMASK for disabling interrupts
#ifndef Q_UNSAFE        //--------- check (not in the Q_UNSAFE build)
    "  CMP     r0,#0            \n" // assert(PRIMASK/BASEPRI == 0)
    "  BNE     QF_int_disable_error\n"
    "  BX      lr               \n"
    "QF_int_disable_error:      \n"
    "  CPSID   i                \n" // Q_onError() runs with interrupts disabled
    "  LDR     r0,QF_int_disable_module \n"
    "  MOVS    r1,#100          \n"
    "  LDR     r2,QF_int_disable_onError \n"
    "  BX      r2               \n"

    // Literal pool ---------------
    "  .ALIGN  2                \n"
    "QF_int_disable_module:     \n"
    "  .WORD QF_port_module_    \n"
    "QF_int_disable_onError:    \n"
    "  .WORD Q_onError          \n"
#else                   //--------- no check in the Q_UNSAFE build
    "  BX      lr               \n"
#endif                  //--------- Q_UNSAFE
    : : : "memory"); // explicit memory clobber, see NOTE1
}
//............................................................................
// Unconditionally enable interrupts.
// NOTE: this function must NOT use the stack.
//
// Description:
// When QF_USE_BASEPRI is defined, interrupts are enabled with BASEPRI.
// Otherwise interrupts are enabled with the PRIMASK register.
// Additionally, the function also asserts that the interrupts ARE
// disabled upon the entry to the function, which means that
// this interrupt management policy CANNOT nest.
__attribute__ ((used, naked))
void QF_int_enable_(void) {
__asm volatile (
#ifdef QF_USE_BASEPRI   //--------- use BASEPRI for enabling interrupts?
    "  MRS     r0,BASEPRI       \n" // r0 <- previous BASEPRI
#else                   //--------- use PRIMASK for enabling interrupts
    "  MRS     r0,PRIMASK       \n" // r0 <- previous PRIMASK
#endif                  //--------- use PRIMASK for enabling interrupts

#ifndef Q_UNSAFE        //--------- check (not in the Q_UNSAFE build)
    "  CMP     r0,#0            \n" // assert(PRIMASK/BASEPRI != 0)
    "  BEQ     QF_int_enable_error\n"
#endif                  //--------- check
#ifdef QF_USE_BASEPRI   //--------- use BASEPRI for enabling interrupts?
    "  MOVS    r1,#0            \n"
    "  MSR     BASEPRI,r1       \n" // lower BASEPRI (erratum 837070 N/A)
#else                   //--------- use PRIMASK for enabling interrupts
    "  CPSIE   i                \n" // clear PRIMASK
#endif                  //--------- use PRIMASK for enabling interrupts
    "  BX      lr               \n"
#ifndef Q_UNSAFE        //--------- error path (not in the Q_UNSAFE build)
    "QF_int_enable_error:       \n"
    "  CPSID   i                \n" // Q_onError() runs with interrupts disabled
    "  LDR     r0,QF_int_enable_module \n"
    "  MOVS    r1,#101          \n"
    "  LDR     r2,QF_int_enable_onError \n"
    "  BX      r2               \n"

    // Literal pool ---------------
    "  .ALIGN  2                \n"
    "QF_int_enable_module:      \n"
    "  .WORD QF_port_module_    \n"
    "QF_int_enable_onError:     \n"
    "  .WORD Q_onError          \n"
#endif                  //--------- error path
    : : : "memory"); // explicit memory clobber, see NOTE1
}
//............................................................................
// Enter QF critical section.
// NOTE: this function must NOT use the stack.
//
// Description:
// When QF_USE_BASEPRI is defined, critical section uses BASEPRI.
// Otherwise, critical section uses the PRIMASK register.
// Additionally, the function also asserts that the interrupts are
// NOT disabled upon the entry to the function, which means that
// this critical section CANNOT nest.
__attribute__ ((used, naked))
void QF_crit_entry_(void) {
__asm volatile (
#ifdef QF_USE_BASEPRI   //--------- use BASEPRI for critical section?
#ifndef Q_UNSAFE        //--------- check (not in the Q_UNSAFE build)
    "  MRS     r0,PRIMASK       \n" // r0 <- PRIMASK (must not be set)
    "  CBNZ    r0,QF_crit_entry_error\n" // assert(PRIMASK == 0) before the erratum bracket
#endif                  //--------- Q_UNSAFE
    "  MRS     r0,BASEPRI       \n" // r0 <- previous BASEPRI
    "  MOVS    r1,#" STRINGIFY(QF_USE_BASEPRI) "\n"
    "  CPSID   i                \n" // Cortex-M7 r0p1 erratum 837070 workaround
    "  MSR     BASEPRI,r1       \n" // raise BASEPRI (with PRIMASK set)
    "  CPSIE   i                \n" // Cortex-M7 r0p1 erratum 837070 workaround
#else                   //--------- use PRIMASK for critical section
    "  MRS     r0,PRIMASK       \n" // r0 <- previous PRIMASK
    "  CPSID   i                \n" // set PRIMASK
#endif                  //--------- use PRIMASK for critical section
#ifndef Q_UNSAFE        //--------- check (not in the Q_UNSAFE build)
    "  CMP     r0,#0            \n" // assert(PRIMASK/BASEPRI == 0)
    "  BNE     QF_crit_entry_error\n"
    "  BX      lr               \n"
    "QF_crit_entry_error:       \n"
    "  CPSID   i                \n" // Q_onError() runs with interrupts disabled
    "  LDR     r0,QF_crit_entry_module \n"
    "  MOVS    r1,#110          \n"
    "  LDR     r2,QF_crit_entry_onError \n"
    "  BX      r2               \n"

    // Literal pool ---------------
    "  .ALIGN  2                \n"
    "QF_crit_entry_module:      \n"
    "  .WORD QF_port_module_    \n"
    "QF_crit_entry_onError:     \n"
    "  .WORD Q_onError          \n"
#else                   //--------- no check in the Q_UNSAFE build
    "  BX      lr               \n"
#endif                  //--------- Q_UNSAFE
    : : : "memory"); // explicit memory clobber, see NOTE1
}
//............................................................................
// Exit QF critical section.
// NOTE: this function must NOT use the stack.
//
// description:
// When QF_USE_BASEPRI is defined, critical section uses BASEPRI.
// Otherwise, critical section uses the PRIMASK register.
// Additionally, the function also asserts that the interrupts ARE
// disabled upon the entry to the function, which means that
// this critical section CANNOT nest.
__attribute__ ((used, naked))
void QF_crit_exit_(void) {
__asm volatile (
#ifdef QF_USE_BASEPRI   //--------- use BASEPRI for critical section?
    "  MRS     r0,BASEPRI       \n" // r0 <- previous BASEPRI
#else                   //--------- use PRIMASK for critical section
    "  MRS     r0,PRIMASK       \n" // r0 <- previous PRIMASK
#endif                  //--------- use PRIMASK for critical section
#ifndef Q_UNSAFE        //--------- check (not in the Q_UNSAFE build)
    "  CMP     r0,#0            \n" // assert(PRIMASK/BASEPRI != 0)
    "  BEQ     QF_crit_exit_error\n"
#endif                  //--------- check
#ifdef QF_USE_BASEPRI   //--------- use BASEPRI for critical section?
    "  MOVS    r1,#0            \n"
    "  MSR     BASEPRI,r1       \n" // lower BASEPRI (erratum 837070 N/A)
#else                   //--------- use PRIMASK
    "  CPSIE   i                \n" // clear PRIMASK
#endif                  //--------- use PRIMASK
    "  BX      lr               \n"
#ifndef Q_UNSAFE        //--------- error path (not in the Q_UNSAFE build)
    "QF_crit_exit_error:        \n"
    "  CPSID   i                \n" // Q_onError() runs with interrupts disabled
    "  LDR     r0,QF_crit_exit_module \n"
    "  MOVS    r1,#111          \n"
    "  LDR     r2,QF_crit_exit_onError \n"
    "  BX      r2               \n"

    // Literal pool ---------------
    "  .ALIGN  2                \n"
    "QF_crit_exit_module:       \n"
    "  .WORD QF_port_module_    \n"
    "QF_crit_exit_onError:      \n"
    "  .WORD Q_onError          \n"
#endif                  //--------- error path
    : : : "memory"); // explicit memory clobber, see NOTE1
}

//============================================================================
// Initialize the exception priorities and IRQ priorities to safe values.
//
// description:
// On ARMv7-M or higher, this QF port disables interrupts by means of the
// BASEPRI register. However, this method cannot disable interrupt
// priority zero, which is the default for all interrupts out of reset.
// The following code changes the SysTick priority and all IRQ priorities
// to the safe value QF_USE_BASEPRI, which the QF critical section can disable.
// This avoids breaching of the QF critical sections in case the
// application programmer forgets to explicitly set priorities of all
// "kernel aware" interrupts.
//
// NOTE: The IRQ priorities established in QV_init() can be later changed
// by the application-level code.
void QV_init(void) {

#ifdef QF_USE_BASEPRI   //--------- use BASEPRI for critical section?

    // BASEPRI threshold as an unsigned 32-bit value
    // NOTE: the shifts below must not be performed in a signed type
    uint32_t const basepri = QF_USE_BASEPRI;

    // SCB_SYSPRI[2]:  SysTick
    SCB_SYSPRI[2] = (SCB_SYSPRI[2] | (basepri << 24U));

    // set all possible IRQ priorities to QF_USE_BASEPRI...
    // NOTE: ARMv8-M supports up to 480 IRQs, ARMv7-M up to 240 IRQs
#if (__ARM_ARCH >= 8)
    for (uint_fast8_t n = 0U; n < (480U/sizeof(uint32_t)); ++n) {
#else
    for (uint_fast8_t n = 0U; n < (240U/sizeof(uint32_t)); ++n) {
#endif
        NVIC_IP[n] = (basepri << 24U) | (basepri << 16U)
                     | (basepri << 8U) | basepri;
    }

#endif                  //--------- use BASEPRI for critical section

#ifdef __ARM_FP         //--------- if VFP available...
    // make sure that the FPU is enabled by setting CP10 & CP11 Full Access
    SCB_CPACR = (SCB_CPACR | ((3UL << 20U) | (3UL << 22U)));

    // FPU automatic state preservation (ASPEN) lazy stacking (LSPEN)
    FPU_FPCCR = (FPU_FPCCR | (1U << 30U) | (1U << 31U));
#endif                  //--------- VFP available
}

//============================================================================
#if (__ARM_ARCH == 6) // if ARMv6-M...

// hand-optimized quick LOG2 in assembly (no CLZ instruction in ARMv6-M)
// NOTE:
// The inline GNU assembler does not accept mnemonics MOVS, LSRS and ADDS,
// but for ARMv6-M the mnemonics MOV, LSR and ADD always set the condition
// flags in the PSR.
__attribute__ ((used, naked, optimize("-fno-stack-protector")))
uint_fast8_t QF_qlog2(uint32_t x) {
    Q_UNUSED_PAR(x); // generates no code (avoids unused-parameter warning)
__asm volatile (
    "  MOV     r1,#0            \n"
#if (QF_MAX_ACTIVE > 16U)
    "  LSR     r2,r0,#16        \n"
    "  BEQ     QF_qlog2_1       \n"
    "  MOV     r1,#16           \n"
    "  MOV     r0,r2            \n"
    "QF_qlog2_1:                \n"
#endif
#if (QF_MAX_ACTIVE > 8U)
    "  LSR     r2,r0,#8         \n"
    "  BEQ     QF_qlog2_2       \n"
    "  ADD     r1, r1,#8        \n"
    "  MOV     r0, r2           \n"
    "QF_qlog2_2:                \n"
#endif
    "  LSR     r2,r0,#4         \n"
    "  BEQ     QF_qlog2_3       \n"
    "  ADD     r1,r1,#4         \n"
    "  MOV     r0,r2            \n"
    "QF_qlog2_3:                \n"
    "  LDR     r2,QF_qlog2_LUT_addr \n"
    "  LDRB    r0,[r2,r0]       \n"
    "  ADD     r0,r1,r0         \n"
    "  BX      lr               \n"

    // Literal pool ---------------
    "  .ALIGN  2                \n"
    "QF_qlog2_LUT_addr:         \n"
    "  .WORD  QF_qlog2_LUT      \n"
    "QF_qlog2_LUT:              \n"
    "  .BYTE 0, 1, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4"
    );
}

#endif // ARMv6-M

//============================================================================
// NOTE1:
// The "memory" clobber: tells the compiler this asm may read and/or write
// memory beyond the (empty) operand list, i.e. it is NOT a pure register-only
// operation.
//
// Effect inside this function: none by itself, since the function body
// is nothing but this one asm statement (naked, no other C code to
// flush/reload around it).
//
// Effect on the rest of the program (the actual reason it's here): if this
// function's body is ever visible to interprocedural or whole-program (LTO)
// analysis, the clobber forces the compiler to classify it as having memory
// side effects, so it can never be auto-promoted to "pure" or "const".
// That keeps every CALL SITE of the function treated as opaque: the compiler
// cannot hoist a load of shared state (e.g., variables inside the critical
// section) from before the call to after it, nor sink a store from after the
// call to before it. In other words, it makes this call a full COMPILER
// BARRIER at the exact point where interrupts (and therefore ISR-driven
// writes to that shared state) become live again, rather than relying on
// "naked functions happen not to get inlined or auto-purified by this compiler
// version", which is default behavior, not a guaranteed contract.
//
// This is a COMPILER BARRIER only, not a CPU barrier. It says nothing about
// instruction reordering or pipeline effects around CPSIE/MSR BASEPRI on the
// core itself; that side is handled separately.
//
// Use in "naked" functions: the GCC documentation supports only basic asm
// statements in "naked" functions, because the operands of an extended asm
// statement can require compiler-generated code, which a "naked" function
// does not have. The asm statements with the "memory" clobber have NO
// operands, so the compiler generates no code of its own for them, and each
// such function consists of the listed instructions only.
