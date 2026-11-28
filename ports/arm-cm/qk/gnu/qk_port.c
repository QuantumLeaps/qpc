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
#define NVIC_EN      ((uint32_t volatile *)0xE000E100U)
#define NVIC_IP      ((uint32_t volatile *)0xE000E400U)
#define SCB_CPACR   *((uint32_t volatile *)0xE000ED88U)
#define FPU_FPCCR   *((uint32_t volatile *)0xE000EF34U)
#define NVIC_PEND    0xE000E200
#define SCB_ICSR     0xE000ED04

// helper macros to "stringify" values
#define VAL(x) #x
#define STRINGIFY(x) VAL(x)

//============================================================================

// prototypes ----------------------------------------------------------------
void PendSV_Handler(void);
#ifdef QK_USE_IRQ_HANDLER           // if use IRQ...
void QK_USE_IRQ_HANDLER(void);
#else                               // use default (NMI)
void NMI_Handler(void);
#endif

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
char const QF_port_module_[] = "qk_port";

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
// NOTE: The IRQ priorities established in QK_init() can be later changed
// by the application-level code.
void QK_init(void) {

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

    // SCB_SYSPRI[2]: PendSV set to priority 0xFF (lowest)
    SCB_SYSPRI[2] = (SCB_SYSPRI[2] | (0xFFU << 16U));

#ifdef QK_USE_IRQ_NUM   //--------- QK IRQ specified?
    // The QK port is configured to use a given ARM Cortex-M IRQ #
    // to return to thread mode (default is to use the NMI exception)

    // clear the IRQ priority to 0 (highest)
    NVIC_IP[QK_USE_IRQ_NUM >> 2U] &= ~(0xFFU << (8U*(QK_USE_IRQ_NUM & 3U)));

    // enable the IRQ
    NVIC_EN[QK_USE_IRQ_NUM >> 5U] = (1U << (QK_USE_IRQ_NUM & 0x1FU));
#endif                  //--------- QK IRQ specified

#ifdef __ARM_FP         //--------- if VFP available...
    // make sure that the FPU is enabled by setting CP10 & CP11 Full Access
    SCB_CPACR = (SCB_CPACR | ((3UL << 20U) | (3UL << 22U)));

    // FPU automatic state preservation (ASPEN) lazy stacking (LSPEN)
    FPU_FPCCR = (FPU_FPCCR | (1U << 30U) | (1U << 31U));
#endif                  //--------- VFP available
}

