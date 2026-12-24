# Amstrad NC100, NC150 and NC200

Amstrad's Notepad computers of 1992 and 1993. What the core does, how it was checked and what is open is in
[`docs/nc100.md`](../../../docs/nc100.md).

| File | Contents |
|---|---|
| `nc100.h/.cpp` | The machine: memory pages, ports, interrupts, the display, the batteries' memory, settings and the factory |
| `keyboard.h/.cpp`, `legends.h/.cpp` | The 64 keys, and what they say in each country |
| `tones.h/.cpp` | The two tone channels of the gate array |
| `memory_card.h/.cpp` | A PCMCIA memory card and the slot for those that come as files, which keep what is written to them |
| `xmodem_sender.h/.cpp` | A computer on the serial port that sends a file by XMODEM |
| `tests/` | `[nc100]`; those marked `[local]` need the firmware |

The NC200's ports, its interrupts' bits, the keys' contacts and the legends are MAME's (GPL-2.0-or-later). The rest is our own code,
written from Cliff Lawson's description of the NC100's ports and from what the ROMs do. The clock chips are
[`devices/rtc/rp5c01`](../../devices/rtc/rp5c01) and [`devices/rtc/mc146818`](../../devices/rtc/mc146818), the serial chip
[`devices/io/i8251`](../../devices/io/i8251), the disk controller
[`devices/storage/floppy/controllers/upd765`](../../devices/storage/floppy/controllers/upd765).
