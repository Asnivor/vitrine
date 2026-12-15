<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Exeltel bring-up: work log

Worker log for making the Exeltel model of the `exl100` core reach its start-up menu and a
usable prompt. Kept current at every step: what was tried, what the trace showed, what was
concluded. The settled write-up goes to [exl100.md](exl100.md).

## Starting point (2026-12-15)

Known before this session:

- The French system ROM (`exeltel14.bin`) at 0x2168 sends command `0x0B` to the I/O CPU via
  TRAP 13 (the handler at FA21 in the 7040 ROM). The I/O CPU answers `7, 4, F6` + 1270 bytes;
  the main CPU stores them at 0xC100. The ROM compares ten bytes at 0xC380-0xC389 with its
  table at 0x21AB-0x21B4 (`00 00 22 22 22 3e 22 22 1c 00`) and, on mismatch, resets the I/O
  CPU and loops.
- The local `exl100_exeltel_exeltel_7042.bin` (SHA-1 `8452849d...`) is byte for byte the EXL 100's
  TMS7041 (`exl100_exl100_7041.bin`, SHA-1 `b71d5456...`) with file blocks 0x400-0x7FF and
  0x800-0xBFF swapped (crossed address lines). Un-swapped it is identical to the 7041.
  The wanted glyph `A` is at file offset 0x9AC of the 7041 (0x5AC of the swapped dump).
- No local TMS7042 dump, no local Exelmemoire/CROS ROM.

## Step 1: un-swap at firmware load

Added a load-time repair in `Machine::load_firmware`, guarded by `sha1_hex` and the known
swapped-dump SHA-1, swapping file offsets 0x400-0x7FF and 0x800-0xBFF. It was later moved into
`build_tms7042()` (`tms7042.cpp`) so the dump is repaired and then patched in memory.

## Step 2: trace with the un-swapped ROM

Temporary instrumentation logged the I/O CPU's instructions and mailbox transfers (removed
afterwards). With the un-swapped ROM:

- The main CPU still booted through page 6 of its 7040 boot table because the core had no
  0200-7FFF paging and always showed the low 32 KB of the system ROM; it ran the low-half boot
  entry at 0x59C7 and reached 0x2168.
- The 7041 code at 0xF2D8 sent `07 04 F6`, then 1270 bytes from 0xF722 (`MOVD %>F722,R17` at
  0xF2EB). Offset 0x280 of the transfer is therefore 7041 glyph `@` at 0xF9A2
  (`00 00 1E 20 2E 2A 2E 12 0C 00`), while the ROM's table at 0x21AB is glyph `A` at 0xF9AC
  (`00 00 22 22 22 3E 22 22 1C 00`). The comparison failed every time.
- The compare loop is at 0x2177-0x217F (`LDA @>C37F(B)` against `@>21AA(B)`, B = 0x0A down
  to 1), confirming the transfer at 0xC100 and the compare at 0xC380-0xC389.

## Step 3: rebuild the TMS7042 and add the 7040 paging

Ported MiSTer EXL100_MiSTer's `tools/hacer_7042.py` and `docs/EXELTEL.md` patches into
`src/cores/exl100/tms7042.{h,cpp}`: un-swap the known dump (or accept a good TMS7041),
command 01 without a parameter, command 0B sending the font from F72C, the three Exeltel
glyphs, the extended order table and handlers 07/0C-17 in the EXL 100 logo space, and the
Spanish glyphs/CTL table. The built image's SHA-1 is
`1f8378ffd758bf8340e17066938e0ff51a350ccd` (CRC32 36b83bf1), the same as MiSTer's
`hacer_rom.py` output.

Ported MiSTer's 0200-7FFF paging (`rtl/exl100.v` lines 464-497): latches 1/2 set by reading
0138/0139 and cleared by writing them, bit 6 of 0140 enables them, B2 of the 7040 inverts the
page's bit 0. Pages 0-1 and 4-5 select the two 32 KiB halves of the 64 KiB system ROM (even
page = high half), page 6 the cartridge slot if fitted, pages 2-3/7 open bus (0xFF). Unmapped
Exeltel reads now return 0xFF like MiSTer's bus-empty value.

