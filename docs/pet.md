<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Commodore PET / CBM

## Status

The PET 2001, 2001N, CBM 3032, 4032, 8032, 8096 and 8296 boot to BASIC and accept keyboard input, and the SuperPET to
Waterloo's menu. The core runs the 6502, two PIAs and VIA at 1 MHz, drives a 40- or 80-column display, and synthesizes VIA CB2 audio.
It plays cassette signals through the PET ROM, records BASIC `SAVE` output to TAP, loads PRGs directly, and reads Commodore DOS program files
from a dual disk drive on the IEEE-488 bus: a 4040, 8050 or 8250 that runs its own ROMs, or a quick one that doesn't.
Both write, and the changed disk goes into savestates and the host's write-back.

## Models

| Model | BASIC | Default RAM | Video default | Keyboard |
|---|---|---:|---|---|
| PET 2001 | 1 | 8 KiB | 40 columns, discrete, 60 Hz | Chiclet graphics |
| PET 2001N | 2 | 32 KiB | 40 columns, discrete, 60 Hz | Graphics or business |
| CBM 3032 | 2 | 32 KiB | 40 columns, discrete, 50 Hz | Graphics or business |
| CBM 4032 | 4 | 32 KiB | 40 columns, CRTC, 50 Hz | Graphics or business |
| CBM 8032 | 4 | 32 KiB | 80 columns, CRTC, 50 Hz | Business |
| CBM 8096 | 4 | 96 KiB | 80 columns, CRTC, 50 Hz | Business |
| CBM 8296 | 4 | 128 KiB | 80 columns, CRTC, 50 Hz | Business |
| SuperPET | 4, and Waterloo's | 96 KiB | 80 columns, CRTC, 50 Hz | Business |

The early boards offer 4, 8, 16 or 32 KiB of main RAM. Both refresh standards are available for each model.
The software-visible 8096 register at $FFF0 maps two 16 KiB windows into four expansion banks and controls
write protection and the screen and I/O windows.

### The CBM 8296

128 KiB in one board, with two logic arrays for its map: the 8096's register at $FFF0 works as there, the second 32 KiB lies under
the ROMs and the screen, and the user port's lines and jumpers choose what shows. Our map is written as rules drawn from the
community's dumps of the two arrays (`ue5.bin`, `ue6.bin`). The screen has 8 KiB. Its lines are 59 clocks and its frame 339 lines.

- Commodore's own "DIAGNOSTIC 8296 V2.0", on the 8296-D's system disk, passes every test, the IEEE-488 bus's among them.
- `roms` ExecuDesk fits the ROMs that Commodore sold as an office set: a menu, PaperClip 2.84 and The Oracle 3.03. Calc Result, the
  menu's third program, jumps to a ROM of its own at $9020 which nobody has dumped, and stops in the monitor.
- The 8296-D (a German keyboard, other editor ROMs) and the 8296-GD are not offered.

### The SuperPET

An 8032 with two more boards: a 6809 that takes turns with the 6502, 64 KiB of RAM seen 4 KiB at a time at $9000, 24 KiB of the
University of Waterloo's ROMs, a 6551 serial chip and the 6702, the key without which Waterloo's languages don't start
(`src/devices/io/mos6702`).

| Address | What |
|---|---|
| $9000-$9FFF | the window |
| $A000-$E7FF, $F000-$FFFF | the 6809's ROMs, while it runs |
| $EFE0 | the 6702 |
| $EFF0-$EFF3 | the 6551 (nothing is on its line) |
| $EFF8 | the system latch, written only while $EFFC's bit 7 is set: which processor runs, whether the window may be written, the user port's DIAG line |
| $EFFC | the window's bank, in bits 0 to 3 |

- Its two switches are the settings `processor` and `window_ram`; "Program" leaves both to the latch. The 6809 starts.
- The menu's names (`basic`, `apl`, `edit`...) load from drive 1 of unit 8, `disk/0.BASIC` from drive 0. A name that is typed out
  needs its capitals. All seven run: microBASIC, microAPL, microFORTRAN, microPascal, microCOBOL, the editor and the development
  system. They read their files in pieces, with the drive's status between them, so they need one of Commodore's drives: the quick
  one starts a file again at each piece.
- **Super-OS/9.** The Toronto PET Users Group's board goes between the 6809 and its socket. Bit 6 of $EFFC gives the 6809 64 KiB of
  RAM and nothing else, not even the latch; when it waits in SYNC the board clears the latch and pulls FIRQ, unless bit 5 says not
  to. Mike Naberezny's [page](https://mikenaberezny.com/hardware/superpet/super-os9-mmu/) has these two bits the other way about in
  its text; his netlist and OS-9's loader say 6 and 5. The board is always there, as in VICE: nothing notices it unless it is used.
  Type `disk/0.os9`, then the date as `85/12/25 12:00:00`. Super-OS/9 Level One 1.2 lists its disk and its 37 commands.

