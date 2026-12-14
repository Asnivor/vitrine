# Thomson TO7 and MO5

The core `thomson` emulates Thomson's French 6809 home computers of 1982-86: the **TO7** and **TO7/70**, and the
**MO5** and **MO5E**. Built on 2026-12-14 by a Codex (GPT-6.3 Astra) worker from MAME's Thomson driver, then
reviewed, documented and merged in the main session (the worker reached its usage limit before the docs).
The worker's step-by-step log is [thomson-progress.md](thomson-progress.md).

## Status

| Area | State |
|---|---|
| Machines | TO7, TO7/70, MO5, MO5E boot to their start screens; BASIC answers `PRINT 6*7` with 42 on all four (a test) |
| Video | 320 x 200, a "forme" (pixel) byte and a "couleur" (colour) byte per eight pixels; 8 colours on the TO7, 16 on the others; the border; through `crt_monitor` at 4:3 with the TV bezel |
| Light pen | The pointer axes and a button, latched through the system PIA; the TO7's pen calibration menu works. Light-pen games are untested |
| Sound | The one-bit buzzer and the game extension's 6-bit DAC, both channels; 600 frames give 12 s of audio |
| Cassette | `.k7` (TO and MO encodings), WAV and CSW through the ROM's loader, the motor on the PIA, the loader accelerated (on by default). TOSEC tapes load on both families (Pilote on the TO7, La Grignote II on the MO5); accelerated and real-time loads leave the same memory (a test). No recording yet |
| Cartridges | `.m7` (TO) and `.m5` (MO) ROM cartridges with their bank strobes; the TO7's BASIC 1.0 cartridge; Blitz runs on the MO5 |
| Disks | The CD 90-640 (sync setting, off by default): its ROM, the WD1770, two 5.25-inch drives, `.fd` and `.sap` with write-back; Disk BASIC boots Blitz on the MO5 |
| Savestates | Every chip; the replay test saves at a frame boundary and replays identically |

## The machines

- **TO7** (1982): a 6809E at 1 MHz (16 MHz / 16), 8K of RAM plus the 16K extension (the `extension` sync setting,
  on by default), the 6K monitor ROM with the **MC6846** (its ROM, timer and I/O port), the system and game MC6821
  PIAs, 8 colours. It has **no BASIC in ROM**: BASIC 1.0 (MEMO7 "mb 90.001") is a cartridge.
- **TO7/70** (1984): the TO7 with 64K banked through the system PIA (the bank strobe follows the PIA's direction
  register, as MAME's high-impedance mask has it), 16 colours.
- **MO5** (1984): the cheaper, TO-incompatible family: a 6809 at 1 MHz (4 MHz / 4), 32K of RAM, BASIC 1.0 in ROM
  (Microsoft), a gate array in place of the MC6846, 16 colours.
- **MO5E** (1986): the export MO5, with a QWERTY keyboard and its own BASIC and monitor.

The frame is 19,968 raster clocks plus 32 blank ones, exactly 50 Hz. Each bus access is one E cycle, clocks one
group of eight pixels and samples the PIA and timer interrupt lines (`machine.h`).

## Firmware

Declared in the core (`thomson.cpp`), from MAME's sets, all local only (`tests/data/local/firmware/thomson/`):

| Id | File | Size | SHA-1 |
|---|---|---|---|
| `thomson.to7` | `to7_to7.rom` | 6144 | 23a2f84b03c01d385cc1923c8ece95c43756297a |
| `thomson.to770` | `to770_to770.rom` | 6144 | cd34474c0bcc758f6d71c90fbd40cef379d61374 |
| `thomson.mo5` | `mo5_mo5.rom` | 4096 | 36ce2d3df1866ec2fe368c1c28757e2f5401cf44 |
| `thomson.basic` | `mo5_basic5.rom` | 12288 | 512dd40fb45bc2b51a24c84b3723a32bc8e80c06 |
| `thomson.mo5e` | `mo5e_mo5e.bin` (monitor and BASIC together) | 16384 | 0f60c8ad391c48b2e7d02b646509586ad34b7417 |
| `thomson.monitor_e` | `mo5_mo5e_mo5e.rom` | 4096 | f17a7a59baf2819ec80991b34b204795536a5e01 |
| `thomson.basic_e` | `mo5_mo5e_basic5e.rom` | 12288 | b37e2b1afbfba368c19be87b3bf61dfe6ad8b0bb |
| `thomson.cd90` | `cd90_640_cd90-640.rom` | 1984 | 5c72566c22d8160ef0c75959e1863a1309bbbe49 |

The MO5E loads its combined dump if present, otherwise the split monitor and BASIC. The TO7's BASIC cartridge is
media, not firmware: MAME's `to7_cart` list's `basic` (16K, "mb 90.001.bin").

## Media slots

- **cartridge**: `.m7` / `.m5` (by family) and `.bin`.
- **tape**: `.k7`, `.k5`, WAV, CSW, with Play, Stop, RTZ, Next and Previous block.
- **drive_1**, **drive_2** (with the CD 90-640): `.fd` (a 320K image is taken as two 40-track sides) and `.sap`
  (its geometry and checksums), written back in their own formats.

## Settings

Sync: `model` (TO7, TO7/70, MO5, MO5E), `extension` (the TO7's 16K), `cd90_640`, `accelerate_loaders`.

## Controls

Each machine's keys as named buttons ("Key A" wherever A sits: the TO7 and MO5 are AZERTY), the on-screen
keyboards `.osk.to7` (the TO7's cream membrane) and `.osk.mo5` (the MO5's dark keys), the light pen as pointer axes
with its button (bound to the left mouse button), two joysticks on the game PIA, the tape transport, Reset and
Power.

## Sources and licences

From MAME, all BSD-3-Clause, each with its notice, a `Derived from:` line and a THIRD-PARTY-NOTICES.md row with a
`licenses/` file: `thomson.cpp` and `thomson_m.cpp` (the machines, memory maps, PIAs, keyboard matrices; Antoine
Miné), `to_video.cpp` (the video), `mc6846.cpp` (the new shared device `src/devices/io/mc6846/`), `thom_cas.cpp`
(`.k7`), `thom_dsk.cpp` and `sap_dsk.cpp` (the disk formats), `cd90_640.cpp` (the controller). Behaviour was checked
against the TO7/TO7-70 and MO5 technical manuals (Thomson, in French; local in the worker references).

## Tests

`[thomson]` (12 cases, with `[thomsonbasic]`, `[thomsontape]`, `[thomsoncart]`, `[thomsonfd]`, `[thomsonbus]`,
`[thomsonsignal]`, `[cd90]`) and `[mc6846]` (5): all pass (39 cases with `[allcores]` and `[wd1772]`, 2026-12-14).
The local ones need the firmware, TOSEC and MAME list media in `tests/data/local/thomson/`.

## Open items

- **Light-pen games** untested; the pen's timing against real software unchecked.
- **Tape recording** (SAVE to a blank tape), as the Jupiter Ace and ZX81 have.
- The on-screen keyboards' spacing and legends are provisional: check them against photographs.
- The CQ 90-028 Quick Disk (an MC6852 and the shared Quick Disk drive) and the CD 90-015 (MC6843) are not built.
- The TO8, TO8D, TO9, TO9+, MO6, MO5NR and the Prodest PC 128; the nanoréseau, speech, MIDI and RS-232 extensions.
- Copy-protected cassettes (Infogrames, Loriciels) that MAME notes as failing are untried.
