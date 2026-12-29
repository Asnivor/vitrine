<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# DS6417

Dallas Semiconductor's memory card of 32K with a battery, on three wires: the "Save-It" card of Tandy's VIS. A command of 56 bits, the lowest first,
says what to do and where; then the bytes follow for as long as the clock runs.

Ported from MAME @ db241df3f0 `src/devices/machine/ds6417.{h,cpp}` (BSD-3-Clause, Carl). As there, the command's own checksum isn't compared.
