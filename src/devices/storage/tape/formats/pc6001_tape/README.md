<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# NEC cassette images

P6 and CAS are byte streams (MAME pc6001.cpp and the TOSEC Astero and Ascend headers).
The PC-88 CAS encoder supplies a 1200 baud waveform for the deck. Fast loading
shortens the leader. P6T handling assumes a single raw stream before the directory.
No local P6T was available to check multi-block timing or baud changes.
