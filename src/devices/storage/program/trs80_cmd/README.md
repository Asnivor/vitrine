<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# TRS-80 programs (.cmd)

Records, each with a code and a length. 01 loads a block (its length includes the address, and 0, 1 and 2 stand for 256,
257 and 258), 02 gives the address to start at, 05 is the program's name, and the loader passes over the rest.

From MAME @ `db241df3f0` `src/mame/trs/trs80_quik.cpp` (BSD-3-Clause) and the "File Loader" part of the Model 4
technical reference. The shortest lengths are as real files have them.