//============================================================================
// The PendSV exception is used for handling asynchronous preemption in QK.
// The use of the PendSV exception is the recommended and most efficient
// method for performing context switches in ARM Cortex-M.
//
// The PendSV exception should have the lowest priority in the whole system
// (0xFF, see QK_init). All other exceptions and interrupts should have higher
// priority.
//
// Also, *all* "kernel aware" ISRs in the QK application must call the
// QK_ISR_EXIT() macro, which triggers PendSV when it detects a need for
// a context switch or asynchronous preemption.
//
// Due to tail-chaining and its lowest priority, the PendSV exception will be
// entered immediately after the exit from the *last* nested interrupt (or
// exception). In QK, this is exactly the time when the QK activator needs to
// handle the asynchronous preemption.
//
// NOTE:
// The inline GNU assembler does not accept mnemonics MOVS, LSRS and ADDS,
// but for ARMv6-M the mnemonics MOV, LSR and ADD always set the condition
// flags in the PSR.
__attribute__ ((used, naked, optimize("-fno-stack-protector")))
void PendSV_Handler(void) {
__asm volatile (
    "  PUSH    {r0,lr}          \n" // save stack-aligner + EXC_RETURN

    //<<<<<<<<<<<<<<<<<<<<<<< CRITICAL SECTION BEGIN <<<<<<<<<<<<<<<<<<<<<<<<
    "  LDR     r0,PendSV_QF_int_disable \n"
    "  BLX     r0               \n" // call QF_int_disable_()

#ifdef QF_MEM_ISOLATE
    "  LDR     r0,PendSV_QF_onMemSys \n"
    "  BLX     r0               \n" // call QF_onMemSys()
#endif

    // The PendSV exception handler can be preempted by an interrupt,
    // which might pend PendSV exception again. The following write to
    // ICSR[27] un-pends any such spurious instance of PendSV.
    "  MOV     r1,#1            \n"
    "  LSL     r1,r1,#27        \n" // r1 := (1 << 27) (UNPENDSVSET bit)
    "  LDR     r2,PendSV_SCB_ICSR \n" // Interrupt Control and State
    "  STR     r1,[r2]          \n" // ICSR[27] := 1 (unpend PendSV)

    // The QK activator must be called in a Thread mode, while this code
    // executes in the Handler mode of the PendSV exception. The switch
    // to the Thread mode is accomplished by returning from PendSV using
    // a fabricated exception stack frame, where the return address is
    // QK_activate_().
    //
    // NOTE: the QK activator is called with interrupts DISABLED and also
    // returns with interrupts DISABLED.
    "  LSR     r3,r1,#3         \n" // r3 := (r1 >> 3), set T bit (new xpsr)
    "  LDR     r2,PendSV_QK_activate \n" // address of QK_activate_
    "  SUB     r2,r2,#1         \n" // align Thumb-address at halfword (new pc)
    "  LDR     r1,PendSV_QK_thread_ret\n" // return address after the call  (new lr)

    "  SUB     sp,sp,#(8*4)     \n" // reserve space for exception stack frame
    "  ADD     r0,sp,#(5*4)     \n" // r0 := 5 registers below the SP
    "  STM     r0!,{r1-r3}      \n" // save xpsr,pc,lr

    "  MOV     r0,#6            \n"
    "  MVN     r0,r0            \n" // r0 := ~6 == 0xFFFFFFF9
#if (__ARM_ARCH != 6)   //--------- if ARMv7-M and higher...
    "  DSB                      \n" // ARM Erratum 838869
#endif                  //--------- ARMv7-M and higher
    "  BX      r0               \n" // exception-return to the QK activator

    // Literal pool ---------------
    "  .ALIGN  2                \n"
    "PendSV_SCB_ICSR:           \n"
    "  .WORD " STRINGIFY(SCB_ICSR) " \n"
    "PendSV_QF_int_disable:     \n"
    "  .WORD QF_int_disable_    \n"
    "PendSV_QK_activate:        \n"
    "  .WORD QK_activate_       \n"
    "PendSV_QK_thread_ret:      \n"
    "  .WORD QK_thread_ret      \n"
#ifdef QF_MEM_ISOLATE
    "PendSV_QF_onMemSys:        \n"
    "  .WORD QF_onMemSys        \n"
#endif
    );
}

