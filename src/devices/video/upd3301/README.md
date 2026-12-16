<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# NEC uPD3301

The PC-8001 and PC-8801 use a DMA row of characters followed by position and attribute pairs.
This differs from the 8275's inline attributes, so the controller is separate. Commands and
colour latches follow MAME upd3301.cpp and pc8001.cpp. The host schedules a burst one row
ahead. `rows()`, `height()` and `retrace_rows()` give the programmed frame, which the PC-88 core runs
its frames to (display rows plus retrace rows, times the rasters a row). Light pen and transparent DMA
spacing remain open.
