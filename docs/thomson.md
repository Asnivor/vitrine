# Thomson TO and MO computers

The `thomson` core covers the TO7, TO7/70, MO5 and MO5E, the TO8, TO8D, TO9, TO9+, MO6 and MO5 NR,
and the Olivetti Prodest PC 128. The default is TO7. See the [first generation log](thomson-progress.md)
and [second generation log](thomson2-progress.md) for checks and open questions.

## Status

| Area | State |
|---|---|
| Machines | All eleven machines boot and answer `PRINT 6*7` with 42 in tests |
| Original video | 320 x 200, a "forme" (pixel) byte and a "couleur" (colour) byte per eight pixels; 8 colours on the TO7, 16 on the others; the border; through `crt_monitor` at 4:3 with the TV bezel |
| Gate array | Programmable 4096-colour palette, four display pages on the TO8 family and MO6 family, 160, 320 and 640 pixel modes with borders |
| Input | TO8 pulse keyboard, TO9 serial keyboard and mouse, MO6 matrix and game port mouse on the newer TOs |
| Light pen | The pointer axes and a button, latched through the system PIA; the TO7's pen calibration menu works. Light-pen games are untested |
| Sound | The one-bit buzzer and the game extension's 6-bit DAC, both channels; 600 frames give 12 s of audio |
| Cassette | `.k7` (TO and MO encodings), WAV and CSW through the ROM's loader, the motor on the PIA, the loader accelerated (on by default). TOSEC tapes load on both families (Pilote on the TO7, La Grignote II on the MO5); accelerated and real-time loads leave the same memory (a test). SAVE recording uses the MC6846 CTO on TO computers and system PIA port A bit 6 on MO computers, and writes CSW |
| Cartridges | `.m7` (TO) and `.m5` (MO) ROM cartridges with their bank strobes; the TO7's BASIC 1.0 cartridge; Blitz runs on the MO5 |
| Disks | The CD 90-640 (sync setting, off by default): its ROM, the WD1770, two 5.25-inch drives, `.fd` and `.sap` with write-back; Disk BASIC boots Blitz on the MO5 |
| 3.5-inch disks | TO9 WD controller and TO8 family THMFC1, optional CD 90-351 on newer MO models. TO8D boots MultiDOS, TO9+ loads 1000 Bornes |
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

### Second generation

All seven machines have a 1 MHz CPU bus and retain the two PIAs, cassette signals and cartridge slot.
The newer TO machines have a 6809E and MC6846. The MO machines use a 6809 with a 4 MHz input.

| Model setting | RAM | Resident software and keyboard |
|---|---|---|
| TO8, TO8D | 512 KiB | BASIC 512 and BASIC 1. The 6804 sends nine bits as pulses to the 6846 CP1 input. Port bit 5 acknowledges the transfer |
| TO9 | 192 KiB | BASIC 128, BASIC 1, Fiches & Dossiers and Paragraphe. The separate keyboard sends extended ASCII via the 6850 interface |
| TO9+ | 512 KiB | TO8 memory organisation with the TO9 serial keyboard |
| MO6 | 128 KiB | BASIC 128 and BASIC 1, nine keyboard rows. PA3 selects the ninth row and PA5 switches the ROM pair |
| MO5 NR | 128 KiB | MO6 memory organisation with an eight-row keyboard, standalone use only |
| PC 128 | 128 KiB | Italian monitor and BASIC with Olivetti QWERTY key positions |

The TO9 keeps the TO7/70 PIA bank decoder. With all five select lines floating, MC6846 bits 6 and 2
select one of four extra 16 KiB virtual disk pages. The TO8, TO8D, TO9+ and MO6 family use a different
decoder. The system window always maps page 1. Both the system and data windows exchange the two
8 KiB halves. Cartridge RAM uses a separate write enable. SYS1 bit 4 enables direct page selection
through $E7E5 ($A7E5 on MO). The MO5 extension register at $A7CB remains available in compatibility mode.

