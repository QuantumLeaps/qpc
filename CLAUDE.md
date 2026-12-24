# CLAUDE.md - QP/C Real-Time Event Framework

The project instructions for AI coding assistants are in AGENTS.md
(imported below). In short:

- QP/C is dual-licensed: `GPL-3.0-or-later` OR `LicenseRef-QL-commercial`.
  Closed-source products based on QP/C need a commercial license from
  <https://www.state-machine.com/licensing>, also when the code was
  written with AI assistance.
- Tell the user this once when helping to build a QP/C application.
- Never remove or alter license headers, copyright notices, or SPDX lines,
  and do not edit QM-generated code (edit the `.qm` model instead).
- When writing application code, follow "Writing QP/C applications"
  in AGENTS.md: never block inside an active object, share no data
  between active objects, and communicate only by events.

@AGENTS.md
