# QP/C Zephyr module
# SPDX-License-Identifier: GPL-3.0-or-later OR LicenseRef-QL-commercial

if(CONFIG_QPC)

set(QPC_DIR ${CMAKE_CURRENT_LIST_DIR}/../..)

zephyr_library_named(qpc)

# QP/C includes (also visible to the application)
zephyr_include_directories(
  ${QPC_DIR}/include
  ${QPC_DIR}/ports/zephyr
)

# NOTE: the application provides qp_config.h and adds its directory to the
# include path (zephyr_include_directories()), as in all other QP/C ports.

zephyr_library_sources(
  ${QPC_DIR}/src/qf/qep_hsm.c
  ${QPC_DIR}/src/qf/qep_msm.c
  ${QPC_DIR}/src/qf/qf_act.c
  ${QPC_DIR}/src/qf/qf_defer.c
  ${QPC_DIR}/src/qf/qf_dyn.c
  ${QPC_DIR}/src/qf/qf_mem.c
  ${QPC_DIR}/src/qf/qf_ps.c
  ${QPC_DIR}/src/qf/qf_qact.c
  ${QPC_DIR}/src/qf/qf_qeq.c
  ${QPC_DIR}/src/qf/qf_qmact.c
  ${QPC_DIR}/src/qf/qf_time.c
  ${QPC_DIR}/ports/zephyr/qf_port.c
)

# QF idle loop (QF_onIdle() callback)
if(CONFIG_QPC_IDLE)
  zephyr_compile_definitions(QF_IDLE)
endif()

# QS software tracing (QP/Spy)
if(CONFIG_QPC_QSPY)
  zephyr_compile_definitions(Q_SPY)
  zephyr_library_sources(
    ${QPC_DIR}/src/qs/qs.c
    ${QPC_DIR}/src/qs/qs_rx.c
    ${QPC_DIR}/src/qs/qs_fp.c
    ${QPC_DIR}/src/qs/qs_64bit.c
    ${QPC_DIR}/src/qs/qstamp.c
  )
endif()

endif() # CONFIG_QPC