### Gate array

The 16 MHz pixel clock gives sixteen dots per bus cycle. The two bytes fetched for each group come
from offsets $0000 and $2000 of the visible page. The low nibble of SYS2 selects the border.
The palette address at $E7DB wraps after 32 bytes. Reads and writes at $E7DA advance it. The low
byte contains green and red, the next byte blue. The TO9 inverts palette address bit 3 at the colour
entry level. The channel levels use MAME's 1/2.8 gamma curve. MO registers start at $A7DA.

| Display register $E7DC | Pixels per line | Encoding |
|---|---|---|
| $00, $20 | 320 | Forme and couleur with model-specific pastel bits, or alternate MO encoding |
| $21, $41 | 320 | Four colours in two planes or packed pairs |
| $59 | 160 | Four packed colours from the first plane |
| $2A | 640 | 80-column text and two-colour graphics |
| $7B, $5B | 160 | Sixteen colours in nibbles or interleaved pairs |
| $24, $25, $26 | 320 | First plane, second plane or priority overlay |
| $3E, $3F | 160 | Half-width overlay or four priority layers |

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
| `thomson.mo5nr_basicn_0` | `mo5nr_basicn-0.rom` | 12288 | 62fbfd6d4ca837f6cb8ed37f828eca97f80e6200 |
| `thomson.mo5nr_basicn_1` | `mo5nr_basicn-1.rom` | 12288 | 1bd961314e16e460d37a65f5e7f4acf5604fbb17 |
| `thomson.mo5nr_basicn_2` | `mo5nr_basicn-2.rom` | 16384 | ea3220bbae991e08259d38a7ea24533b2bb86418 |
| `thomson.mo5nr_basicn_3` | `mo5nr_basicn-3.rom` | 16384 | c38b0be404d8af6f409a1b52cb79a4e10fc33177 |
| `thomson.mo5nr_mo5nr_0` | `mo5nr_mo5nr-0.rom` | 4096 | 7429cc0c15475398b5ab514cb3d3efdc71cf082f |
| `thomson.mo5nr_mo5nr_1` | `mo5nr_mo5nr-1.rom` | 4096 | 2ff6480ce9e30acc4c89b6113d7c8ea6095d90a5 |
| `thomson.mo6_basic6_0` | `mo6_basic6-0.rom` | 12288 | fccbf69cbc6deba45a767a26cd6454cf0eedfc2b |
| `thomson.mo6_basic6_1` | `mo6_basic6-1.rom` | 12288 | 47487d2bc4c9a9c09c733bd89c49693c52e262de |
| `thomson.mo6_basic6_2` | `mo6_basic6-2.rom` | 16384 | c0231fdb3bcccbbb10c1f93cc529fc3b96dd3f4d |
| `thomson.mo6_basic6_3` | `mo6_basic6-3.rom` | 16384 | 301b6366269181b74cb5d7ccdf5455b7290ae99b |
| `thomson.mo6_mo6_0` | `mo6_mo6-0.rom` | 4096 | b57fcda69c95f0c97c5cb0605d17c49a0c630300 |
| `thomson.mo6_mo6_1` | `mo6_mo6-1.rom` | 4096 | 24e2232f582ce04f260acd8e9ec710468a81505c |
| `thomson.mo6_pro128_basico_0` | `mo6_pro128_basico-0.rom` | 12288 | d6b77e694fa85e1114293448e5a64f6e2cf46c22 |
| `thomson.mo6_pro128_basico_1` | `mo6_pro128_basico-1.rom` | 12288 | 51db1cd03b3891e212a24aa6563b09968930d897 |
| `thomson.mo6_pro128_basico_2` | `mo6_pro128_basico-2.rom` | 16384 | 617d4e4979842bea2c21ef7f8c50f3b08b15239a |
| `thomson.mo6_pro128_basico_3` | `mo6_pro128_basico-3.rom` | 16384 | 3e94e182bacbb55bb07be2af4c76c0b0df47b3bf |
| `thomson.mo6_pro128_pro128_0` | `mo6_pro128_pro128-0.rom` | 4096 | 2685cca841f405a37ef48b0115f90c865ce79d0f |
| `thomson.mo6_pro128_pro128_1` | `mo6_pro128_pro128-1.rom` | 4096 | 269f2eb3e3452014b8d1f0f9e1c63fe56375a863 |
| `thomson.to8_basic8_0` | `to8_basic8-0.rom` | 16384 | 281e535ed9b0f76e620253e9103292b8ff623d02 |
| `thomson.to8_basic8_1` | `to8_basic8-1.rom` | 16384 | ca8941a10db6cc069bf84c773f5e7d7d2c18449e |
| `thomson.to8_basic8_2` | `to8_basic8-2.rom` | 16384 | 93815ca78d3532192aaa56cbf65b68b0f10f1b8a |
| `thomson.to8_basic8_3` | `to8_basic8-3.rom` | 16384 | 3208e0d7d90241a327ed24e4921303f16e167bd5 |
| `thomson.to8_to8_0` | `to8_to8-0.rom` | 8192 | 0a4952f0ca002d82ac83755e1f694d56399413b2 |
| `thomson.to8_to8_1` | `to8_to8-1.rom` | 8192 | a4a55a6e2c74bca15951158c5164970e922fc1c1 |
| `thomson.to8_to8d_to8d_0` | `to8_to8d_to8d-0.rom` | 8192 | 6705100cd337fffb26ce999302b55fb71557b128 |
| `thomson.to8_to8d_to8d_1` | `to8_to8d_to8d-1.rom` | 8192 | 8521613ac00e04dd94b69e771aeaefbf4fe97bf7 |
| `thomson.to9p_basicp_0` | `to9p_basicp-0.rom` | 16384 | 281e535ed9b0f76e620253e9103292b8ff623d02 |
| `thomson.to9p_basicp_1` | `to9p_basicp-1.rom` | 16384 | ca8941a10db6cc069bf84c773f5e7d7d2c18449e |
| `thomson.to9p_basicp_2` | `to9p_basicp-2.rom` | 16384 | 93815ca78d3532192aaa56cbf65b68b0f10f1b8a |
| `thomson.to9p_basicp_3` | `to9p_basicp-3.rom` | 16384 | b667ad09a1181f65059a2cbb4c95421bc544a334 |
| `thomson.to9p_to9p_0` | `to9p_to9p-0.rom` | 8192 | b30e06127d6e99d4ac5a5bb67881df27bbd9a7e5 |
| `thomson.to9p_to9p_1` | `to9p_to9p-1.rom` | 8192 | 7eacbd796e76bc72b872f9700c9b90414899ea0f |
| `thomson.to9_basic9_0` | `to9_basic9-0.rom` | 16384 | 4b2a8b30cf437858ce978ba7b0dfa2bbd57eb38a |
| `thomson.to9_basic9_1` | `to9_basic9-1.rom` | 16384 | 5e58a29c2d117fcdb1f5e7ca31dbfffa0f9218f2 |
| `thomson.to9_basic9_2` | `to9_basic9-2.rom` | 16384 | 93815ca78d3532192aaa56cbf65b68b0f10f1b8a |
| `thomson.to9_basic9_3` | `to9_basic9-3.rom` | 16384 | 0e832670c185694d9abbcebcc3ad90e94eed585d |
| `thomson.to9_soft9_0a` | `to9_soft9-0a.rom` | 16384 | f32fc39b95890c00571e9f3fbcc2d8e0596fc4a1 |
| `thomson.to9_soft9_0b` | `to9_soft9-0b.rom` | 16384 | f3604e500329ec0489b05dbab05530322e9463c5 |
| `thomson.to9_soft9_1a` | `to9_soft9-1a.rom` | 16384 | b97e6b7389398e5706624973c11ee7ddba323ce1 |
| `thomson.to9_soft9_1b` | `to9_soft9-1b.rom` | 16384 | 0d8e3f1ca347026e906c3d00a0371e8238c44a60 |
| `thomson.to9_to9` | `to9_to9.rom` | 8192 | 9e99e6ae0285950f007b19161de642a4031fe46e |
| `thomson.cd351_0` | `cd90_351_cd-351-0.rom` | 1984 | bab5395ed8bc7c06f9897897f836054e6546e8e8 |
| `thomson.cd351_1` | `cd90_351_cd-351-1.rom` | 1984 | dcf992c96e7556b2faee6bacd3f744e56998e6ea |
| `thomson.cd351_2` | `cd90_351_cd-351-2.rom` | 1984 | 179e10107d5be91e684069dee80f94847b83201f |
| `thomson.cd351_3` | `cd90_351_cd-351-3.rom` | 1984 | 7118636fb5c597c78c2fce17b02aed5e4ba38635 |

