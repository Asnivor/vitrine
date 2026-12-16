# The Atari 8-bit core (`atari800`)

## 1. Status

Built (2026-12-11, overnight). Every model of the range boots its own OS to BASIC (or the 1200XL's logo screen), and
AltirraOS (shipped) does on every model. Real software loads from every medium: ATR, XFD and DCM disks through an
emulated 810 or 1050 on the SIO bus, copy-protected ATX disks (Choplifter, Bruce Lee, Archon), XEX programs through
Vitrine's boot loader, cartridges (CAR files and raw images; Pac-Man, Joust, Star Raiders II, Bounty Bob), and CAS
tapes on the 410 program recorder.

| Area | State |
|---|---|
| Models | 400, 800, 1200XL, 600XL, 800XL, 65XE, 130XE, 800XE, XE Game System; NTSC and PAL; CTIA or GTIA on the 400/800 |
| CPU | the shared cycle-stepped 6502 (`devices/cpu/m6502`); ANTIC's DMA halts it cycle by cycle, WSYNC holds RDY |
| ANTIC | new shared device: display lists, all modes, fine scrolling, DMA cycle map, NMIs (§5) |
| GTIA | new shared device: priorities, players and missiles, collisions, GTIA modes 9-11 (§5) |
| POKEY | new shared device: audio with the measured mixing curve, timers, RANDOM, serial port, keyboard, pots (§5) |
| PIA | the shared MC6821, extended with CA1/CB1 interrupts and CA2 |
| Memory | 8-52K (400/800), 16/64K (600XL), 64K, 130XE's 128K with separate ANTIC access, 320K RAMBO, 576K COMPY, 1088K RAMBO |
| Disks | ATR, XFD, DCM, ATX; 810 or 1050 timing; D1-D4; written back as ATR |
| Tapes | CAS (data and FSK chunks) and WAV (demodulated); motor from the PIA; OS output captured as CAS on SAVE |
| Cartridges | 60-odd CAR types (atari800's numbering): standard, XEGS/switchable XEGS, MegaCart, Williams, Express, Diamond, SpartaDOS X, OSS, Atarimax, Bounty Bob, SIC!, Turbosoft, Blizzard, Phoenix... |
| Programs | XEX/COM/EXE/OBX through Vitrine's own boot loader on a made disk |
| Debug | MemoryDomains (Main RAM, Extended RAM, System Bus, OS ROM, BASIC ROM), Debuggable, Disassembler, Tracer, ExecHooks |

## 2. The machines

| Model | Year | RAM | OS | BASIC | Notes |
|---|---|---|---|---|---|
| 400 | 1979 | 8-16K (48K expanded) | OS-A, OS-B | cartridge (rev. A) | membrane keyboard, one cartridge slot, four joystick ports |
| 800 | 1979 | 8-48K | OS-A, OS-B | cartridge | two cartridge slots (left, right), four joystick ports |
| 1200XL | 1983 | 64K | rev. 10, 11 | none | F1-F4, HELP, two LEDs on PORTB |
| 600XL | 1983 | 16K (64K with the 1064) | XL rev. 1 | built in (rev. B) | PBI |
| 800XL | 1983 | 64K | XL rev. 2 | built in (rev. B) | the most compatible machine; the default |
| 65XE | 1985 | 64K | XL rev. 3 | built in (rev. C) | |
| 130XE | 1985 | 128K | XL rev. 3 | built in (rev. C) | PORTB banking with separate CPU and ANTIC access |
| 800XE | 1987 | 64K | XL rev. 3 | built in (rev. C) | sold in Europe (PAL by default) |
| XE Game System | 1987 | 64K | rev. 4 | built in (rev. C) | Missile Command built in (PORTB bit 6), detachable keyboard (TRIG2) |

The 5200 SuperSystem (a console cousin with a different memory map and controllers) is not part of this core; see
§10.

## 3. References and their licences

- **Altirra** by Avery Lee (www.virtualdub.org/altirra.html), 4.40 source: GPL-2.0-or-later (every source file says
  "either version 2 of the License, or (at your option) any later version"). Ported: ANTIC's sequencing and DMA map,
  GTIA's priority equations, register timing and modes, POKEY's polynomial counters and mixing curve, the palette
  generator, the disk drives' timings, the DCM decoder and ATX layout (`THIRD-PARTY-NOTICES.md`).
- **The Altirra Hardware Reference Manual** (2026-01-02 edition): the chapters on the system, ANTIC, GTIA, POKEY, the
  PIA, SIO and the disk drives. The best documentation there is; the source of most of the device code's behaviour.
- **atari800** (github.com/atari800/atari800): GPL-2.0-or-later. Ported: the cartridge banking schemes and the CAR
  type numbers (`src/cartridge.c`).
- **MAME**'s a400/a800/xegs drivers: read for the ROM sets' layout only (their SHA-1s), nothing ported.
- **AltirraOS and Altirra BASIC**: the GNU all-permissive licence; shipped as firmware (`firmware/atari800/README.md`).

## 4. Design

### The board (machine.h)

One machine cycle at a time (1.7897725 MHz NTSC, 1.7734475 MHz PAL; 114 cycles a line):

1. ANTIC's `step()`: its DMA for the cycle (through the machine's own view of memory, which differs from the CPU's on
   the 130XE), the display list, the NMIs. A DMA cycle halts the CPU (HALT): the CPU doesn't run that cycle.
2. The NMI line (pulsed for a CPU cycle) and WSYNC's RDY; the IRQ line (POKEY's and the PIA's).
3. The CPU's cycle (`devices::M6502`); its writes to GTIA queue at their colour clock (ANTIC's beam).
4. POKEY's cycle; a byte it has finished sending goes to the SIO bus with the command line (the PIA's CB2).
5. The SIO bus (the drives' answers as bits on SIO DATA IN) and the tape (the 410's demodulated data) feed POKEY's
   serial input.
