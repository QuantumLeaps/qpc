# QP/C Zephyr Module Definition
This directory contains only the
[Zephyr module](https://docs.zephyrproject.org/latest/develop/modules.html)
definition `module.yml` of QP/C. Zephyr requires this file to be located
in the `zephyr` directory at the root of the module (`qpc/zephyr`).

The actual QP/C port to Zephyr (`qp_port.h`, `qf_port.c`, `qs_port.h`,
`CMakeLists.txt`, `Kconfig`) is located in
[`qpc/ports/zephyr`](../ports/zephyr), like all other QP/C ports.
See [`qpc/ports/zephyr/README.md`](../ports/zephyr/README.md) for how to use
the module, and [`qpc/examples/zephyr`](../examples/zephyr) for examples.

> NOTE: Up to QP/C 8.1.x, the whole Zephyr port was located here.
