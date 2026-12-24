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

#ifndef Q_SPY
    #error Q_SPY must be defined for QUTest application
#endif // Q_SPY

#define QP_IMPL             // this is QP implementation
#include "qp_port.h"        // QP port
#include "qsafe.h"          // QP Functional Safety (FuSa) System
#include "qs_port.h"        // QS port

#include "safe_std.h"       // portable "safe" <stdio.h>/<string.h> facilities
#include <stdlib.h>
#include <time.h>

// Minimum required Windows version is Windows-XP or newer (0x0501)
#ifdef WINVER
#undef WINVER
#endif
#ifdef _WIN32_WINNT
#undef _WIN32_WINNT
#endif

#define WINVER _WIN32_WINNT_WINXP
#define _WIN32_WINNT _WIN32_WINNT_WINXP

#include <ws2tcpip.h>

//Q_DEFINE_THIS_MODULE("qutest_port")

#define QS_TX_SIZE     (8*1024)
#define QS_RX_SIZE     (2*1024)
#define QS_TX_CHUNK    QS_TX_SIZE
#define QS_TIMEOUT_MS  10U

// local variables ...........................................................
static SOCKET l_sock = INVALID_SOCKET;

static char *l_rxBuf;
static size_t l_rxBufLen;

#define QS_EXIT_QSPY_LOST  2     // exit code: the QSPY connection was lost
#define QS_CLOSE_TOUT_MS   1000U // max wait for QSPY to close its side [ms]
#define QS_FLUSH_TOUT_MS   5000U // max wait for QSPY to accept output [ms]

static bool l_wsaInit = false; // Windows Sockets initialized?

// The connection to QSPY has been lost (e.g., QSPY has terminated):
// report it and terminate, so that no orphaned test executable remains.
static void connectionLost(void) {
    FPRINTF_S(stderr, "%s\n", "<TARGET> ERROR QSPY connection lost");
    if (l_sock != INVALID_SOCKET) {
        closesocket(l_sock);
        l_sock = INVALID_SOCKET;
    }
    exit(QS_EXIT_QSPY_LOST);
}

