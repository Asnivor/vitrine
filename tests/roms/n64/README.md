<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Nintendo 64 processor cartridge

Assemble from the repository root with
`python tools/testrom/asm.py tests/roms/n64/n64.asm tests/roms/n64/n64.z64`.
The boot block runs in SP DMEM. It writes eight big-endian words to RDRAM
at 0x1000. Expect 63 twice, 4, 3, 0x12345678 twice, 0x20 and 0x4e363421.
The last word confirms return from the exception handler.

The CPU then fills a 320 by 240 framebuffer at 0x100000. Read the bars
from left to right as white, yellow, cyan, green, magenta, red, blue and
black. The first and last rows check the CPU store path and VI source
format independently of the RSP and RDP.

Next the CPU copies the cartridge's RSP program to IMEM. The RSP squares
the most negative fractional value and stores both the saturated result
and the low accumulator slice. After BREAK the CPU copies them to RDRAM
at 0x1020 as the word 0x7fff8000.

The RDP reads a list from DMEM and draws a black panel over the bars.
It contains a point-sampled square, a shaded triangle and a filtered
square. The two squares use the same 4 by 4 texture. The CPU records
the Full Sync interrupt at 0x1024.

The last loop queues a stereo square wave of about 500 Hz at the NTSC
clock. Left and right have opposite polarity. The CPU refills the AI
queue whenever its second slot becomes available.