With those changes the 0x21AB comparison passed on both of its calls. The next crash was at
0x0CFA `RETS` returning to 0x0000: the routine at 0x0C40 uses `D7 00` (LVDP, read VRAM) at
0x0C51/0x0CCF before `STA @>0000(B)`; on our TMS7040 variant `D7` executed as `SWAP R0`, so
the loop zeroed internal RAM including the stack return address (0x5D/0x5E) and crashed into
the reset vector.

## Step 4: TMS7040 LVDP and TMS7042 timer divider

- Enabled the Exelvision LVDP opcode for `Tms7040` as well as `Tms7020Exl`, in the CPU and
  disassembler (MiSTer `rtl/exl100.v` wires `LVDP_EXL=1` for both main CPUs; the Exeltel system
  ROM uses `D7 00` at 0x0C51/0x0CCF).
- The system then reached its menu (blue screen with EXELTEL / Téléphone / ... / Exelquad).
- Keyboard input did not work: the I/O CPU's IR receiver started a frame but its timer 1
  timeouts ran twice as fast as the 7041's. The machine passed the TMS7040's divider 4 to the
  sub CPU as well; the 70x2 timer model (MiSTer `rtl/tms7000.v`: `t1_div == 7`, one tick per
  8 state cycles) needs divider 2. With `sub_` at divider 2 the 7041 decode returned key
  `0x82` for Key Down, the main ROM sent command 01 back and menu navigation worked (Down x5
  + Enter opens Terminal's submenu; Down x6 + Enter opens Exelquad's message).

## Step 5: Exelmemoire / Spanish / speech checks

- French Exeltel: the main menu is reached without the Exelmemoire. Exelquad and Pages/Support
  display "Il n'y a pas d'EXELMEMOIRE connectée à l'ordinateur. appuyez sur ↵" and stop.
- Spanish Amper: per MiSTer `docs/EXELTEL.md` ("El Amper exige la Exelmemoire") its system ROM
  needs the Exelmemoire/CROS to reach its menu. No CROS ROM is local (and TOSEC's 64K
  Exelmemoire dump has its 4K halves swapped); not added or invented.
- Speech: the French boot and key clicks use command 09 with 24 LPC bytes and work through
  the existing TMS5220/TMS6100 path. The rebuilt 7042's 0D/17/07 handlers use MiSTer's ports
  0120-0123 speech-ROM player (`exl_vsm.v`); the core does not model those ports, so those
  commands are silent (and non-blocking: reading status 0122 returns 0). 0E maps to the old
  0A handler and 0C answers `0E 00` as in the MiSTer patch.

## Step 6: tests and write-up

Added a test that both the swapped dump and the good 7041 build the same TMS7042 image, a test
that the French system ROM reaches its menu and answers key input (Terminal submenu and
Exelquad's Exelmemoire prompt), a TMS7040 LVDP CPU/disassembler test, and updated the firmware
declarations and documentation (`exl100.md`, THIRD-PARTY-NOTICES, licence file).

## Final verification (2026-12-15)

- `ninja-wt.cmd exeltel vitrine_tests` (exit 0).
- `vitrine_tests.exe "[exl100]"` — 14 cases, 827,896 assertions, all passed (exit 0).
- `vitrine_tests.exe "[tms7000]"` — 8 cases, 92 assertions, all passed (exit 0).
- `vitrine_tests.exe "[allcores]"` — 1 case, 2209 assertions, all passed (exit 0).
- `ninja-wt.cmd exeltel vitrine_cli` (exit 0).
- `vitrine-cli run --core exl100 --sync model=Exeltel --frames 900 --firmware-dir
  tests/data/local/firmware --dump <scratch>/f.png` (exit 0). The final frame (`f_000900.png`)
  shows the French Exeltel menu: the `MODE LOCAL` bar, the `EXELTEL` banner and the boxed list
  `Téléphone` (highlighted), `Répondeur`, `Communication`, `Périphériques`, `Pages`, `Terminal`,
  `Exelquad` on the blue background with magenta/cyan borders.