//============================================================================
uint8_t QS_onStartup(void const *arg) {
    char hostName[128];
    char const *serviceName = "6601";  // default QSPY server port
    char const *src;
    char *dst;
    int status;

    struct addrinfo *result = NULL;
    struct addrinfo *rp = NULL;
    struct addrinfo hints;
    ULONG  ioctl_opt;
    WSADATA wsaData;

    // initialize the QS transmit and receive buffers
    static uint8_t qsBuf[QS_TX_SIZE];   // buffer for QS-TX channel
    QS_initBuf(qsBuf, sizeof(qsBuf));

    static uint8_t qsRxBuf[QS_RX_SIZE]; // buffer for QS-RX channel
    QS_rxInitBuf(qsRxBuf, sizeof(qsRxBuf));
    l_rxBuf    = (char *)qsRxBuf;
    l_rxBufLen = sizeof(qsRxBuf);

    // initialize Windows sockets version 2.2
    if (WSAStartup(MAKEWORD(2, 2), &wsaData) == NO_ERROR) {
        l_wsaInit = true;
    }
    else {
        FPRINTF_S(stderr, "<TARGET> ERROR %s\n",
                  "Windows Sockets cannot be initialized");
        goto error;
    }

    // extract hostName from 'arg' (hostName:port_remote)...
    src = (arg != (void *)0)
          ? (char const *)arg
          : "localhost"; // default QSPY host
    dst = hostName;
    while ((*src != '\0')
           && (*src != ':')
           && (dst < &hostName[sizeof(hostName) - 1]))
    {
        *dst++ = *src++;
    }
    *dst = '\0'; // zero-terminate hostName

    // extract serviceName from 'arg' (hostName:serviceName)...
    if (*src == ':') {
        serviceName = src + 1;
    }
    //PRINTF_S("<TARGET> Connecting to QSPY on Host=%s:%s...\n",
    //         hostName, serviceName);

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    status = getaddrinfo(hostName, serviceName, &hints, &result);
    if (status != 0) {
        FPRINTF_S(stderr,
            "<TARGET> ERROR   cannot resolve host Name=%s:%s,Err=%d\n",
            hostName, serviceName, status);
        goto error;
    }

    for (rp = result; rp != NULL; rp = rp->ai_next) {
        l_sock = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
        if (l_sock != INVALID_SOCKET) {
            if (connect(l_sock, rp->ai_addr, (int)rp->ai_addrlen)
                == SOCKET_ERROR)
            {
                closesocket(l_sock);
                l_sock = INVALID_SOCKET; // try the next address
            }
            else {
                break; // connected
            }
        }
    }

    freeaddrinfo(result);

    // socket could not be opened & connected?
    if (l_sock == INVALID_SOCKET) {
        FPRINTF_S(stderr,
            "<TARGET> ERROR   cannot connect to QSPY at host=%s:%s\n",
            hostName, serviceName);
        goto error;
    }

    // set the socket to non-blocking mode
    ioctl_opt = 1;
    if (ioctlsocket(l_sock, (long int)FIONBIO, &ioctl_opt) != NO_ERROR) {
        FPRINTF_S(stderr,
            "<TARGET> ERROR   Failed to set non-blocking socket WSAErr=%d\n",
            WSAGetLastError());
        goto error;
    }

    // NOTE: no SO_DONTLINGER: the socket is closed deterministically in
    // QS_onCleanup() (shutdown, wait for QSPY, close)

    //PRINTF_S("<TARGET> Connected to QSPY at Host=%s:%d\n",
    //       hostName, port_remote);
    QS_onFlush();

    return 1U; // success

error:
    return 0U; // failure
}
//............................................................................
void QS_onCleanup(void) {
    if (l_sock != INVALID_SOCKET) { // NOT closed yet?
        // NOTE: this function can be called more than once
        QS_onFlush(); // send out all the QS data buffered so far

        // Deterministic close: shut down the sending side, so that QSPY
        // receives all the data sent so far, followed by the end of the stream.
        // QSPY then closes its side, which ends the (bounded) wait below.
        // Any input arriving meanwhile is read and discarded, because closing
        // a socket with unread input would abort (reset) the connection, which
        // can discard data still in transit.
        if (shutdown(l_sock, SD_SEND) == 0) {
            DWORD const t0 = GetTickCount();
            for (;;) {
                DWORD const dt = GetTickCount() - t0;
                if (dt >= QS_CLOSE_TOUT_MS) {
                    break; // QSPY did not close its side in time
                }
                DWORD const left = QS_CLOSE_TOUT_MS - dt;
                fd_set readSet;
                FD_ZERO(&readSet);
                FD_SET(l_sock, &readSet);
                struct timeval tv = {
                    (long)(left / 1000U),
                    (long)((left % 1000U) * 1000U)
                };
                int const status = select(0, &readSet,
                                          NULL, NULL, &tv);
                if ((status == SOCKET_ERROR) || (status == 0)) {
                    break; // error or timeout
                }
                int const n = recv(l_sock, l_rxBuf,
                                   (int)(l_rxBufLen), 0);
                if (n > 0) {
                    continue; // discard the input
                }
                if ((n == SOCKET_ERROR)
                    && (WSAGetLastError() == WSAEWOULDBLOCK))
                {
                    continue; // no input available at this time
                }
                break; // QSPY has closed its side (n == 0) or error
            }
        }
        closesocket(l_sock);
        l_sock = INVALID_SOCKET;
    }
    if (l_wsaInit) {
        WSACleanup();
        l_wsaInit = false;
    }
}
//............................................................................
void QS_onReset(void) {
    QS_onCleanup();
    //PRINTF_S("\n%s\n", "QS_onReset");
    exit(0);
}
//............................................................................
void QS_onFlush(void) {
    // NOTE:
    // No critical section in QS_onFlush() to avoid nesting of critical
    // sections in case QS_onFlush() is called from Q_onError().

    if (l_sock == INVALID_SOCKET) { // socket NOT initialized?
        FPRINTF_S(stderr, "%s\n", "<TARGET> ERROR   invalid TCP socket");
        return;
    }

    uint16_t nBytes = QS_TX_CHUNK;
    uint8_t const *data;
    while ((data = QS_getBlock(&nBytes)) != (uint8_t *)0) {
        int len = (int)(nBytes);
        unsigned waited = 0U; // time waited for QSPY to accept data [ms]
        for (;;) { // for-ever until break or return
            int const nSent = (int)(send(l_sock, (char const *)(data), len, 0));
            if (nSent == SOCKET_ERROR) { // sending failed?
                int const err = WSAGetLastError();
                if (err == WSAEWOULDBLOCK) {
                    // QSPY does not accept data at this time...
                    if (waited >= QS_FLUSH_TOUT_MS) {
                        FPRINTF_S(stderr, "%s\n",
                            "<TARGET> ERROR QSPY does not accept data");
                        connectionLost();
                    }
                    // sleep for the timeout and then loop back
                    // to send() the SAME data again
                    Sleep(QS_TIMEOUT_MS);
                    waited += QS_TIMEOUT_MS;
                }
                else { // some other socket error (e.g., QSPY is gone)
                    FPRINTF_S(stderr,
                        "<TARGET> ERROR   sending data over TCP,Err=%d\n",
                        err);
                    connectionLost();
                }
            }
            else if (nSent < len) { // sent fewer than requested?
                // adjust the data and loop back to send() the rest
                data += nSent;
                len  -= nSent;
                waited = 0U; // progress made
            }
            else {
                break;
            }
        }
        // set nBytes for the next call to QS_getBlock()
        nBytes = QS_TX_CHUNK;
    }
}
//............................................................................
void QS_doInput(void) {
    // NOTE: at most (buffer length - 1) bytes, because QS_rxParseBuf()
    // needs the "head" index to stay inside the QS-RX buffer
    int const len = recv(l_sock, l_rxBuf, (int)(l_rxBufLen - 1U), 0);
    if (len > 0) { // any data received?
        QS_rxParseBuf((uint16_t)(len));
    }
    else if (len == 0) { // QSPY has closed the connection?
        connectionLost();
    }
    else if (WSAGetLastError() != WSAEWOULDBLOCK) {
        connectionLost(); // the connection has failed
    }
    else {
        // no input available at this time
    }
}

//............................................................................
void QS_onTestLoop() {
    QS_tstPriv_.inTestLoop = true;
    while (QS_tstPriv_.inTestLoop) {
        fd_set readSet;
        FD_ZERO(&readSet);
        FD_SET(l_sock, &readSet);

        struct timeval timeout = {
            (long)(0), (long)(QS_TIMEOUT_MS * 1000U)
        };

        // selective, timed blocking on the TCP/IP socket...
        int const status = select(0, &readSet,
                                  NULL, NULL, &timeout);
        if (status == SOCKET_ERROR) {
            FPRINTF_S(stderr,
                "<TARGET> ERROR socket select,WSAErr=%d\n",
                WSAGetLastError());
            connectionLost();
        }
        else if ((status > 0) && FD_ISSET(l_sock, &readSet)) {
            QS_doInput(); // NOTE: exits if the connection is lost
        }
        else {
            // timeout
        }

        QS_onFlush();
    }
    // set inTestLoop to true in case calls to QS_onTestLoop() nest,
    // which can happen through the calls to QS_TEST_PAUSE().
    QS_tstPriv_.inTestLoop = true;
}