//============================================================================
// QK_thread_ret is a helper function executed when the QK activator returns.
//
// After the QK activator returns, we need to resume the preempted
// thread. However, this must be accomplished by a return-from-exception,
// while we are still in the *thread* context. The switching to the
// exception context is accomplished by triggering the NMI exception or
// the selected IRQ (if macro #QK_USE_IRQ_NUM is defined).
//
// NOTE: QK_thread_ret is entered with interrupts DISABLED.
// NOTE: any function calls made from this code corrupt lr, but it is
// NOT used to return from QK_thread_ret(). Instead QK_thread_ret()
// "returns" by entering an exception (either NMI or IRQ).
//
// NOTE:
// The inline GNU assembler does not accept mnemonics MOVS, LSRS and ADDS,
// but for ARMv6-M the mnemonics MOV, LSR and ADD always set the condition
// flags in the PSR.
__attribute__ ((used, naked))
void QK_thread_ret(void) {
    __asm volatile (
    // NOTE: the two labels below are referenced from the exception handler
    // (a different function), so they must be global to stay visible when
    // link-time optimization places the functions in different partitions.
    "  .GLOBAL QK_thread_ret_exc_lo \n"
    "  .GLOBAL QK_thread_ret_exc_hi \n"
#ifdef QF_MEM_ISOLATE
    "  LDR     r0,QK_thread_ret_onMemApp \n"
    "  BLX     r0               \n" // call QF_onMemApp()
#endif

#if (__ARM_ARCH == 6)   //--------- if ARMv6-M...

#ifdef QK_USE_IRQ_NUM   //--------- IRQ defined, use the specified IRQ
    "  LDR     r0,QK_thread_ret_NVIC_PEND_IRQ \n"
    "  MOV     r1,#1            \n"
    "  LSL     r1,r1,#" STRINGIFY(QK_USE_IRQ_NUM & 0x1F) "\n" // r1 := IRQ bit
    "  STR     r1,[r0]          \n" // pend the IRQ
    "QK_thread_ret_exc_lo:      \n" // lowest return address of the exception
    "  CPSIE   i                \n" // enable interrupts with PRIMASK
    "  DSB                      \n" // the pended IRQ must be taken...
    "  ISB                      \n" // ...before the next instruction
    // This code stops here and continues in the IRQ handler

#else                   //--------- use the NMI (default)
    "  LDR     r0,QK_thread_ret_SCB_ICSR \n" // Interrupt Control and State
    "  MOV     r1,#1            \n"
    "  LSL     r1,r1,#31        \n" // r1 := (1 << 31) (NMI bit)
    "  STR     r1,[r0]          \n" // ICSR[31] := 1 (pend NMI)
    "QK_thread_ret_exc_lo:      \n" // lowest return address of the exception
    "  DSB                      \n" // the pended NMI must be taken...
    "  ISB                      \n" // ...before the next instruction
    // This code stops here and continues in the NMI handler
    // NOTE: interrupts remain *disabled*.

#endif                  //--------- use the NMI

#else                   //--------- ARMv7-M and higher...

#ifdef QF_USE_BASEPRI   //--------- QF_USE_BASEPRI
    "  CPSID   i                \n" // disable interrupts with PRIMASK
    "  LDR     r0,QK_thread_ret_int_enable \n"
    "  BLX     r0               \n" // enable interrupts with BASEPRI
#endif                  //--------- QF_USE_BASEPRI
    // NOTE: interrupts remain disabled with PRIMASK

#ifdef __ARM_FP         //--------- if VFP available...
    // make sure that the following IRQ/NMI will NOT use the VFP stack frame
    "  MRS     r0,CONTROL       \n" // r0 := CONTROL
    "  BIC     r0,r0,#4         \n" // r0 := r0 & ~4 (FPCA bit)
    "  MSR     CONTROL,r0       \n" // CONTROL := r0 (clear CONTROL[2] FPCA bit)
    "  ISB                      \n" // ISB after MSR CONTROL (ARM AN321,Sect.4.16)
#endif                  //--------- VFP available

#ifdef QK_USE_IRQ_NUM   //--------- IRQ defined, use the specified IRQ
    "  LDR     r0,QK_thread_ret_NVIC_PEND_IRQ \n"
    "  MOV     r1,#1            \n"
    "  LSL     r1,r1,#" STRINGIFY(QK_USE_IRQ_NUM & 0x1F) "\n" // r1 := IRQ bit
    "  STR     r1,[r0]          \n" // pend the IRQ
    "QK_thread_ret_exc_lo:      \n" // lowest return address of the exception
    // NOTE: with QF_USE_BASEPRI, BASEPRI has been already cleared above
    "  CPSIE   i                \n" // enable interrupts with PRIMASK
    "  DSB                      \n" // the pended IRQ must be taken...
    "  ISB                      \n" // ...before the next instruction
    // This code stops here and continues in the IRQ handler

#else                   //--------- use the NMI (default)
    "  LDR     r0,QK_thread_ret_SCB_ICSR \n" // Interrupt Control and State
    "  MOV     r1,#1            \n"
    "  LSL     r1,r1,#31        \n" // r1 := (1 << 31) (NMI bit)
    "  STR     r1,[r0]          \n" // ICSR[31] := 1 (pend NMI)
    "QK_thread_ret_exc_lo:      \n" // lowest return address of the exception
    "  DSB                      \n" // the pended NMI must be taken...
    "  ISB                      \n" // ...before the next instruction
    // NOTE: this code stops here and continues in the NMI handler
    // NOTE: PRIMASK remains *disabled*.

#endif                  //--------- use the NMI

#endif                  //--------- ARMv7-M and higher

    "QK_thread_ret_exc_hi:      \n" // highest return address of the exception

    // execution should *never* reach here, so the following code
    // enters the Q_onError() error handler
    "  CPSID   i                \n" // Q_onError() runs with interrupts disabled
    "  LDR     r0,QK_thread_ret_module \n"
    "  MOV     r1,#121          \n"
    "  LDR     r2,QK_thread_ret_onError \n"
    "  BX      r2               \n"

    // Literal pool ---------------
    "  .ALIGN  2                \n"
#if (defined QF_USE_BASEPRI) && (__ARM_ARCH != 6)
    "QK_thread_ret_int_enable:  \n"
    "  .WORD QF_int_enable_     \n"
#endif
    "QK_thread_ret_module:      \n"
    "  .WORD QF_port_module_    \n"
    "QK_thread_ret_onError:     \n"
    "  .WORD Q_onError          \n"
#ifdef QK_USE_IRQ_NUM
    "QK_thread_ret_NVIC_PEND_IRQ: \n"
    "  .WORD " STRINGIFY(NVIC_PEND + ((QK_USE_IRQ_NUM >> 5) << 2)) " \n"
#else
    "QK_thread_ret_SCB_ICSR:    \n"
    "  .WORD " STRINGIFY(SCB_ICSR) "\n"
#endif
#ifdef QF_MEM_ISOLATE
    "QK_thread_ret_onMemApp:    \n"
    "  .WORD QF_onMemApp        \n"
#endif
    );
}

