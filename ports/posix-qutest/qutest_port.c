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

// expose features from the 2008 POSIX standard (IEEE Standard 1003.1-2008)
#define _POSIX_C_SOURCE 200809L

#ifndef Q_SPY
    #error Q_SPY must be defined for QUTest application
#endif // Q_SPY

#define QP_IMPL             // this is QP implementation
#include "qp_port.h"        // QP port
#include "qsafe.h"          // QP Functional Safety (FuSa) System
#include "qs_port.h"        // QS port

#include "safe_std.h"       // portable "safe" <stdio.h>/<string.h> facilities
#include <stdlib.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <netinet/in.h>
#include <netdb.h>
#include <errno.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>

#define QS_TX_SIZE     (8*1024)
#define QS_RX_SIZE     (2*1024)
#define QS_TX_CHUNK    QS_TX_SIZE
#define QS_TIMEOUT_MS  10L

#define INVALID_SOCKET -1
#define SOCKET_ERROR   -1

//Q_DEFINE_THIS_MODULE("qutest_port")

// local variables ...........................................................
static int l_sock = INVALID_SOCKET;
static struct timespec const c_timeout = { 0, QS_TIMEOUT_MS*1000000L };

static char *l_rxBuf;
static size_t l_rxBufLen;

#define QS_EXIT_QSPY_LOST  2     // exit code: the QSPY connection was lost
#define QS_CLOSE_TOUT_MS   1000L // max wait for QSPY to close its side [ms]
#define QS_FLUSH_TOUT_MS   5000L // max wait for QSPY to accept output [ms]

#ifndef MSG_NOSIGNAL // no MSG_NOSIGNAL? (e.g., macOS uses SO_NOSIGPIPE)
#define MSG_NOSIGNAL 0
#endif

// The connection to QSPY has been lost (e.g., QSPY has terminated):
// report it and terminate, so that no orphaned test executable remains.
static void connectionLost(void) {
    FPRINTF_S(stderr, "%s\n", "<TARGET> ERROR QSPY connection lost");
    if (l_sock != INVALID_SOCKET) {
        close(l_sock);
        l_sock = INVALID_SOCKET;
    }
    exit(QS_EXIT_QSPY_LOST);
}

// milliseconds elapsed since 't0' (monotonic clock)
static long msSince(struct timespec const *t0) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long)(((t.tv_sec - t0->tv_sec) * 1000L)
        + ((t.tv_nsec - t0->tv_nsec) / 1000000L));
}