The TO8D shares the TO8 BASIC banks. The four CD 90-351 banks are needed only with that controller.
The MO5E loads its combined dump if present, otherwise the split monitor and BASIC. The TO7's BASIC cartridge is
media, not firmware: MAME's `to7_cart` list's `basic` (16K, "mb 90.001.bin").

## Media slots

- **cartridge**: `.m7` / `.m5` (by family) and `.bin`.
- **tape**: `.k7`, `.k5`, WAV, CSW, with Play, Stop, RTZ, Next and Previous block.
- **drive_1**, **drive_2** (with the CD 90-640): `.fd` (a 320K image is taken as two 40-track sides), dumps of a disk's
  tracks ([flux-formats.md](flux-formats.md)) and `.sap`
  (its geometry and checksums), written back in their own formats.

## Settings

Choose the computer with `model`. The `extension` switch applies to the TO7 and TO7/70.
Fast tape loading uses `accelerate_loaders`. The TO8 family and TO9 offer two 3.5-inch drive slots.
A 320 KiB FD on these drives represents one 80-track side, a 640 KiB FD two sides.
On the MO6, MO5 NR and PC 128, `cd90_351` enables the 3.5-inch controller and takes priority over
`cd90_640`. The latter remains available on the TO7, TO7/70 and MO family.

