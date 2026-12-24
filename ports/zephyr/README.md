[![QP Zephyr Module](./qp-zephyr.jpg)](https://www.state-machine.com/qpc/zephyr.html)

# About the QPC Zephyr Module
This directory defines the
[QP/C real-time event framework](https://github.com/QuantumLeaps/qpc)
as a [Zephyr module](https://docs.zephyrproject.org/latest/develop/modules.html)
named `qpc`. This directory (`qpc/ports/zephyr`) contains the QP/C port to
Zephyr (`qp_port.h`, `qf_port.c`, `qs_port.h`) and the module build files
(`CMakeLists.txt`, `Kconfig`).

The module definition `qpc/zephyr/module.yml` must stay in the `zephyr`
directory at the root of `qpc`, where Zephyr looks for it. It points to the
build files in `qpc/ports/zephyr`.

> NOTE: Up to QP/C 8.1.x, the Zephyr port was located in `qpc/zephyr`.
Projects that added `qpc/zephyr` to the include path need to use
`qpc/ports/zephyr` instead, or better, use the module as described below.


# Adding the Module to a Zephyr Application
There are two ways to make the `qpc` module available to a Zephyr
application:

1. **As an extra module** (used by the examples in `qpc/examples/zephyr`).
In the application `CMakeLists.txt`, *before* `find_package(Zephyr)`:

```cmake
set(QPC_DIR <path-to>/qpc)
list(APPEND ZEPHYR_EXTRA_MODULES ${QPC_DIR})
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
```

2. **As a project in your west manifest** (`west.yml`), for example:

```yaml
manifest:
  remotes:
    - name: quantum-leaps
      url-base: https://github.com/QuantumLeaps
  projects:
    - name: qpc
      remote: quantum-leaps
      revision: v8.2.0
      path: modules/lib/qpc
```

followed by `west update`. In this case, do NOT also add qpc
to `ZEPHYR_EXTRA_MODULES`.


# Configuring the QPC Zephyr Module
The module is enabled in the application `prj.conf`:

```ini
CONFIG_QPC=y
```

The other Kconfig options of the module are build switches:

| Kconfig option    | Effect                                   | Default |
|-------------------|------------------------------------------|---------|
| `CONFIG_QPC_IDLE` | defines `QF_IDLE` (QF idle loop)          | n |
| `CONFIG_QPC_QSPY` | defines `Q_SPY` and adds the QS sources (selects `CONFIG_QPC_IDLE`) | n |

## QP/C Configuration (qp_config.h)
As in all other QP/C ports, the application provides the QP/C
configuration file `qp_config.h` (see `qpc/templates/qp_config.h`) and adds
its directory to the include path in the application `CMakeLists.txt`:

```cmake
zephyr_include_directories(src)
```

The Zephyr Kconfig options (`CONFIG_...`) are available in `qp_config.h`,
because Zephyr includes the generated `autoconf.h` in every compilation.
Therefore, `qp_config.h` can derive the QP/C settings from the Zephyr
configuration instead of duplicating it. For example, the examples use:

```c
#define QF_MAX_ACTIVE  (CONFIG_NUM_PREEMPT_PRIORITIES - 1)
```

# QF Idle Loop
With `CONFIG_QPC_IDLE=y` (always set with `CONFIG_QPC_QSPY=y`), `QF_run()`
lowers the priority of the main thread to the lowest preemptive Zephyr
priority and calls the application callback `QF_onIdle()` in a loop.
No Active Object may use that Zephyr priority, which
`QF_MAX_ACTIVE` defined as `(CONFIG_NUM_PREEMPT_PRIORITIES - 1)` guarantees
(and `QActive_start()` checks).


# Activating QSPY Software Tracing
The QP/C Zephyr Module supports the
[QSPY Software Tracing](https://www.state-machine.com/qtools/qpspy.html).
To build the "QSPY" configuration, set `CONFIG_QPC_QSPY=y`, either in the
`prj.conf` file or in the command-line for the build. For example:

```bash
west build -b nucleo_h743zi -- -DCONFIG_QPC_QSPY=y
```

The application must provide the QS callbacks (`QS_onStartup()`,
`QS_onFlush()`, `QS_onGetTime()`, `QS_onReset()`, `QS_onCommand()`) and
`QF_onIdle()`, which outputs the trace data (see the examples in
`qpc/examples/zephyr`).


# SMP Note
The port supports Zephyr SMP (`CONFIG_SMP`), for example on the dual-core
ESP32 (see `examples/zephyr/dpp`, board `esp32_devkitc/esp32/procpu`):

- The QF critical section uses a Zephyr spinlock (`k_spin_lock()`), which
  is safe on SMP.
- The AO threads created before `QF_run()` are created suspended and are
  started in `QF_run()`, so that no AO runs before the framework is started,
  also on the other CPU(s).
- The QF scheduler lock uses `k_sched_lock()`, which on SMP prevents
  preemption only on the calling CPU (see NOTE2 in `qp_port.h`). Therefore,
  when an event is published, a subscriber on another CPU can start
  processing it before all subscribers have received it. The event itself
  is safe (it is recycled only after the publisher and all subscribers are
  done with it).
- AO threads need larger stacks on SMP and on CPUs other than single-core
  Cortex-M. Measured with the Zephyr thread analyzer for the DPP example
  (QEMU): up to 552 bytes on RISC-V 32-bit SMP, 596 bytes on Xtensa,
  1008 bytes on Cortex-A53 (64-bit) SMP. The examples use 2048 bytes there
  and 512 bytes on single-core Cortex-M.
