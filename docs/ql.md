# Sinclair QL core

Core id `ql`. This document records the machine as the core models it, where each fact came from, and what is
settled or open. Status first; the hardware reference follows.

## 1. Status

Built. Nine models (British, US, German, Spanish, Italian, Greek, French, Swedish, Finnish) and sixteen system ROMs start
and take typing. A tenth is CST's Thor 8 (§7).
Microdrives, ROM cartridges, expansion RAM, the Trump Card with its disks, both serial ports and the joysticks work;
41 titles have been run (§10). Memory timing is within 0.5% of the loops measured on a real QL (§4).

Left out or open:

- **Danish QL**: its ROM set has a third chip at $1C000 (`extra.rom`) that has never been dumped, and stops on a black
  screen without it. The whole image of it on Dilwyn Jones's pages holds the same two chips.
- **Gold Card**: see §7.
- **The network** (NET1, NET2): the line is always quiet, and what the machine sends goes nowhere.
- **60 Hz**: the line at which the picture starts, and so the size of the top border, is a guess (§3).
- Transmit control's direct output (bit 7 of $18002) isn't modelled; nor is the time a microdrive's motor takes to start.
- **BEEP's lengths** have been measured but not compared with a real QL's (§5).

## 2. The machine

| Part | On the board | In the core |
|---|---|---|
| CPU | MC68008 (48-pin), 7.5 MHz: the 15 MHz crystal halved by the ZX8301 | Moira, precise timing, with an eight-bit bus in the core's hooks (§4) |
| ZX8301 | "master chip": video, clocks, RAM arbitration and refresh, address decoding | `zx8301.*` |
| ZX8302 | "peripheral chip": interrupts, clock, microdrive data, serial and network transmit, the link to the 8049 | `zx8302.*` |
| 8049 | Intel MCS-48 at 11 MHz with its own 2K ROM and 128 bytes of RAM: keyboard, joysticks, sound, serial receive | `devices/cpu/mcs48`, running `ipc8049.ic24` |
| ROM | 48K at $00000, a 16K cartridge port at $0C000 | |
| RAM | 128K at $20000 | |
| Microdrives | two, on a daisy chain that can be extended | `devices/storage/microdrive` |

### Memory map

