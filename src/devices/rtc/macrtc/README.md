<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Macintosh clock and parameter RAM

Apple's 343-0040 (20 bytes of parameter RAM: the 128K, 512K and 512Ke) and 343-0042 (256 bytes: the Plus and later),
on three wires of the VIA. The seconds count from midnight on 1 January 1904. The machine gives it a starting date
and tells it of each second; it never reads the host's clock.

A command byte, then a data byte either way; the later chip adds two-byte commands that reach all 256 bytes, and
keeps the first chip's 20 at 0x10-0x1F and 0x08-0x0B. The write-protect bit guards everything but itself.

## Origin

MAME `src/devices/machine/macrtc.cpp` (R. Belmont, BSD-3-Clause).

## Tests

`tests/macrtc_tests.cpp`, tag `[macrtc]`.
