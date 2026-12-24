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
#define QP_IMPL           // this is QP implementation
#include "qs_port.h"      // QS port
#include "qs_pkg.h"       // QS package-scope internal interface

//============================================================================
//! @cond INTERNAL

//............................................................................
//! @static @private @memberof QS
void QS_f32_fmt_(
    uint8_t const format,
    float32_t const f)
{
    union F32Rep {
        float32_t f;
        uint32_t  u;
    } fu32; // the internal binary representation
    uint8_t chksum      = QS_priv_.chksum; // put in a temporary (register)
    uint8_t * const buf = QS_priv_.buf;    // put in a temporary (register)
    QSCtr head          = QS_priv_.head;   // put in a temporary (register)
    QSCtr const end     = QS_priv_.end;    // put in a temporary (register)

    fu32.f = f; // assign the binary representation

    QS_priv_.used += 5U; // 5 bytes about to be added

    // NOTE: No escaping needed while inserting the format byte because
    // the format has QS_F32_FMT (0x6) in the lower nibble, which can
    // never be equal to QS_FRAME (0x?E) or QS_ESC (0x?D).
    QS_INSERT_BYTE_(format) // no escaping
    chksum += (uint8_t)format; // update checksum

    // insert 4 bytes...
    for (uint_fast8_t i = 4U; i != 0U; --i) {
        QS_INSERT_ESC_BYTE_((uint8_t)fu32.u)
        fu32.u >>= 8U;
    }

    QS_priv_.head   = head;   // save the head
    QS_priv_.chksum = chksum; // save the checksum
}

//............................................................................
//! @static @private @memberof QS
void QS_f64_fmt_(
    uint8_t const format,
    float64_t const d)
{
    union F64Rep {
        float64_t d;
        uint32_t  u[2];
    } fu64; // the internal binary representation
    uint8_t chksum      = QS_priv_.chksum;
    uint8_t * const buf = QS_priv_.buf;
    QSCtr head          = QS_priv_.head;
    QSCtr const end     = QS_priv_.end;

    // static constant union to detect endianness of the machine
    static union U32Rep {
        uint32_t u32;
        uint8_t  u8[4];
    } const endian = { (uint32_t)0x7F000000U };

    fu64.d = d; // assign the binary representation

    // is this a big-endian machine?
    if (endian.u8[0] != 0U) {
        // swap fu64.u[0] <-> fu64.u[1]...
        uint32_t const tmp = fu64.u[0];
        fu64.u[0] = fu64.u[1];
        fu64.u[1] = tmp;
    }

    QS_priv_.used += 9U; // 9 bytes about to be added

    // NOTE: No escaping needed while inserting the format byte because
    // the format has QS_F64_FMT (0x7) in the lower nibble, which can
    // never be equal to QS_FRAME (0x?E) or QS_ESC (0x?D).
    QS_INSERT_BYTE_(format) // no escaping
    chksum += (uint8_t)format; // update checksum

    // output 4 bytes from fu64.u[0]...
    for (uint_fast8_t i = 4U; i > 0U; --i) {
        QS_INSERT_ESC_BYTE_((uint8_t)fu64.u[0])
        fu64.u[0] >>= 8U;
    }

    // output 4 bytes from fu64.u[1]...
    for (uint_fast8_t i = 4U; i > 0U; --i) {
        QS_INSERT_ESC_BYTE_((uint8_t)fu64.u[1])
        fu64.u[1] >>= 8U;
    }

    QS_priv_.head   = head;   // save the head
    QS_priv_.chksum = chksum; // save the checksum
}

//! @endcond