static void sigIntHandler(int dummy); // prototype
static void sigIntHandler(int dummy) {
    (void)dummy; // unused parameter
    // NOTE: only async-signal-safe calls are allowed in a signal handler
    if (l_sock != INVALID_SOCKET) {
        close(l_sock);
    }
    _exit(-1);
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

    // initialize the QS transmit and receive buffers
    static uint8_t qsBuf[QS_TX_SIZE];   // buffer for QS-TX channel
    QS_initBuf(qsBuf, sizeof(qsBuf));

    static uint8_t qsRxBuf[QS_RX_SIZE]; // buffer for QS-RX channel
    QS_rxInitBuf(qsRxBuf, sizeof(qsRxBuf));
    l_rxBuf    = (char *)qsRxBuf;
    l_rxBufLen = sizeof(qsRxBuf);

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
            if (connect(l_sock, rp->ai_addr, rp->ai_addrlen)
                == SOCKET_ERROR)
            {
                close(l_sock);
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
    status = fcntl(l_sock, F_GETFL, 0);
    if (status == -1) {
        FPRINTF_S(stderr,
            "<TARGET> ERROR   Socket configuration failed errno=%d\n",
            errno);
        goto error;
    }
    if (fcntl(l_sock, F_SETFL, status | O_NONBLOCK) != 0) {
        FPRINTF_S(stderr, "<TARGET> ERROR   Failed to set non-blocking socket "
            "errno=%d\n", errno);
        goto error;
    }

#ifdef SO_NOSIGPIPE // no SIGPIPE when QSPY is gone (e.g., macOS)
    {
        int sockopt_on = 1;
        (void)setsockopt(l_sock, SOL_SOCKET, SO_NOSIGPIPE,
                         &sockopt_on, sizeof(sockopt_on));
    }
#endif
    // NOTE: no SO_LINGER: the socket is closed deterministically in
    // QS_onCleanup() (shutdown, wait for QSPY, close)
    QS_onFlush();

    // install the SIGINT (Ctrl-C) signal handler
    struct sigaction sig_act;
    memset(&sig_act, 0, sizeof(sig_act));
    sig_act.sa_handler = &sigIntHandler;
    sigaction(SIGINT, &sig_act, NULL);

    return 1U; // success

error:
    return 0U; // failure
}
//............................................................................
void QS_onCleanup(void) {
    if (l_sock == INVALID_SOCKET) { // already closed (or never opened)?
        return; // NOTE: this function can be called more than once
    }
    QS_onFlush(); // send out all the QS data buffered so far

    // Deterministic close: shut down the sending side, so that QSPY
    // receives all the data sent so far, followed by the end of the stream.
    // QSPY then closes its side, which ends the (bounded) wait below.
    // Any input arriving meanwhile is read and discarded, because closing
    // a socket with unread input would abort (reset) the connection, which
    // can discard data still in transit.
    if (shutdown(l_sock, SHUT_WR) == 0) {
        struct timespec t0;
        clock_gettime(CLOCK_MONOTONIC, &t0);
        for (;;) {
            long const left = QS_CLOSE_TOUT_MS - msSince(&t0);
            if (left <= 0L) {
                break; // QSPY did not close its side in time
            }
            fd_set readSet;
            FD_ZERO(&readSet);
            FD_SET(l_sock, &readSet);
            struct timeval tv = { left / 1000L, (left % 1000L) * 1000L };
            int const status = select(l_sock + 1, &readSet,
                                      NULL, NULL, &tv);
            if (status < 0) {
                if (errno == EINTR) {
                    continue; // interrupted by a signal: wait again
                }
                break;
            }
            if (status == 0) {
                break; // timeout
            }
            ssize_t const n = recv(l_sock, l_rxBuf, l_rxBufLen, 0);
            if (n > 0) {
                continue; // discard the input
            }
            if ((n < 0)
                && ((errno == EAGAIN) || (errno == EWOULDBLOCK)
                    || (errno == EINTR)))
            {
                continue; // no input available at this time
            }
            break; // QSPY has closed its side (n == 0) or error
        }
    }
    close(l_sock);
    l_sock = INVALID_SOCKET;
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
        long waited = 0L; // time waited for QSPY to accept data [ms]
        for (;;) { // for-ever until break or return
            int const nSent = (int)(send(l_sock, (char const *)(data),
                (size_t)(len), MSG_NOSIGNAL));
            if (nSent == SOCKET_ERROR) { // sending failed?
                if ((errno == EWOULDBLOCK) || (errno == EAGAIN)
                    || (errno == EINTR)) {
                    // QSPY does not accept data at this time...
                    if (waited >= QS_FLUSH_TOUT_MS) {
                        FPRINTF_S(stderr, "%s\n",
                            "<TARGET> ERROR QSPY does not accept data");
                        connectionLost();
                    }
                    // sleep for the timeout and then loop back
                    // to send() the SAME data again
                    nanosleep(&c_timeout, NULL);
                    waited += QS_TIMEOUT_MS;
                }
                else { // some other socket error (e.g., QSPY is gone)
                    FPRINTF_S(stderr,
                        "<TARGET> ERROR   sending data over TCP,Err=%d\n",
                        errno);
                    connectionLost();
                }
            }
            else if (nSent < len) { // sent fewer than requested?
                // adjust the data and loop back to send() the rest
                data += nSent;
                len  -= nSent;
                waited = 0L; // progress made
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
    ssize_t const len = recv(l_sock, l_rxBuf, l_rxBufLen - 1U, 0);
    if (len > 0) { // any data received?
        QS_rxParseBuf((uint16_t)(len));
    }
    else if (len == 0) { // QSPY has closed the connection?
        connectionLost();
    }
    else if ((errno != EAGAIN) && (errno != EWOULDBLOCK)
             && (errno != EINTR))
    {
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
            0L, (QS_TIMEOUT_MS * 1000L)
        };

        // selective, timed blocking on the TCP/IP socket...
        int const status = select(l_sock + 1, &readSet,
                                  NULL, NULL, &timeout);
        if (status < 0) {
            if (errno != EINTR) { // NOT just interrupted by a signal?
                FPRINTF_S(stderr, "<TARGET> ERROR socket select,errno=%d\n",
                    errno);
                connectionLost();
            }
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
