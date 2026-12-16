<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# NEC PC-80S31

The PC-8801 disk subsystem runs its own Z80 at 4 MHz. Each end of the parallel cable
has a mode 0 8255. Port A goes to B and upper C to lower C, following MAME pc80s31k.cpp.
F8 reads pulse terminal count and writes drive the two motors. The K variant can read high-density
D88 disks at 500 kbit/s. The adapter translates the FM boot side separately from
the MFM data tracks. Disk BASIC reads and writes have been checked on 2D media.
Only booting has been checked on 2HD.