## Board

The 6502 sees screen RAM at $8000, BASIC at $B000 or $C000, the editor at $E000 and KERNAL at $F000. In the
I/O area, the PIAs respond at $E810 and $E820, the VIA at $E840, and the 6845 at $E880 on CRTC machines.
The board decodes these selects independently, including the register mirrors in $E800–$EFFF.

PIA 1 scans the keyboard, reads the first datasette on CA1, drives its motor from CB2, and sees the video pulse
on CB1. PIA 2 reads and writes IEEE-488 data and drives DAV and NDAC. VIA port B serves the other bus handshake
pins and video sense. VIA CA2 selects the character bank. The VIA's CB2, gated by PIA 1 PA7, feeds a stereo
band-limited synth at 48 kHz. It uses the shared VIA's shift register, including free-running mode selected by
`POKE 59467,16`.

The discrete video shifter shows 40 by 25 characters. On CRTC machines, register writes affect row and column
timing, display enable, screen address and vertical sync. The 80-column board fetches two adjacent cells per
CRTC clock. The keyboard interrupt follows the CRTC's vertical sync. The CRT display setting feeds the shared
monitor with the board's pixel and sync signals. The raster is white on the 2001 (its 9" tube's P4 phosphor) and green on the later models, with 4:3 display geometry and a border.

The nominal host refresh is 1 MHz divided by 64 × 260 or 64 × 312 on the early models, 50 × 333 at 60 Hz on
the CRTC models, 50 × 400 on the 50 Hz 4032, and 51 × 392 on the 50 Hz 8032/8096. These ratios refer to the
stock editors; CRTC writes change the signal inside those host frames.

## References and licences

- MAME `src/mame/commodore/pet.cpp` (BSD-3-Clause), for the memory decoding, PIA and VIA wiring, key matrices,
  discrete raster and CRTC fetches. The Vitrine implementation uses the board behaviour and mapping facts.
- VICE (GPL-2.0-or-later), local `src/tape/tap.c` and `src/datasette/datasette.c`, for TAP header clock and
  pulse conventions. The supplied VICE checkout lacks its PET and IEEE drive machine sources.
- The Commodore PET firmware, exercised directly. A BASIC 2 `SAVE` provided a reference for pulse timing.
  The firmware remains local.

## Firmware

User-supplied images live under `tests/data/local/firmware/pet/` for local testing. The firmware manager
resolves these declarations by SHA-1. The default 2001 requires BASIC 1, its editor, KERNAL and characters.
Other combinations resolve their own ROMs at creation.