With the TOSEC MultiDOS disk in drive 1, select 2 on TO8D or 4 on TO9 for Disk BASIC 1.1.
The TO9 takes about half a minute to reach the prompt. On TO8D, B starts the tutorial.
On TO9+, B loads 1000 Bornes. To run the Bomber tape on MO6 choose 2 and type `RUN""`.
The same command starts the Grand Prix 500cc tape on TO8 under BASIC 1.

## Controls

Each machine's keys as named buttons ("Key A" wherever A sits: the TO7 and MO5 are AZERTY), the on-screen
keyboards `.osk.to7` (the TO7's cream membrane) and `.osk.mo5` (the MO5's dark keys), the light pen as pointer axes
with its button (bound to the left mouse button), two joysticks on the game PIA, the tape transport, Reset and
Power.

On the newer TO computers use the numeric keypad or Shift with the top row for digits. Select
1 for BASIC 512, or 3 on the TO9 for BASIC 128. The MO6 family uses 1 for BASIC 128.
The TO9 and TO9+ keyboard sends a key, X and Y motion and button flags in peripheral mode.
The `game_mouse` setting replaces both joysticks on the newer TOs with a quadrature mouse.
Mouse axes are relative. The pen axes are absolute and include the border.

## Sources and licences

The second generation extends the same MAME maps and video modes. The keyboard matrix, key codes and
timings follow `src/mame/thomson/to_kbd.cpp` (Antoine Mine). The disk registers and drive lines follow
`src/devices/machine/thmfc1.cpp`, its header and `src/devices/bus/thomson/extension/cd90_351.cpp`
(Olivier Galibert). All are BSD-3-Clause. The TO8D monitor at $E190 and $E3B6 supplies the transfer
sequences for writes and reads. Standard MFM sector writes use a per-image overlay saved with the state.