| Address | Contents |
|---|---|
| $00000-$0BFFF | system ROM, 48K |
| $0C000-$0FFFF | ROM cartridge, 16K |
| $10000-$17FFF | expansion cards (the Trump Card's ROM) |
| $18000-$1BFFF | on-board registers, partly decoded: A6 low the ZX8302 (which sees A5, A1 and A0), A6 high the ZX8301 |
| $1C000-$1FFFF | expansion cards' registers |
| $20000-$3FFFF | RAM: screen 0 at $20000, screen 1 at $28000, 32K each |
| $40000-$BFFFF | expansion RAM |
| $C0000-$DFFFF | expansion cards, 16K each |
| $E0000-$FFFFF | expansion ROM |

A18 and A19 are not decoded on the board: without an expansion card claiming the address (DSMCL), the first 256K repeats
(QL Technical Guide 11.2; the service manual 3.11 gives the later board's HAL, which does disable the board when either
line is high).

### Registers

| Address | Read | Write |
|---|---|---|
| $18000-$18003 | the clock, 32 bits, seconds since 1 January 1961 | $18000 clock reset, $18001 clock step, $18002 transmit control, $18003 IPC link |
| $18020 | status | microdrive control |
| $18021 | pending interrupts | acknowledge (bits 0-4) and masks (bits 5-7) |
| $18022 | microdrive track 1 | transmit data |
| $18023 | microdrive track 2 | |
| $18063 | | display control: bit 1 blank, bit 3 eight colours, bit 6 the 60 Hz picture (§3), bit 7 screen 1 |

- Transmit control: bits 0-2 the baud rate (19200 >> n, and 75 for n = 7), bits 3-4 the destination (SER1, SER2,
  microdrive, network), bit 7 direct output.
- Status: bit 0 network, 1 transmit buffer full, 2 receive buffer ready, 3 microdrive gap, 4 SER1 DTR, 5 SER2 CTS,
  6 IPC busy, 7 COMDATA. The two handshakes read 0 when the far end is ready: the ROM's transmit routine waits for that.
- Clock step: each of bits 1 to 4 that is written low steps one byte of the clock, bit 1 the lowest. QDOS sets the clock
  by a reset and then these steps.
- Microdrive control: bit 0 select data, 1 select clock, 2 write, 3 erase.
- Interrupts: bit 0 gap, 1 interface, 2 transmit, 3 frame, 4 external; masks 5 gap, 6 interface, 7 transmit.

## 3. Video

The ZX8301 reads four bytes in a slot of 12 CPU cycles, 32 slots a line, 256 lines. The pixel clock is 10 MHz, so 512
pixels take 51.2 us of the 64 us line: almost all a television shows, which is why the ROM offers TV windows (F2).

- Four colours: 512 x 256, one bit each of green (even byte) and red (odd byte); both lit is white.
- Eight colours: 256 x 256, GFGFGFGF in the even byte and RBRBRBRB in the odd one. F toggles flashing, which holds the
  colour of the pixel that started it for the flash's other half. It is off at the start of each line.
- 50 Hz: 480 CPU cycles a line, 312 lines, 50.08 Hz, 256 of them picture.
- 60 Hz: 262 lines, 59.64 Hz, 192 of them picture (QL Technical Guide 12.1: a 525-line television shows 192 lines, a
  monitor all 256 at 50 Hz). Bit 6 of $18063 picks it. That comes from the US ROM: JSU sets the bit as it starts, keeps
  it for F2 (a television) and clears it for F1 (a monitor), and JS never sets it. The chip is the same in every model, so the core obeys it in all of
  them. The first picture line, 44 lines after the frame interrupt, puts the picture in the middle and is a guess.

## 4. Processor timing

A 68008's instruction takes its 68000 time plus four clocks for every word moved, since each is two byte cycles
(MC68008 data sheet, instruction execution times). Moira calls `read16` in the middle of a word cycle; the core's hook
does the high byte, four clocks, then the low byte, so each byte lands on its own cycle and meets the ZX8301 there.

The 48-pin package joins IPL0 and IPL2, so only levels 2, 5 and 7 exist. The ZX8302 drives IPL1 (level 2) and the 8049
can drive both (Ctrl-Alt-7 and the rest).

### Contention

Measured on a real QL with a logic analyser and published in the text of sQLux's documentation and pull requests 101,
114, 155, 156 and 158 (the facts only; sQLux's source, whose licence isn't clear, was not read):

- a line is 40 slots of 12 cycles. The ZX8301 holds 32 on the 256 visible lines and 8 (refresh) on the others. The first
  visible line is the 32nd after the frame interrupt;
- in a held slot the CPU's access to on-board RAM can only begin at the slot's start; in a free one, anywhere;
- a write to RAM or to $18000-$1BFFF always takes at least one wait state;
- reads of $18000-$1BFFF wait as RAM reads do;
- ROM and expansion RAM are never held up;
- an interrupt acknowledge is a VPA cycle and ends with the E clock: 9 to 18 cycles. The frame interrupt falls 8 cycles
  after an edge of E, in every frame;
- P2.6 of the 8049 reads 1.

Loops of 64 passes timed on a real QL over 500 frames with interrupts off (sQLux's documentation) are what the model is
checked against, in `src/cores/ql/tests`.

## 5. The 8049

It runs its own ROM at 733,333 machine cycles a second (11 MHz / 15).

| Port | Use |
|---|---|
| P1 | selects the keyboard's columns, active high |
| BUS | reads the keyboard's rows; a write (WR) is COMCTL, the link's clock |
| P2.0 | SER2's received data (/INT falls with either port's) |
| P2.1 | the loudspeaker |
| P2.2, P2.3 | IPL0/2 and IPL1 |
| P2.4, P2.5 | SER1 CTS, SER2 DTR; low is ready |
| P2.7 | COMDATA |
| T1 | four times the baud rate, from the ZX8302 |

Joysticks are wired across the keyboard: CTL1 presses the cursor keys and SPACE, CTL2 presses F1-F5 (QL User Guide,
Concepts, "joystick"). Up is F4, down F2, left F1, right F3, fire F5.

### Sound

Nothing generates the tones but the 8049's program toggling P2.1. For `BEEP 13888,p` the core gives:

| Pitch | Frequency | Length |
|---|---|---|
| 0 | 1100 Hz | 0.92 s |
| 20 | 378 Hz | 0.70 s |
| 100 | 104 Hz | 0.65 s |

The length depends on the pitch because the program counts it down once for each half-wave. No recording of a real QL was
at hand to compare these with.

### Serial ports

- SER1's setting offers a printer (9600 baud) or a lead to SER2, which joins the machine to itself.
- Sending is the ZX8302's; receiving is the 8049's program sampling the line.
- When it starts, the ROM's write to $18020 also fills the transmit register, so one byte of 0 goes out of SER1 at 19200
  baud. A 9600-baud printer takes it for a stray character. That is the machine's behaviour and it has been kept.

## 6. Microdrives

One drive is selected at a time by clocking a bit through the daisy chain. Data is on two tracks at 100 kHz each: a pair
of bytes takes 80 us and a full turn of the tape about 8 seconds. The model is MAME's (`imagedev/microdrv.cpp`,
`sinclair/zx8302.cpp`, BSD-3-Clause).

