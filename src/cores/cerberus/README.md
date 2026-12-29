<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# CERBERUS

The Byte Attic's CERBERUS 2080 (2021) and CERBERUS 2100 (2023): a Z80 and a WDC W65C02S sharing 64K of memory, of
which CAT, the BIOS in an ATmega328P, runs one at a time at 4 or 8 MHz, with a 640x480 VGA text and graphics display,
graphic characters in eight colours and a buzzer. `docs/cerberus.md` is the reference; this folder holds:

- **`cerberus.*`**: the machine: 64K of RAM, the two processors and their clocks against the 25.175 MHz pixel clock,
  the 50 Hz interrupt timer, the typed start of a program put on a card, the debugger for whichever processor CAT
  has selected, and the factory.
- **`cat.*`**: CAT written again in C++ from breakintoprogram's `cat.ino`, `hardware.h`, `fileio.h` and `config.h`:
  its prompt, editor, commands, status line, mailbox, the 50 Hz timer, the SD card through `devices/storage/sd_card`,
  and the buzzer with Arduino's `tone()` (`Buzzer`). Its work is a script of small operations carried out one memory
  access at a time, so nothing blocks `run_frame` and a state may be saved in the middle of a load.
- **`video.*`**: FAT-SCUNK and FAT-CAVIA (the CPLD equations of TheByteAttic's `CPLD_Files`): the VGA frame of 800 x
  525 pixel clocks with its 40 x 30 characters, the colours by token, and where the video port is reading, for the
  dual-ported memories' wait on a write.
- **`keyboard.*`**: a PC keyboard in the PS/2 socket as Vitrine's controls and on-screen keyboard, with the US key
  map's codes that CAT's PS2Keyboard library gives.
- **`media.*`, `programs.*`**: the `sd` slot: a card image, or a single program (`.bin`, `.prg`, `.bbc`) put on a card
  with the firmware files CAT needs, with how the processors are told apart and how the program is started.

**Tests**: `tests/cerberus_tests.cpp` (`[cerberus]`).