| ID | Local file | SHA-1 |
|---|---|---|
| `pet.basic1` | `basic-1.901439-09-05-02-06.bin` | `3be9cd41b646fefa00d80f1c3433a06146e97c59` |
| `pet.basic2` | `basic-2.901465-01-02.bin` | `9322a9f0354b9049847d98d3a045fbec860a6264` |
| `pet.basic4` | `basic-4.901465-23-20-21.bin` | `d70bec479e1e3a0d0908a4897066e9959bbc11c8` |
| `pet.kernal1` | `kernal-1.901439-04-07.bin` | `32dc08828e88c74d6433156e64d402b564556308` |
| `pet.kernal2` | `kernal-2.901465-03.bin` | `38742bdf449f629bcba6276ef24d3daeb7da6e84` |
| `pet.kernal4` | `kernal-4.901465-22.bin` | `96a0fa56e0c937da92971d9c99d504e44e898806` |
| `pet.char1` | `characters-1.901447-08.bin` | `3e067cc621e4beafca2b90cb8f6dba975df2855b` |
| `pet.char2` | `characters-2.901447-10.bin` | `0157a2d55b7ac4eaeb38475889ebeea52e2593db` |
| `pet.char8296` | `characters.901640-01.bin` | `bf346f11595a3e65e55d6aeeaa2c0cec807b66c7` |
| `pet.edit1` | `edit-1-n.901439-03.bin` | `f02f5fb492ba93dbbd390f24c10f7a832dec432a` |
| `pet.edit2g` | `edit-2-n.901447-24.bin` | `5e5502ce32f5a7e387d65efe058916282041e54b` |
| `pet.edit2b` | `edit-2-b.901474-01.bin` | `174ace3a8c0348cd21d39cc864e2adc58b0101a9` |
| `pet.edit440g50` | `edit-4-40-n-50Hz.901498-01.bin` | `05af284c914d53a52987b5f602466de75765f650` |
| `pet.edit440g60` | `edit-4-40-n-60Hz.901499-01.bin` | `8cbf086c1ce4dfb2a2fe24c47476dfb878493dee` |
| `pet.edit440b50` | `edit-4-40-b-50Hz.ts.bin` | `9f91fbabfdd532d003d2508f399574ba8ec6ee5f` |
| `pet.edit440b60` | `edit-4-40-b-60Hz.ts.bin` | `f672bb7155c9a90f1d40ff442b8883b2620d0623` |
| `pet.edit480b50` | `edit-4-80-b-50Hz.901474-04.bin` | `66887061b6c4ebef7d6efb90af9afd5e2c3b08ba` |
| `pet.edit480b60` | `edit-4-80-b-60Hz.901474-03.bin` | `c605fa343fd77c73cbe1e0e9567e2f014f6e7e30` |
| `pet.edit8296` | `edit-8296.ue8` | `b715db83fd26458dfd254bef5c4aae636753f7f5` |
| `pet.edit8296ed` | `edit-8296-execudesk.ue8` | `7ea63a2d651f516e96b8725195c13542ea495ebd` |
| `pet.oracle` | `oracle-3.03.ue10` | `f876933087c9633b0fafff4d1dc198017f250267` |
| `pet.paperclip` | `paperclip-2.84.ue9` | `1c0f883cd3b8ded42ec00d83f7e7f0887f91fec0` |
| `pet.waterloo_a` | `superpet-901898-01.u17` | `0414b3ab847c8977eb05c2fcc72efcf2f9d92871` |
| `pet.waterloo_b` | `superpet-901898-02.u18` | `df154939b934d0aeeb376813ec1ba0d43c2a3378` |
| `pet.waterloo_c` | `superpet-901898-03.u19` | `6c5b0cce97068f8841112ba6d5cd8e568b562fa3` |
| `pet.waterloo_d` | `superpet-901898-04.u20` | `b42a2050a319a1ffca7868a8d8d635fadd37ec37` |
| `pet.waterloo_e` | `superpet-901897-01.u21` | `e8ce8347451a001214a5e71a13081b38b4be23bc` |
| `pet.waterloo_f` | `superpet-901898-05.u22` | `9b4a5134d20345171e7303445f87c4e0b9addc96` |
| `pet.edit4bnocrtc` | `edit-4-b-noCRTC.901474-02.bin` | `0ca5c4e8f532f914cb0bf86ea9900f20f0a655ce` |
| `pet.dos2031` | `dos2031-901484-03+05.bin` | `c53e180a96649ceb3f421739e8dc66faba7cba44` |
| `pet.dos2040` | `dos2040-901468-06+07.bin` | `e37b3bfd801eb19dea50cf8b4a6af8613c3520d3` |
| `pet.dos3040` | `dos3040-901468-11-13.bin` | `02bd4b0c8508b3874b95799a9a63caf369c837de` |
| `pet.fdc4040` | `fdc4040-901466-04.uk3` | `6645fa40b81be1ff7d1384e9b52df06a26ab0bfb` |
| `pet.fdc8050` | `fdc8050-901869-01.uk3` | `3a9a80f72ce76e5f5c72513f8ef7553212912ae3` |
| `pet.dos4040` | `dos4040-901468-14-16.bin` | `245abbe76581558d270cdbb6fe55f56748403d8e` |
| `pet.dos8050_8250` | `dos1001-901887+8-01.bin` | `d50b093828888146596f17ae0df9ef3dfde71b05` |
| `pet.char_de` | `chargen.de` | `a4f0df13473d7f9cd31fd62cfcab11318e2fb1dc` |
| `pet.edit480b50alt` | `edit-4-80-b-50Hz.901474-04_.bin` | `81975eab31a8f4f51ae2a20d099a567c7b3f2dd1` |

The system images are from the local VICE PET set. The original character and editor bytes also match MAME's
`pet2001` set; the 8296's, ExecuDesk's, the SuperPET's and the drives' controllers are from MAME's `cbm8296`, `cbm8296ed`,
`superpet`, `c4040` and `c8050`. The 2031's, 2040's and 3040's DOS, the German characters, the alternative 50 Hz editor and the
non-CRTC BASIC 4 editor are catalogued for later.

## Controls and settings

The controller exposes PET legends as named buttons. The original and later keyboards have distinct on-screen
styles. The graphics keyboard places numeric keys in its keypad. Host number keys type digits in either layout.
The business keyboard also maps its separate keypad controls. Caps Lock toggles SHIFT LOCK. Press End for
RUN/STOP, Home for HOME/CLR, and Backspace for INST/DEL. Reset, Power and the tape transport are controller
buttons and participate in movie input.