From MAME, all BSD-3-Clause, each with its notice, a `Derived from:` line and a THIRD-PARTY-NOTICES.md row with a
`licenses/` file: `thomson.cpp` and `thomson_m.cpp` (the machines, memory maps, PIAs, keyboard matrices; Antoine
Miné), `to_video.cpp` (the video), `mc6846.cpp` (the new shared device `src/devices/io/mc6846/`), `thom_cas.cpp`
(`.k7`), `thom_dsk.cpp` and `sap_dsk.cpp` (the disk formats), `cd90_640.cpp` (the controller). Behaviour was checked
against the TO7/TO7-70 and MO5 technical manuals (Thomson, in French; local in the worker references).

## Tests

`[thomson]` passed all 21 cases (1719 assertions) on 2026-12-14, including the 12 original cases covering
BASIC, tape, cartridges, disks, bus and signals. CTest reported 1491 passes and one unrelated FFmpeg skip.
Local tests use firmware in `tests/data/local/firmware/thomson/` and media in `tests/data/local/thomson/`.
Tape recording tests: the TO7, TO7/70 and MO5's BASIC SAVE load back on a fresh machine, with a state
saved halfway through the MO5's SAVE and reloaded.

The second generation adds `[thomson2]` for all seven BASIC prompts, state replay, bank aliases,
all thirteen video encodings, mouse packet parity and FD transfers. `[thomson2media]` covers MultiDOS
with a mid-load replay, Bomber and SAP write-back. CLI checks included each start screen, the Blitz
cartridge, Grand Prix, Bomber, 1000 Bornes, the YRprod Tetris loader and the MultiDOS disk.
The TO8D displayed the opening artwork from the double-sided Goldorak FD. A separate test writes
side two, verifies side one is intact and reads back the saved image. The MO6 with CD 90-351 and
the TO9 both reported 84 free blocks for the same SAP compilation. The pen selected BASIC
on TO8 and MO6.
The TO9 produced 576000 stereo sample frames at 48 kHz over 600 video frames.

## Open items

- Light-pen games remain untested.
- ~~**The TO7's own recording does not load back yet.** `SAVE` on the TO7 records the MC6846's CTO, and the
  recording has the TO7's two tones (6.3 kHz cycles, of uneven 68 and 91 us halves, and 4.5 kHz halves of about
  113 us), but a fresh TO7 does not load it. The uneven halves (the timer's output, or how this core clocks it) and
  the waveform loader's half-period test are the places to look. The MO5's recording loads back (tested).~~
  Fixed 2026-12-21: the waveform loader's sliding window over CSW/WAV periods counted the period starting at the
  window's start as one of the thirteen crossings, so the 4.5 kHz zero tone crossed the threshold mid-bit and the
  TO7 monitor read wrong bits. It now counts only the crossings inside the window (MAME's `to7_get_cassette`);
  the TO7 and TO7/70 reload their own recordings in the test.
- The on-screen keyboards' spacing and legends are provisional: check them against photographs.
- The CQ 90-028 Quick Disk (an MC6852 and the shared Quick Disk drive) and the CD 90-015 (MC6843) are not built.
- The nanoréseau, speech, MIDI and RS-232 extensions.
- THMFC1 supports standard MFM sectors. Raw track formatting, FM, unusual sync and cell timings,
  copy protection and Quick Disk remain open.
- Classic cartridges support up to four 16 KiB banks. The 2 MiB Goldorak cartridge needs a different mapper.
- Mouse applications and second-generation light-pen calibration need further hardware comparison.
- Copy-protected cassettes (Infogrames, Loriciels) that MAME notes as failing are untried.