//============================================================================
// The following exception handlers are used for returning back to the
// preempted *thread* context.

#ifdef QK_USE_IRQ_NUM   //--------- IRQ defined, use the specified IRQ

// NOTE: The IRQ Handler is entered with interrupts already ENABLED
__attribute__ ((used, naked))
void QK_USE_IRQ_HANDLER(void) {
__asm volatile (
    // The handler must have been entered from QK_thread_ret(), which is
    // verified by the EXC_RETURN value and by the return address in the
    // exception stack frame. Any other origin (e.g., a hardware
    // request of this IRQ) leaves the stack intact and enters the
    // Q_onError() error handler.
    //
    // EXC_RETURN (in lr) must indicate: basic frame without the FPU context
    // (bit 4 set), Thread mode (bit 3 set), Main Stack (bit 2 clear), so the
    // preempted context is in the 8-register frame at the current sp.
    "  MOV     r0,lr            \n" // r0 := EXC_RETURN
    "  MOVS    r1,#0x1C         \n"
    "  AND     r0,r0,r1         \n" // r0 := EXC_RETURN[4:2]
    "  CMP     r0,#0x18         \n"
    "  BNE     QK_irq_error \n" // not basic-frame/Thread/MSP?
    "  LDR     r0,[sp,#(6*4)]   \n" // r0 := return address from the frame
    "  LDR     r1,QK_irq_exc_lo \n"
    "  CMP     r0,r1            \n"
    "  BLO     QK_irq_error \n" // below QK_thread_ret_exc_lo?
    "  LDR     r1,QK_irq_exc_hi \n"
    "  CMP     r0,r1            \n"
    "  BHI     QK_irq_error \n" // above QK_thread_ret_exc_hi?

    "  ADD     sp,sp,#(8*4)     \n" // remove one 8-register exception frame
    "  POP     {r0,pc}          \n" // pop stack aligner and EXC_RETURN to pc
    // NOTE: this causes exception-return to the preempted *thread* context

    "QK_irq_error:  \n"
    "  CPSID   i                \n" // Q_onError() runs with interrupts disabled
    "  LDR     r0,QK_irq_module \n"
    "  MOVS    r1,#122          \n"
    "  LDR     r2,QK_irq_onError \n"
    "  BX      r2               \n"

    // Literal pool ---------------
    "  .ALIGN  2                \n"
    "QK_irq_exc_lo: \n"
    "  .WORD QK_thread_ret_exc_lo \n"
    "QK_irq_exc_hi: \n"
    "  .WORD QK_thread_ret_exc_hi \n"
    "QK_irq_module: \n"
    "  .WORD QF_port_module_    \n"
    "QK_irq_onError: \n"
    "  .WORD Q_onError          \n"
    );
}