Sync settings are `model`, `ram`, `video`, `keyboard`, `drive`, `roms`, `processor`, `window_ram`, `snow` and `accelerate_loaders`. The snow option is
enabled on the original 2001 by default. The runtime `display` setting selects the green raster or analog CRT.

## Media

| Slot | Formats | Operation |
|---|---|---|
| Tape | TAP, T64, WAV, CSW | Issue `LOAD` and press **Play Tape**, or insert a blank tape and press **Record Tape** for BASIC `SAVE`. PIA 1 controls the motor and receives the read signal; the VIA's port B bit 3 is the write line, timed from one rising edge to the next (the ROM starts each pulse high), and the recording is written back as a TAP v1 for the PET (platform 3). The deck also supports stop, rewind and block navigation. |
| IEEE-488 Drive 8 (unit 0), and unit 1 | D64, D80, D82 | Device 8's two disks. Use `LOAD"*",8`, a program's name, or `LOAD"$",8`; BASIC 4 has `DIRECTORY`, `DLOAD`, `HEADER "NAME",D1,I42`, `BACKUP` and the rest. |
| Quick Load | PRG | The file is placed at its load address once BASIC is ready. A file at $0401 also updates the BASIC end pointers. Enter `RUN` for BASIC programs or the appropriate `SYS` for machine code. |

The tape accelerator keeps at least 4,096 pilot pulses on recognised standard records and preserves their data
and pauses. It is enabled by default. WAV and CSW are played from their decoded signals. Media identity, selected entries, tape position and bus transfer state are included in
savestates. The state does not contain the source images.

### The disk drive

`drive` chooses it. **Automatic** takes the one that made the disk: a 4040 for a D64, an 8050 for a D80, an 8250 for a D82.

- **4040, 8050, 8250**: Commodore's dual drives with their two processors and their real ROMs
  (`src/devices/storage/drives/cbm_dual`), so everything they do is there, at their speed: a 4040 takes about 70 seconds to format a
  disk, an 8250 nearly four minutes. An 8250 refuses an 8050's disk, or a D82 image made from one, with
  `66,ILLEGAL TRACK OR SECTOR` until it is told that it has one side.
- **Quick**: no processors and no waiting, unit 0 only. It lists, loads and saves whole files (`@0:` replaces, an existing name gives
  `63,FILE EXISTS`) and knows no other command. It is also what there is when the drives' ROMs are missing.

The first PETs' BASIC 1 can't use a disk drive.

## Tests

`src/cores/pet/tests/pet_tests.cpp` (`[pet]`) covers boot and `PRINT 42` on the supported models, host key
bindings, early RAM sizes, the 8096 windows and write protection, XRGB and analog video output, CB2 sound,
mid-run state replay, a TOSEC PRG and D64, D80/D82 sector geometry, normal and accelerated TAP loads, T64 playback and state replay with the tape running, and BASIC tape SAVE plus
reload, TAP write-back parsing, and a state reload halfway through recording.
`pet_drive_tests.cpp` has the drives (a disk formatted, saved on and listed on a 4040, directories on the 8050 and 8250), the
SuperPET's microBASIC, Super-OS/9 and ExecuDesk. Firmware and samples are local, with tests skipped when the necessary input is
absent. Our own test ROM (`tests/roms/pet`) runs on every model without any of them: the RAM and its maps, the 6809, the timers, the
bus's loop, the characters and every key.

## Open items

- The 8296-D and 8296-GD, regional keyboard variants, a SuperPET's serial line, and optional expansion boards beyond the 8096
  memory card.
- Measurements of the original board's snow pattern, analog monitor geometry and discrete 50 Hz timing.
  The core models a deterministic glyph-bus disturbance for snow and uses an approximation for the monitor.
- The 2031, 2040 and 3040 drives, a second unit (device 9), and hard disks (D9060, D9090). A disk's own bits (G64, copy-protected
  disks) don't go into the dual drives.
- The second datasette, preservation of asymmetric TAP v2 half-waves and wider coverage of real
  tape and turbo-loader images. The local TOSEC set has PRG and D64 samples.
- User-port peripherals and IEEE printers.

## Decisions

- The drives with their own processors are a device of their own; the quick one stays inside the PET core. The CBM-II's core still
  has only its own quick one.
- Used the shared 6845's Type 0 timing for the editor ROMs' late HSYNC. The tested editors overlap horizontal
  sync with the next line; the CPC-focused Type 2 rules suppress display or interrupts with those timings.
- Kept BASIC quick loading as a separate slot so tape inserts always go through the datasette and can be
  replayed as media actions.
- Used the monitor model only for presentation. The PIAs and CPU get their timing directly from the board
  regardless of the display setting.
