<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# NEC uPD3301

The PC-8001 and PC-8801 use a DMA row of characters followed by position and attribute pairs.
This differs from the 8275's inline attributes, so the controller is separate. Commands and
colour latches follow MAME upd3301.cpp and pc8001.cpp. The host schedules a burst one row
ahead. Light pen, transparent DMA spacing and programmable retrace timing remain open.