#else                   //--------- IRQ NOT defined, use the NMI (default)

// NOTE: The NMI_Handler() is entered with interrupts still DISABLED!
__attribute__ ((naked))
void NMI_Handler(void) {
__asm volatile (
    // The handler must have been entered from QK_thread_ret(), which is
    // verified by the EXC_RETURN value and by the return address in the
    // exception stack frame. Any other origin (e.g., a hardware
    // NMI source) leaves the stack intact and enters the
    // Q_onError() error handler.
    //
    // EXC_RETURN (in lr) must indicate: basic frame without the FPU context
    // (bit 4 set), Thread mode (bit 3 set), Main Stack (bit 2 clear), so the
    // preempted context is in the 8-register frame at the current sp.
    "  MOV     r0,lr            \n" // r0 := EXC_RETURN
    "  MOVS    r1,#0x1C         \n"
    "  AND     r0,r0,r1         \n" // r0 := EXC_RETURN[4:2]
    "  CMP     r0,#0x18         \n"
    "  BNE     QK_nmi_error \n" // not basic-frame/Thread/MSP?
    "  LDR     r0,[sp,#(6*4)]   \n" // r0 := return address from the frame
    "  LDR     r1,QK_nmi_exc_lo \n"
    "  CMP     r0,r1            \n"
    "  BLO     QK_nmi_error \n" // below QK_thread_ret_exc_lo?
    "  LDR     r1,QK_nmi_exc_hi \n"
    "  CMP     r0,r1            \n"
    "  BHI     QK_nmi_error \n" // above QK_thread_ret_exc_hi?

    "  ADD     sp,sp,#(8*4)     \n" // remove one 8-register exception frame

#ifdef QF_USE_BASEPRI  //--------- QF_USE_BASEPRI
    // NOTE: QF_int_enable_() already called
    "  CPSIE   i                \n" // enable interrupts with PRIMASK
#else                  //--------- interrupt disabling with PRIMASK
    "  LDR     r0,NMI_Handler_int_enable \n"
    "  BLX     r0               \n" // enable interrupts with PRIMASK

    // NOTE: calling QF_int_enable_() corrupted the lr (EXC_RETURN), but
    // it is NOT used to used to return from the exception. (See POP {r0,pc})
#endif                  //--------- interrupt disabling with PRIMASK
    "  POP     {r0,pc}          \n" // pop stack aligner and EXC_RETURN to pc
    // NOTE: this causes exception-return to the preempted *thread* context

    "QK_nmi_error:  \n"
    "  CPSID   i                \n" // Q_onError() runs with interrupts disabled
    "  LDR     r0,QK_nmi_module \n"
    "  MOVS    r1,#122          \n"
    "  LDR     r2,QK_nmi_onError \n"
    "  BX      r2               \n"

    // Literal pool ---------------
    "  .ALIGN  2                \n"
    "QK_nmi_exc_lo: \n"
    "  .WORD QK_thread_ret_exc_lo \n"
    "QK_nmi_exc_hi: \n"
    "  .WORD QK_thread_ret_exc_hi \n"
    "QK_nmi_module: \n"
    "  .WORD QF_port_module_    \n"
    "QK_nmi_onError: \n"
    "  .WORD Q_onError          \n"
#ifndef QF_USE_BASEPRI
    "NMI_Handler_int_enable:    \n"
    "  .WORD QF_int_enable_     \n"
#endif
    );
}

#endif                  //--------- use the NMI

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