6. ANTIC's beam moves; a new line finishes GTIA's last.

A frame ends as the beam reaches line 248 (the start of vertical blank), so input set for a frame is what the OS's
VBI reads at once.

Memory is a 256-entry page map for the CPU and another for ANTIC: RAM, ROM (writes ignored: the XL/XE's MMU can't
write through), I/O ($D000-$D7FF), open bus (the last data bus value), and Bounty Bob's bank-switching pages. The
XL/XE map follows PORTB (bit 0 the OS ROM, bit 1 BASIC, bit 7 the self-test, bits 2-6 extended memory, bit 6 the
XEGS's game); the cartridge's RD4/RD5 take $8000-$BFFF over; TRIG3 senses RD5 and the XEGS's TRIG2 its keyboard.

The PIA's register selects are crossed on the Atari (A0 to RS1): $D300 PORTA, $D301 PORTB, $D302 PACTL, $D303 PBCTL.

### Tape recording

The 410/1010's motor gates capture. Record Tape starts a fixed 64 KB recording; bytes written to POKEY SEROUT are
grouped into CAS data records when the write gap exceeds 50 ms, and POKEY's linked AUDF3/AUDF4 timer supplies the baud
chunk (channels 3 and 4 joined on the 1.79 MHz clock: 600 baud for the OS's &05CC). The first record's gap is the
time from Record Tape to its first byte, at most 20 s (the OS's own leader). Stop Tape ends it. The tape slot
writes the recording back as CAS, and a blank tape provides only a FUJI chunk. With **Boot media when inserted**
on, putting a tape in reboots to boot it, so turn it off to CSAVE to a blank tape or CLOAD a BASIC one.

### Booting media

Vitrine starts the machine first and media goes in afterwards. With "Boot media when inserted" (on by default), a
disk put in drive 1, a tape, a cartridge or a program restarts the machine with it, as switching off and on would:
BASIC's automatic setting holds OPTION through the XL/XE's start (BASIC off) when booting. A tape boots as one does
by hand: PLAY down, START held from power on, and a key pressed once a second for the OS's beep until the motor
starts (the XL OS looks at START only after its memory test, well over a second in). An empty drive is switched off (it doesn't answer, so the OS goes
on to BASIC rather than "BOOT ERROR").

Programs (XEX) boot from a disk made for them: Vitrine's own three-sector loader (assembled from the source in
`program.cpp`) reads the file from sector 4 through the OS's DSKINV, calls INITAD after each segment that sets it and
jumps through RUNAD. They load at the drive's speed.

### The disk drives (sio.h)

The 810 and 1050 at their protocol: command frames while the command line is down; ACK; the controller's delay,
the motor's spin-up, stepping and head settling; the sector's turn under the head (each sector's place on the track
from its interleave, or an ATX image's recorded position); the read; then Complete (or Error) and the data frame,
each byte at the drive's own bit and byte rate (the 810's 26 cycles a bit at 500 kHz, the 1050's 51 at 1 MHz; the
HRM's Table 50). Status, read, write (with or without verify), format and the 1050's enhanced format. An ATX disk's
duplicate sectors (the next one round is read), missing sectors (record not found after two revolutions), CRC errors
and weak bits (random from a seeded generator in the state) are reproduced.

## 5. The shared devices

See their READMEs: `src/devices/video/antic`, `src/devices/video/gtia`, `src/devices/sound/pokey`,
`src/devices/io/mc6821`.

## 6. Controls

- **Keyboard:** every key by its legend (`keyboard.h`): "Key A"... "Key Return", "Key Esc", "Key Tab", "Key Delete"
  (Back S), "Key Break", "Key Caps", "Key Atari" (the 400/800's Atari key, the XL/XE's inverse key), "Key Help"
  (XL/XE), "Key F1"-"Key F4" (1200XL), "Key Shift", "Key Control". The on-screen keyboard draws the layout with each
  key's shifted legend and the control arrows.
- **Console:** "Start", "Select", "Option", "Reset" (the XL/XE's reset line; the 400/800's RNMI), "Power".
- **Joysticks:** "P1 Up"... "P1 Button", for ports 1-4 on the 400/800 and 1-2 on the XL/XE; paddles instead
  (port setting): "P1 Paddle A"/"P1 Paddle B" axes (0-228) with their buttons.
- **Disks and tapes:** "Next Disk", "Previous Disk"; the tape keys ("Play Tape", "Stop Tape", "RTZ Tape"...).

Default bindings put the keys where they sit on a UK PC keyboard; the console keys on the editing block (Page Up
START, Home SELECT, Insert OPTION, Page Down RESET), Break on End, Help on Delete.

## 7. Settings

Sync: model, video standard (Auto: PAL for the 800XE), OS (Auto, each Atari revision, AltirraOS), BASIC (Auto, On,
Off), BASIC ROM, memory, video chip (400/800), drives (0-4), drive model (810, 1050), each port (joystick, paddles,
nothing), boot media when inserted, the XEGS keyboard.

Cosmetic: colours (NTSC, NTSC contemporary, NTSC 400/800, PAL: Altirra's measured defaults), POKEY's output curve,
and "TV or monitor": Clean (the palette's colours, the default), Monitor (luma and chroma apart, as the 800's and the
XL's monitor socket gives them) or TV (composite, through the RF modulator). Both go through the shared TV decoder
(`devices/video/tv_decoder`, the C64's): on NTSC the colour clock is the subcarrier, so high-resolution detail shows
the artifact colours games were drawn for (Choplifter's, Drol's); on PAL they mostly cancel, as on a real PAL set.

## 8. Firmware

Local only (tests/data/local/firmware/atari800, made by `tools/atari800/scripts/make_firmware.py` from MAME's
a400/a800/a400pal/a1200xl/a600xl/a800xl/a800xe/a130xe/xegs/a5200/atari810/atari1050 sets (archive.org's "MAME 0.280
ROMs (split)") and TOSEC's "Operating Systems" and "BASIC Revision" dumps; each image checked against Altirra's CRC
table):

| Id | ROM | SHA-1 |
|---|---|---|
| `atari800.os_a_ntsc` | OS-A NTSC (CO12399B + CO12499A + CO14599A) | `f821911f16ed613d72d4b255b3e68ab2d07041ac` |
| `atari800.os_a_pal` | OS-A PAL (CO12399B + CO15199 + CO15299) | `6dd53356159a129ed12367beb3b24a771d41adb0` |
| `atari800.os_b_ntsc` | OS-B NTSC (CO12399B + CO12499B + CO14599B) | `db1031585968cfc6ec2ecda5c9a5a52f61444a3b` |
| `atari800.os_xl_r1` | XL OS rev. 1 (600XL) | `881d030656b40bbe48f15a696b28f22c0b752ab0` |
| `atari800.os_xl_r2` | XL OS rev. 2 (800XL) | `ae4f523ba08b6fd59f3cae515a2b2410bbd98f55` |
| `atari800.os_xl_r3` | XL/XE OS rev. 3 | `f03b9b93000ee84abb9cf8d6367241006f172182` |
| `atari800.os_xl_r4` | XL/XE OS rev. 4 (XEGS) | `decde89fbae90adb591ad2fc553d35f49030c129` |
| `atari800.os_1200xl_r10` | 1200XL OS rev. 10 | `83c9afee8828a4026c55f10f920c42f76ad9ff65` |
| `atari800.os_1200xl_r11` | 1200XL OS rev. 11 | `5833e3a51d3a966a42baea37c40c01186e8a89cc` |
| `atari800.basic_a`/`_b`/`_c` | Atari BASIC rev. A, B, C | `70cdf574...`, `7ad88dd9...`, `3693c9cb...` |
| `atari800.xegs_game` | XEGS Missile Command | `a107db7f16a1129cf9d933c9cf4f013b068c9e82` |

Shipped: AltirraOS 3.44 (400/800 and XL/XE) and Altirra BASIC 1.59 (`firmware/atari800/`).

## 9. Tests

`src/cores/atari800/tests/atari800_tests.cpp` (`[atari800]`), and the devices' own (`[antic]`, `[gtia]`, `[pokey]`,
`[mc6821]`):

- every model boots to READY (local: Atari's ROMs), and AltirraOS with Altirra BASIC (shipped);
- the frame rates and the picture's size; determinism (save at N/2, replay, compare) on three models;
- the trace, registers and exec hook, and that tracing changes nothing;
- BASIC `CSAVE`/`SAVE "C:"` recordings round-trip as CAS, and a halfway savestate preserves the recording;
- local media: Jumpman (ATR), Bruce Lee (ATX), Boulder Dash (XEX), Pac-Man (cartridge); a made-up XEX through the
  loader (shipped).

Test media (local only, tests/data/local/atari800): TOSEC's Atari 8-bit rompack on archive.org
("tosec-atari-8-bit-rompack-clone-zone.org"), single files fetched from its zip listing; Altirra's Acid800 1.2
(`acid800.atr`, from www.virtualdub.org).

### Acid800

Altirra's Acid800 1.2, each standalone test run as an XEX on the 800XL (XL OS rev. 2) for 900 frames and its screen
read back (the scratch script `acid.ps1`): **45 pass, 12 fail, 1 skipped** of the 58 hardware tests (2026-12-12;
37/20 before this round of timing work). Four passes print their result wrapped across lines (async receive, serial
output complete, timer granularity, special-mode collisions); the five `mod_*` display modules are demonstrations,
not tests.

Passing: every CPU test (the 65C816 one skipped: no 65C816), ANTIC address wrap and mirroring, character control,
defaults, display list wrap, NMIST, P/M DMA, VCOUNT, VSCROL with DLIs, vertical scrolling, WSYNC (INC WSYNC too),
GTIA mirroring, collisions, CONSOL, defaults, P/M overlap, resizing and retriggering, VDELAY, the XL's MMU banking,
both PIA tests, and POKEY's mirroring, defaults, init timing, IRQ timing, noise, serial clocks and direct serial,
SKSTAT, timer IRQs, timer timing (STIMER's pre-emption, linked timers' borrow, two-tone), two-tone and async receive.

Failing, and why:
- ANTIC: abnormal playfield DMA (DMACTL changed mid-line: playfield start and stop timing, the HSCROL bug, virtual
  DMA, line buffering, the DMA pattern), the hi-res mode's collision bug, blocked NMIs, and DLI timing's last case
  (a DLI that arrives during a WSYNC hold is taken an instruction late).
- GTIA: phantom P/M DMA (the bytes left on the bus by ANTIC's missed fetches), pseudo mode E.
- POKEY: serial output timing (when SEROUT reaches the shift register).

## 10. Open items

- The 5200 SuperSystem: deferred (open question in `docs/open-questions.md`).
- Acid800's remaining failures (above): ANTIC's abnormal DMA, the hi-res collision bug, phantom P/M DMA, pseudo
  mode E, POKEY's serial output timing, DLI timing's last case.
- POKEY: the keyboard's phantom keys.
- FSK turbo chunks (pwm*).
- The 850 interface, printers.