| Format | Size | Layout |
|---|---|---|
| QLAY `.mdv` | 174,930 | 255 sectors of 686 bytes, preambles included, in tape order |
| MDI | 136,170 | 255 sectors of 534 bytes, without preambles |
| Mdump 1 and 2 | varies | a 46-byte header, then sectors of 528 or 530 bytes, sector 0 first and then downwards |

Checksums are $0F0F plus the sum of the bytes, low byte first.

- **Length.** The tape is as long as the sectors in the image, since the ROM gives up with "bad or changed medium" after
  half a second of nothing. A blank image is the longest tape, 255 sectors.
- **Old checksums.** Programs on PCs that made or renamed images often left the sums of the previous contents. The ROM
  refuses those sectors, so they are put right when the image is loaded, but only where the old sum is one of the known
  leftovers. Any other bad checksum stays bad.
- **Blank cartridges** are 174,930 zero bytes, formatted with `FORMAT mdv1_name`; 241 sectors come out good.
- **Write-back** is always QLAY.

## 7. Expansion

- Expansion RAM at $40000: 128K, 256K or 512K. It turns the board off for every address above, so the board's repeats are
  gone too. With 128K they would show the on-board RAM again at $60000, and the ROM would count it as more memory and
  then fail its test.
- Miracle Systems Trump Card: a WD1772 at $1C000 (8 MHz), drive control at $1E000, a 32K ROM at $10000 that also appears
  at $C0000 from a read of $0C000-$0FFFF until one of $10000-$17FFF, and up to 768K of RAM (MAME
  `bus/ql/trumpcard.cpp`, BSD-3-Clause; the card's PALs have not been dumped). MAME hides all the RAM from $C0000 while
  the ROM is there. The core hides only the ROM's own 32K: with 768K fitted, QDOS keeps its stack at the top of memory
  while it looks for ROMs, so a card that hid it could not start.
- Miracle Systems Gold Card: **left out**. It replaces the processor with a 68000 at 16 MHz behind its own gate array,
  which isn't documented well enough to model; MAME has only its ROM.

### The CST Thor 8

CST built the Thor on QL boards: it takes out the card that a user would add and puts its own there. Everything below comes
from the circuit diagrams and the text of *Thor Technical Guide* and from what ROM 4.21 does.

| Address | Part |
|---|---|
| $40000-$BFFFF | 512K of RAM |
| $C0000-$DFFFF | sockets for the user's EPROMs (empty) |
| $E0000-$E7FFF | CST's ROM: drivers, the tool kit, and the system's extensions (ARGOS) |
| $FFF00, $FFF08 | SCSI: the data, with its acknowledgement; the status when read (bit 7 no REQ, bit 1 no C/D, bit 0 no I/O) and a pulse on SEL when written |
| $FFF10-$FFF13 | WD1772 at 8 MHz: command, **sector**, **track**, data. Its two address lines are crossed, as the ROM shows |
| $FFF40-$FFF4F | 6821: port A, its control, port B, its control. With A5 up the same registers also pulse the printer's strobe |
| $FFF50, $FFF58 | 6850: the keyboard |
| $FFF80, $FFFC0 | MC146818's successor's data and address: clock and memory with a battery |

- **6821.** Port A: bit 0 the disk's side, bits 1 and 2 the drives (either runs both motors), 3 to 5 the mouse's buttons, 6 and 7
  its directions; CA1 and CA2 its steps. Port B: the printer's data inverted, CB1 its acknowledgement. CB2 low is double density.
- **Keyboard.** A PC AT's, on a serial chip whose clock is the keyboard's own line. The ROM sends to it by setting the
  chip's break and framing by hand. The keyboard leaves a millisecond between bytes: with less, the ROM loses some.
- **Interrupts.** The 6850, the 6821 and SCSI's REQ share the expansion port's line, so the ZX8302 sees them as external.
- **SCSI.** The ROM knows one drive, the Rodime RO652 of 20 MB (41,820 blocks), and uses the first 32,767. It formats only when the
  name begins with a star: `FORMAT "win1_*name"`.
- **Clock memory.** The MC146818 successor keeps 50 battery-backed RAM bytes. Vitrine saves that memory between sessions,
  while the clock itself starts at its fixed Thor start for deterministic movies.
- **Read back.** Floppy disks formatted, written and read; the hard disk formatted and listed; *The Pawn* starts by itself.

## 8. Firmware

SHA-1s are those of the local dumps, which match MAME's `sinclair/ql.cpp`.

| ROM | Files | SHA-1 |
|---|---|---|
| 8049 | `ipc8049.ic24` | `fcb1c97ee7c66e5b6d8fbb57c06fd2f6509f2e1b` |
| JS | `ql.js 0000.ic33`, `ql.js 8000.ic34` | `59fd4372771a630967ee102760f4652904d7d5fa`, `b8c9203026a7de6a44bd0942ec9343e8b222cb41` |
| JM | `ql.jm 0000.ic33`, `ql.jm 8000.ic34` | `7929e716dfe88318bbe99e34f47d039957fe3cc0`, `1e7c47a59fc40bd96dfefc2f4d86827c15f0199e` |
| AH | `ah.ic33.1`, `ah.ic33.2`, `ah.ic34` | `142d6f01a9621aff5e0ad678bd3cbf5cde0db801`, `ff6f597b30ea03ce480a3d6728fd1d858da34d6a`, `bdd10d111e7ba488551a27c8d3b2743917ff1307` |
| TB | `tb.ic33`, `tb.ic34` | `7df8028e6671afc4ebd5f65bf6c2d6019181f239`, `9d6bc0b794541a4cec2203256ae92c7e68d1011d` |
| Minerva 1.89 | `minerva.rom` | `84a99c4df13b97f90baf1ec8cb6c2e52e3e1bb4d` |
| US, JSU | `jsu.ic33`, `jsu.ic34` | `c06f92eabaf3e6dd298c51cb7f7535d8ef0ef9c5`, `9fbc3e42ec463fa42f9c535d63780ff53a9313ec` |
| German, MF | `mf.ic33`, `mf.ic34` | `d3bcd0614cf9b52e9d7fc2832e11463e5030476b`, `c3603768c08535c25f077eed02fb80128aff13d9` |
| German, MGG | `mgg.ic33`, `mgg.ic34` | `cd02a3cd79af90d48b65077d0571efc2f12f146e`, `ffc0be9649f26019d7be82925c18dc699259877f` |
| Spanish, MGE | `mge.ic33`, `mge.ic34` | `bf5af7e53a472d4e9871f182210787d601db0634`, `bd2868656008de85d7c191598588017ae8aa3339` |
| Italian, MGI | `mge.ic33`, `mgi.ic34` | as MGE, `162b1052737500f3c13497cdf0f813ba006bdae9` |
| Greek, EFP | `efp.ic33`, `efp.ic34` | `43c1e0215cf540cbbda240b1048910ff55681059`, `f9dc571d2d4f68520b306ecc7516acaeea69ec0d` |
| French, MGF | `MGF_rom` | `a87123c84377af1dd7361ad97dd4fba127892e98` |
| Swedish, MGS 2.00 (the default), 1.15, 1.13 | `MGS200_ROM`, `MGS115_ROM`, `MGS113_ROM` | `4c3dba54b85e86ee2da1666c92d2e8d34ddadfdc`, `3e32a6b53c4b5459914749658cd9e10fb717ccfa`, `633feb30c81c1ee9446c0bf8a3c7b1c6ed8129d4` |
| Finnish, MGY | `MGY.ROM` | `78720ccd365a258698f287075d7038e66c1f6c53` |
| Danish, MGD (not offered) | `mgd.ic33`, `mgd.ic34` | `dc57939ffb8741e17967a1d2479c339750ec7ff6`, `0ff3046b5276da6639d3fe79b22ae25cc265d540` |

The version MT.INF returns: JS 1.10, JM 1.03, AH 1.02, TB 1.03, Minerva 1.89, JSU 1U10, MF 1.14, MGG 1G13,
MGE 1E13, EFP 1.13.

The French, Swedish and Finnish ones are whole images of 48K from
Dilwyn Jones's QL pages. Their keys' letters in the core are what the key
tables in these ROMs (from $B555) give; no photograph of the keyboards was found.

The Thor's ROMs are 4.10 (`ceac6e3de5e83236b7f218ffabbb8ca1cdebc87a`), 4.21 (`c486dc980c9f95d834b765afb11363cd42833d0e`)
and 4.22 (`3d7b047d45b572cf9784546d2e763919607a4a2d`), the default. The Thor also needs the QL's JS ROM and its 8049.

The Trump Card's ROMs are 1.25, 1.27, 1.28 and 1.31; 1.31 is the default. 1.21A is not offered: the one dump, which MAME
lists too, begins $37FB where QDOS looks for $4AFB, so the card's half of it never starts.

## 9. Sources

- *QL Technical Guide*, Tebby and Karlin (Sinclair, 1984) and the *QL Service Manual* (Sinclair, 1985).
- *QL User Guide*, Concepts.
- *Thor Technical Guide*, CST (1991 edition, with the diagrams of 1987), and the ROMs, both from Dilwyn Jones's QL pages.
- MAME `sinclair/ql.cpp`, `zx8301.cpp`, `zx8302.cpp`, `imagedev/microdrv.cpp`, `bus/ql/*` (BSD-3-Clause; Curt Coder,
  Phill Harvey-Smith, Sylvain Glaize). Code derived from it names its file.
- *Microdrive image formats* (`docs/Microdrives.pdf` in the QL Homepage collection).
- Q-emuLator, uQLx, sQLux and SMSQmulator were not read: their licences don't allow it, or don't say.

## 10. Software

Run on the release build and looked at. "Play" means its game is running, past any title screen.

| Title | Medium | Result |
|---|---|---|
| Assault and Battery, Bugs & Bombs, Chess, Froggy, Gunner, M-Cosmic, M-Cruncher, M-Treasure, Pac-Man, Paladin, Q Ball, Space Invaders, Space Pods, SpeedFreaks, Spook, Starport 2001, The Games Cartridge, 3D OXO, Wipeout | microdrive | play |
| Pudge | microdrive | its demonstration game |
| QL Metropolis | microdrive | its menu |
| QL Cavern | microdrive with a Toolkit II cartridge | its menu; it calls ALCHP, which Toolkit II adds |
| The Pawn | three microdrives | play, after changing cartridges; it resets the machine without its key cartridge in drive 2 |
| The Pawn | disk | play |
| Attack of the Things, QGames, Space Raid, Starburst, Zapman, Josiah Oobadiah | microdrive | title, instructions or menu; not taken further |
| Pitman, QStar 1, P.I. Cole: The Invisible Case | disk | title or language menu; not taken further |
| Psion Quill, Abacus, Archive, Easel | microdrive and disk | working screen |
| QL Expert, SPEM demo | microdrive | run |
| Simulator (Liberation Software) | disk | asks for the time, then stopped on the test's stray keys; not taken further |
| Toolkit II 2.10 | ROM cartridge | installs |
| QBert 2 | microdrive | asks "DEVICE?" (answer `mdv1_`), loads and asks for the game's speed; not taken further |

Cartridges without a `boot` file start with `LRUN mdv1_name_boot`; `DIR mdv1_` gives the name.

## 11. Decisions

- The models are the national machines. The British ROM versions and Minerva are a setting, since any QL could be given
  them.
- 50 or 60 Hz follows the register, not the model.
- The Trump Card's ROM hides only its own 32K of RAM (§7).
- Known leftover checksums are repaired on loading; the user's cartridge would otherwise not load on any QL.
- Sound, keyboard and serial input are whatever the 8049's own ROM does.

## Open items

In the issue tracker, under [`core: ql`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+ql%22).
