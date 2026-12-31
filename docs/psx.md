<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sony PlayStation

## Status

The `psx` core has 45 models, from the first PlayStation (Japan, 3 December
1994) to the PS one, with the Net Yaroze and the debugging stations. Games
play, with picture, sound, both controller ports and memory cards. What is
open is in the issue tracker under `core: psx`.

## Speed

Pictures a second on a Ryzen 7 5800X, release build, whole core with sound.
Each is an average over 600 pictures, with the pad pressed by a script.
A real console makes 50 or 60.

| Game | Interpreter | Recompiler |
| --- | --- | --- |
| Tekken 3 | 135 to 171 | 190 to 241 |
| Gran Turismo 2 | 134 to 227 | 190 to 297 |
| Spyro: Year of the Dragon | 119 to 205 | 162 to 242 |
| MediEvil | 112 to 127 | 151 to 166 |

The recompiler (`devices/cpu/r3000/r3000_recompiler.*`) is a setting, on from
the start, and changes nothing that the console does. The machine tells it the
clock at which something is next due (`Board::limit`), and blocks run until
then. Reads of main memory are done in the block when nothing holds the bus;
everything else goes to `Board::read` and `Board::write`. While a debugger
watches, the interpreter runs alone.

## Firmware and programs

Use a 524288-byte dump or its listed archive in the firmware directory.
The two American images in `psa.zip` are identical to those in `psu.zip`.
The default is SCPH-5501. Shelf and `--game` select SCPH-5500, 5501 or
5502 from sector 4, falling back to filename region hints.

| Firmware | Set | SHA-1 |
| --- | --- | --- |
| ps-30a.bin | psu.zip | `0555c6fae8906f3f09baf5988f00e55f88e9f30b` |
| ps-10j.bin | psj.zip | `343883a7b555646da8cee54aadd2795b6e7dd070` |
| ps-11j.bin | psj.zip | `b06f4a861f74270be819aa2a07db8d0563a7cc4e` |
| ps-20a.bin | psu.zip | `649895efd79d14790eabb362e94eb0622093dfb9` |
| ps-20e.bin | pse.zip | `20b98f3d80f11cbf5a7bfd0779b0e63760ecc62c` |
| ps-21a.bin | psu.zip | `ca7af30b50d9756cbd764640126c454cff658479` |
| ps-21e.bin | pse.zip | `76cf6b1b2a7c571a6ad07f2bac0db6cd8f71e2cc` |
| ps-21j.bin | psj.zip | `e38466a4ba8005fba7e9e3c7b9efeba7205bee3f` |
| ps-22a.bin | psu.zip | `10155d8d6e6e832d6ea66db9bc098321fb5e8ebf` |
| ps-22d.bin | psj.zip | `73107d468fc7cb1d2c5b18b269715dd889ecef06` |
| ps-22e.bin | pse.zip | `b6a11579caef3875504fcf3831b8e3922746df2c` |
| ps-22j.bin | psj.zip | `ffa7f9a7fb19d773a0c3985a541c8e5623d2c30d` |
| ps-30e.bin | pse.zip | `f6bc2d1f5eb6593de7d089c425ac681d6fffd3f0` |
| ps-30j.bin | psj.zip | `b05def971d8ec59f346f2d9ac21fb742e3eb6917` |
| ps-40j.bin | psj.zip | `77b10118d21ac7ffa9b35f9c4fd814da240eb3e9` |
| ps-41a.bin | psu.zip | `14df4f6c1e367ce097c11deae21566b4fe5647a9` |
| ps-41e.bin | pse.zip | `8d5de56a79954f29e9006929ba3fed9b6a418c1d` |
| ps-41a,w.bin | psj.zip | `1b0dbdb23da9dc0776aac58d0755dc80fea20975` |
| psone-43j.bin | psj.zip | `339a48f4fcf63e10b5b867b8c93cfd40945faf6c` |
| psone-44e.bin | pse.zip | `beb0ac693c0dc26daf5665b3314db81480fa5c7c` |
| psone-45a.bin | psu.zip | `dcffe16bd90a723499ad46c641424981338d8378` |
| psone-45e.bin | pse.zip | `dbc7339e5d85827c095764fc077b41f78fd2ecae` |

### Model setting

All rows resolved firmware and ran a field in the local model test. The
table lists the controller's Test 20h bytes and accepted disc mark.
Yaroze and the commemorative 7000W accept licensed discs across regions.
Debug stations also accept unmarked data. The first GPU is the CXD8514Q.
European models have the PAL oscillator. The controller date is representative
where production runs overlap. The 7500, 5003, 9003, 103 and Japanese
Yaroze BIOS mappings are family estimates. No American 4.4 dump was available.

| Setting | Machine and BIOS | Disc | Controller | GPU |
| --- | --- | --- | --- | --- |
| `scph5501` | SCPH-5501 (America, 3.0) | SCEA | 970110C2 | Later |
| `scph1000` | SCPH-1000 (Japan, 1.0) | SCEI | 940919C0 | First |
| `scph1000b` | SCPH-1000 (Japan, 1.0, Nov 1994) | SCEI | 941118C0 | First |
| `scph3000` | SCPH-3000 (Japan, 1.1) | SCEI | 941118C0 | First |
| `scph3500` | SCPH-3500 (Japan, 2.1) | SCEI | 950516C1 | Later |
| `scph5000` | SCPH-5000 (Japan, 2.2) | SCEI | 950724C1 | Later |
| `scph5500` | SCPH-5500 (Japan, 3.0) | SCEI | 960912C2 | Later |
| `scph7000` | SCPH-7000 (Japan, 4.0) | SCEI | 970814C2 | Later |
| `scph7500` | SCPH-7500 (Japan, 4.0) | SCEI | 980610C3 | Later |
| `scph9000` | SCPH-9000 (Japan, 4.0) | SCEI | 990201C3 | Later |
| `scph100` | PS one SCPH-100 (Japan, 4.3) | SCEI | 990201C3 | Later |
| `scph1001` | SCPH-1001 (America, 2.1) | SCEA | 950516C1 | Later |
| `scph1001b` | SCPH-1001 (America, 2.2) | SCEA | 950724C1 | Later |
| `scph7001` | SCPH-7001 (America, 4.1) | SCEA | 970814C2 | Later |
| `scph7501` | SCPH-7501 (America, 4.1) | SCEA | 980610C3 | Later |
| `scph9001` | SCPH-9001 (America, 4.1) | SCEA | 990201C3 | Later |
| `scph101` | PS one SCPH-101 (America, 4.5) | SCEA | 990201C3 | Later |
| `scph1002` | SCPH-1002 (Europe, 2.0) | SCEE | 950516C1 | Later |
| `scph1002b` | SCPH-1002 (Europe, 2.1) | SCEE | 950724C1 | Later |
| `scph1002c` | SCPH-1002 (Europe, 2.2) | SCEE | 950724C1 | Later |
| `scph5502` | SCPH-5502 (Europe, 3.0) | SCEE | 970110C2 | Later |
| `scph7002` | SCPH-7002 (Europe, 4.1) | SCEE | 970814C2 | Later |
| `scph7502` | SCPH-7502 (Europe, 4.1) | SCEE | 980610C3 | Later |
| `scph9002` | SCPH-9002 (Europe, 4.1) | SCEE | 990201C3 | Later |
| `scph102` | PS one SCPH-102 (Europe, 4.5) | SCEE | 990201C3 | Later |
| `scph102a` | PS one SCPH-102 (Europe, 4.4) | SCEE | 990201C3 | Later |
| `scph5003` | SCPH-5003 (Asia, 2.2) | SCEI | 950724C1 | Later |
| `scph7003` | SCPH-7003 (Asia, 3.0) | SCEI | 970814C2 | Later |
| `scph7503` | SCPH-7503 (Asia, 4.1) | SCEI | 980610C3 | Later |
| `scph9003` | SCPH-9003 (Asia, 4.1) | SCEI | 990201C3 | Later |
| `scph103` | PS one SCPH-103 (Asia, 4.5) | SCEI | 990201C3 | Later |
| `scph7000w` | SCPH-7000W (World, 4.1) | SCEx | 970814C2 | Later |
| `dtlh3000` | Net Yaroze DTL-H3000 (Japan, 2.2) | SCEx | 960818C1 | Later |
| `dtlh3001` | Net Yaroze DTL-H3001 (America, 2.2) | SCEx | 960818C1 | Later |
| `dtlh3002` | Net Yaroze DTL-H3002 (Europe, 2.2) | SCEx | 960818C1 | Later |
| `dtlh1000` | Debugging Station DTL-H1000 (Japan, 1.0) | Any | 94112801 | First |
| `dtlh1000h` | Debugging Station DTL-H1000H (Japan, 1.1) | Any | 94112801 | First |
| `dtlh1001` | Debugging Station DTL-H1001 (America, 2.0) | Any | 950724D1 | Later |
| `dtlh1002` | Debugging Station DTL-H1002 (Europe, 2.0) | Any | 950724D1 | Later |
| `dtlh1100` | Debugging Station DTL-H1100 (Japan, 2.2) | Any | 950724D1 | Later |
| `dtlh1101` | Debugging Station DTL-H1101 (America, 2.1) | Any | 950724D1 | Later |
| `dtlh1102` | Debugging Station DTL-H1102 (Europe, 2.1) | Any | 950724D1 | Later |
| `dtlh1200` | Debugging Station DTL-H1200 (Japan, 2.2) | Any | 950724D1 | Later |
| `dtlh1201` | Debugging Station DTL-H1201 (America, 2.2) | Any | 950724D1 | Later |
| `dtlh1202` | Debugging Station DTL-H1202 (Europe, 2.2) | Any | 950724D1 | Later |

### Controllers and cards

`port1` and `port2` select the device in each socket: a DualShock on
every model, also on those that came with the digital pad, as it
starts in digital mode and older games can't tell the difference.
Games can switch modes and lock the Analog button. The motors are
offered as `emu::Vibration`, which the front end passes on to the
gamepad bound to that player.

Other choices include Dual Analog, Analog Joystick, mouse, neGcon,
GunCon, Justifier, dance mat and multitap. A multitap on port 1 uses
players 1, 3, 5 and 7. Port 2 uses players 2, 4, 6 and 8. Gun timing
is approximate and does not sample screen brightness.
GunCon A and B use Start and Cross. Hold Start to leave cover in
Time Crisis and use Trigger to fire. Cross pauses the action.

The slots `card1` and `card2` take whole cards and single saves in all
the kinds of file of `devices/storage/memory_card/psx`, also a PSP's
`.vmp` and a PlayStation 3's `.psv`. A single save goes on an empty card.
Without a file each slot has a card of its own. What a game writes is
kept with the battery saves, and is written into the card's file too if
writing back is on, or if the card was made with **New card**. A state
goes with a card by its file's name, as the contents change.

### Programs

The program slot accepts
PS-X EXE images (`.exe`, `.psexe`) and `.cpe`. At the shell entry
80030000h the loader installs the program in RAM and sets its entry registers.
A standalone BIOS of our own in `tests/roms/psx` exercises the board in CI.

CD images use Vitrine's disc slot 0 with cue sheets, CHD or ISO. Programs
use slot 1. The default controller models a PU-18 US drive, with a January 1997
version response. Average response delays from psx-spx stand in for
controller firmware scheduling. Seek time depends on the change in track
radius. Single speed takes 451584 CPU clocks per sector and double speed
takes half that. Sector data and the host read FIFO are saved separately.

CD-DA sends 588 stereo pairs per sector to the SPU. The drive supports
peak reports, a volume matrix and automatic pause at track changes.
Mode 2 real-time audio can be filtered by file and channel. XA uses
integer ADPCM and a seven-phase filter to convert 37800 Hz to 44100 Hz.
The 18900 Hz modes approximate the lower rate by repeating samples before
filtering. Synthetic tests cover all eight coding modes and mid-sector replay.

| Software | Model | Observation |
| --- | --- | --- |
| Ridge Racer (USA) | SCPH-5501 | Racing and pause menu. Audio active until pause |
| Crash Bandicoot (USA) | SCPH-5501 | Beach gameplay with movement |
| Final Fantasy VII (USA, disc 1) | SCPH-5501 | Continue reads empty slots. New Game plays the opening movie through the transition to the station platform |
| Tekken 3 (USA) | SCPH-5501 | Intro film, then Stage 1 combat and pause at 400 by 480 |
| Ape Escape (USA) | SCPH-5501 | Intro after a 65536-word CD transfer spanning three fields. SCPH-7501 switches to analog automatically. Right stick swings the club and left stick moves |
| Castlevania – Symphony of the Night (USA) | SCPH-5501 | Richter moves by the staircase |
| Dance Dance Revolution (USA) | SCPH-5501 | Start prompt and records visible after interlaced fill fix. Dance mat reaches first stage and workout mode |
| Doom (USA, rev 1) | SCPH-5501 | First-person movement in the opening rooms |
| Einhänder (USA) | SCPH-5501 | Scrolling city combat, score advances |
| Gran Turismo 2 (USA, Arcade Mode rev 1) | SCPH-5501 | Paused at start, then racing into the barrier on lap 1 |
| Mega Man X4 (USA) | SCPH-5501 | Opening stage with firing animation |
| Metal Gear Solid (USA, disc 1 rev 1) | SCPH-5501 | Subtitled intro, New Game menu and animated title |
| Oddworld – Abe's Oddysee (USA, rev 2) | SCPH-5501 | Pause menu and movement to the hoist tutorial |
| Point Blank (USA) | SCPH-5501 | Aimed GunCon shots select No, mode, lives and stage menu |
| R4 (USA) | SCPH-5501 | Maker selection then starting grid. Frequent near-limit audio peaks |
| Rayman (USA) | SCPH-5501 | Wrong password screen, silent after the first minute |
| Silent Hill (USA) | SCPH-5501 | Subtitled street scene then character movement with visible fog dithering |
| Spyro – Year of the Dragon (USA, rev 1) | SCPH-5501 | Opening scene then swimming in the first area |
| Street Fighter Alpha 3 (USA) | SCPH-5501 | Ryu versus Vega, paused then fighting |
| Time Crisis (USA) | SCPH-5501 | Area 1 with GunCon. A leaves cover, trigger consumes ammunition and B pauses |
| Tobal No. 1 (USA) | SCPH-5501 | Stage 1 fights at 560 by 480. Stray coloured pixels along the top edge |
| Tomb Raider (USA, rev 6) | SCPH-5501 | Paused in first cave, silent at end |
| Vagrant Story (USA) | SCPH-5501 | Cellar scene then gameplay with map and HUD |
| Ridge Racer (Japan) | SCPH-5500 | Race advances between pauses. Silent at final pause |
| R4 (Japan, Asia) | SCPH-5500 | Team dialogue advances. Frequent near-limit audio peaks |
| Bishi Bashi Special (Europe) | SCPH-5502 | Character selection with moving player cursors |
| MediEvil (Europe) | SCPH-5502 | Pause menu and talking gargoyle after resuming. Later protection checks unverified |
| Spyro – Year of the Dragon (Europe, rev 1) | SCPH-5502 | Opening scene then gameplay with four gems. Later protection checks unverified |
| Vib-Ribbon (Europe) | SCPH-5502 | Round 1 and disc swap. Track 1 from a replacement audio cue sheet plays during a new course |
| WipEout (Europe, rev 1) | SCPH-5502 | Starting lights then lap 1. CD-DA active with signal in both SPU capture buffers during the race |

Initial boot checks ran without controller input. Follow-up checks use
10800 fields with scripted Start, Cross and movement, screenshots every
900 fields and a stereo recording. All 30 runs completed. Recordings
lasted about 180 seconds for NTSC and 216 seconds for PAL at 48 kHz.
None reached the signed 16-bit endpoints. With main volume 3FFFh the
SPU maps a saturated mix to -32766 or 32765. The fraction of output
samples at those values was 0.07642% in Tobal, 0.01474% and 0.01183%
in Japanese and American R4, 0.00197% in Oddworld, 0.00086% in Tekken
and 0.00004% in Gran Turismo 2. These peaks need a hardware comparison.

All 30 local
disc images passed the sector 4 region check. The drive estimates a second
to acquire a licence mark in the lead-in. A fresh Test 04h measurement in
the program area clears the counters without changing GetID.

### LibCrypt

About a hundred PAL games are protected by LibCrypt. Sixteen sectors of the
disc's fourth minute carry altered Q positions whose CRC is wrong. The drive
passes over a position with a wrong CRC, so GetlocP repeats the one before,
and the game builds a key from where that happens.

The altered positions come from the image itself (CHD tracks marked RW or
RW_RAW), else from a `.sbi` or `.lsd` file with the image's name beside it,
else from one anywhere in the firmware folders
(`FirmwareManager::find_subcode`). There a file is the disc's if it has the
image's name, or the disc's serial from SYSTEM.CNF in its name. Two pressings
of *Spyro: Year of the Dragon* share a serial, a length and nothing of the
key: a file named by the serial and the volume's date (`SCES-02835 00001024`)
is for that pressing only, and comes first. The key counts towards the disc's
identity in states. An `.sbi`
has no CRC, since it lists only sectors where it is wrong; an `.lsd` has it
and it is checked. `reported_q` gives the last position with a good CRC.
None of the 30 local images has this data; *MediEvil* and *Spyro: Year of
the Dragon* (Rev 1), both European, need it. Tests use synthetic files.

`LibcryptWatch` tells the user when the data is needed and missing. It knows
the protection by what it does, without a list of games: it asks for the
position at all sixteen places and nowhere between them (*Spyro* does so
nine times at each while it starts). The public packages
have no subchannel files, keys or patches. `scripts/pack-firmware.ps1` puts
the local ones into the private firmware zip.

### Modchips

The sync setting `modchip` adds a chip that sends the licence mark in the
disc's place: "Permanent" repeats it every 248 ms, "Stealth" sends it only
while the drive looks for it in the lead-in. Later games count the marks with
Test 04h and 05h outside the lead-in, and refuse a permanent chip. GetID then
gives the console's own region. The BIOS of Japanese consoles and the PAL
PS one has a second check of the disc's licence text, which a chip alone
doesn't pass (psx-spx, CDROM Protection). A chip does nothing about LibCrypt.
A disc without licence text (homebrew) picks the preset "modchip" when it is
started from the shelf.

## Clocks and display

The interpreter counts 33,868,800 clocks per second. The board converts
them to GPU clocks with an integer remainder (53,693,175 Hz for the American
board). A normal NTSC field takes 263 lines of 3413 GPU clocks. Interlace
alternates 263 and 262 lines. The renderer samples the display at the end
of each line, including any borders in a 2800-clock window. It keeps one
pixel per dot and weaves alternate fields for 480-line output. A save state
includes the lines already displayed. Drawing changes VRAM immediately and
holds the GPU busy for an estimated interval. Mid-line writes, FIFO timing
and early CXD8514Q behaviour still need checking.

A normal game draws in 2560 of the 2800 clocks and all 240 lines, which leaves a
strip at each side. With the setting "Borders" on Crop, as from the start,
the strips go. Without a bezel nothing else does (`Board::drawn`). In a bezel the
picture also loses the same share of its lines, about what a television's frame
hid (`Board::in_sight`), so that it keeps its shape and fills the screen.

In 480-line mode with drawing to the displayed field disabled, fills
and primitives preserve that field. The psx-spx description leaves the
exact effect of this bit open. Without protection on GP0(02h), Dance
Dance Revolution cleared the visible lines before scanout on every field.
The debugger exposes GPUSTAT, DisplayStart, HorizontalRange and VerticalRange.

Use slot 0 to eject a game and insert another disc while running. The
debugger shows CdCommand, CdMode, CdStatus, CdInterrupt and CdPosition
(signed sector number in a 32-bit register). Vib-Ribbon probes a music
disc with ReadS before switching to Play. With CD-DA reads disabled,
ReadS and ReadN give error 40h on audio discs and mismatched regions.
Playback can start in the 150-sector gap before track 1. The swap test
recorded both gated test tones at 440 and 660 Hz in both output channels.

The 2 MiB main RAM and 1 KiB scratchpad start cleared. The board models a
four-entry write queue. KSEG1 drains it. The DMA chapter of psx-spx gives
seven clocks for CPU DRAM access. The console's access-time test measures
about five for loads. The board uses five for a load and estimates eight
including turnaround for a queued store. Cache misses, I/O strobes and DMA
arbitration still affect the timing comparisons below. For SWC0 the
cpu/cop capture shows a dependency on CU0 even in kernel mode, beyond the
unusable exception described in the CPU specification.

## Sound

The SPU runs at 44100 Hz with 24 ADPCM voices, envelopes, volume sweeps,
Gaussian interpolation, noise and pitch modulation. It captures CD input
and voices 1 and 3 to sound RAM. The reverb alternates sides each sample.
The 32-halfword FIFO takes an estimated 32 CPU clocks per halfword. The
board interpolates the native output to Vitrine's 48000 Hz stereo rate
using an integer phase. Over 600 fields the American BIOS produced 480883
stereo frames (10.018 seconds), peak 30931 and no clipped samples. This
checks duration and levels. Waveform accuracy still needs a comparison.

## Motion decoder

The MDEC accepts run-length data in 32-word groups and prefetches one
coefficient block. DMA1 interleaves pairs of 8 by 8 blocks in RAM. The
transform uses the program's scale matrix and an estimated 448 clocks per
block. The rounding in psx-spx is provisional. The implementation adapts
ares' integer arithmetic and FIFO behaviour under ISC. Run
`[mdecvram]` for the picture comparisons and `[mdectrace]` for the
register trace. Both passed with local data.

## Console comparisons

Run `vitrine_tests "[psx]"` for the component, replay and local cases.
The local tests start from the real BIOS, observe the kernel's character
output and compare it with console logs. The separate
`vitrine_tests "[.psxtiming]"` compares eight further logs strictly.
Six still differ. For VRAM, the tests sample before vertical blank and
compare all 1024 by 512 pixels at 15-bit colour precision.

| Program | Result |
| --- | --- |
| cpu/cop | Pass |
| cpu/code-in-io | Pass including scratchpad fetch exceptions |
| cpu/access-time | RAM byte reads 5.01 clocks against 5.21, BIOS and scratchpad timings also differ |
| cpu/io-access-bitwidth | First difference at expansion 3, reads all ones instead of residual bus data |
| gte/test-all | 1150 passed, executable adds a total line |
| gte-fuzz | All 1150 captured register vectors match on direct replay |
| dma/otc-test | Pass including two extra cases in the executable |
| dma/chain-looping | Correct busy and IRQ flags. Baseline 16032 vs 16040 ticks, empty chain 16032 matches, loops 22088 and 22096 vs 25632 and 25640 |
| dma/chopping | Two-word blocks take 12310 clocks vs 12508 |
| dma/dpcr | Pass including both disabled-channel timeouts |
| spu/memory-transfer | Pass including two extra immediate DMA cases |
| spu/ram-sandbox | BIOS text reaches the interactive DMA controls. Transfer experiments pending |
| spu/stereo | Both output channels active with distinct samples and no full-scale peaks over 600 fields |
| spu/test | 16-bit and 32-bit volume register readbacks pass up to the deliberate crash |
| spu/toolbox | Register grid visible at 700 pixels including borders |
| input/pad | BIOS reports Right and Cross on pad 1 |
| cdrom/disc-swap | INT5 reports 11h on opening against 01h in the log. Motor status on closure and program messages also differ |
| cdrom/getloc | Same behaviour: after a seek the head goes round just before its place, and after a reset at the start of the disc. Positions differ using Ridge Racer (USA). Original test disc unidentified |
| cdrom/timing | Pause and the first sector take as long as in the log. The console's other times vary from run to run, ours don't. Mean Nop 50467 ticks in the emulator. The program counts only one overflow of its 524288 ticks |
| cdrom/terminal | Reaches UART instructions. Interactive command entry untested |
| mdec/4bit | Exact pixels and decoded bytes. Current executable times out with 32-word blocks instead of the capture's eight |
| mdec/8bit | Exact pixels and decoded bytes. Same DMA helper discrepancy |
| mdec/frame-15bit-dma | Exact VRAM colours |
| mdec/frame-24bit-dma | Exact VRAM colours |
| mdec/frame-15bit | Matches except the last 16-pixel strip. The manual helper polls for another word after its final read |
| mdec/frame-24bit | Same final strip issue. The helper also leaves the output in block order. All other words match after reordering |
| mdec/movie-15bit | Matched the supplied frame |
| mdec/movie-24bit | Matched the supplied frame |
| mdec/step-by-step-log | All 124256 bytes match from first input through final reset. Initial library addresses differ |
| timers | First system-clock sample 1013 vs 1011 |
| timer-dump | Prints the wiring warning. The capture requires a modified motherboard with RTS wired to TCLK0 |
| gpu/animated-triangle | Rotates across CLI captures, automated movement check passes |
| gpu/bandwidth | First upload 739.8580 ms vs 999.5780 ms |
| gpu/benchmark | Exact at 15 bits outside the three text rows for timing and the extra frame counter. 11.54 ms vs 10.52 ms |
| gpu/gp0-e1 | Pass |
| gpu/mask-bit | Pass |
| gpu/clipping | Exact |
| gpu/clut-cache | Exact |
| gpu/lines | 64 pixels differ on two closing diagonals. The program writes RGB2 twice and leaves RGB3 uninitialised |
| gpu/quad | Exact |
| gpu/rectangles | Exact |
| gpu/texture-flip | Exact |
| gpu/texture-overflow | Exact |
| gpu/transparency | 320 by 240 matches. The program clears surrounding VRAM to black, the capture has white padding |
| gpu/triangle | Exact. CLI frames 240 and 599 also show the same shaded triangle |
| gpu/uv-interpolation | Exact |
| gpu/version-detect | Reports version 2 as expected for the SCPH-5501 |
| gpu/vram-to-vram-overlap | Exact |

### Peter Lemon programs

The local `[.psxpictures]` comparison samples the GPU display every ten
fields for up to 120 fields after BIOS shell entry. It compares 24-bit
pixels directly. For 15-bit display the test reads the 32 intensity
levels from the supplied shaded polygon picture and uses that ramp for
comparison only. The renderer still outputs the original colour levels.
VBLANK.png contains a BMP. The reference pictures have no field numbers,
so the table gives the smallest mismatch observed for moving images too.
52 of 72 pictures matched. A picture match alone says nothing about audio.

The other twenty don't show faults in the renderer. In the still pictures
every polygon edge that falls between two pixels is rounded down, one pixel
to the left of ours: the first triangle's row 9 is pixel 63 there and 64
here. The console rounds up, as `gpu/triangle` shows, which was captured
from one and matches exactly, and as Mednafen does. So the pictures come
from an emulator. Texture positions and lines differ in the same way: half a
texel, where `gpu/uv-interpolation` matches the console exactly.
PRINTGPU, hit-green, Cube and PSXNICCC are animations whose field isn't
known; they look right.

| Program | Picture |
| --- | --- |
| HUFFMANDecode | Exact |
| HUFFMANVRAM | Exact |
| LZ77Decode | Exact |
| CPUADD | Exact |
| CPUADDI | Exact |
| CPUADDIU | Exact |
| CPUADDU | Exact |
| CPUAND | Exact |
| CPUANDI | Exact |
| CPUDIV | Exact |
| CPUDIVU | Exact |
| CPULB | Exact |
| CPULH | Exact |
| CPULW | Exact |
| CPUSB | Exact |
| CPUSH | Exact |
| CPUSW | Exact |
| CPUMULT | Exact |
| CPUMULTU | Exact |
| CPUNOR | Exact |
| CPUOR | Exact |
| CPUORI | Exact |
| CPUSLL | Exact |
| CPUSLLV | Exact |
| CPUSRA | Exact |
| CPUSRAV | Exact |
| CPUSRL | Exact |
| CPUSRLV | Exact |
| CPUSUB | Exact |
| CPUSUBU | Exact |
| CPUXOR | Exact |
| CPUXORI | Exact |
| GTEAVSZ | Exact |
| GTENCLIP | Exact |
| Cube | 4328 pixels differ |
| hit-green | 24050 pixels differ |
| PRINTGPU | 66916 pixels differ |
| PSXNICCC | 9192 pixels differ |
| ROOTEXMP | Exact |
| VBLANK | Exact |
| MemoryTransfer16BPP | Exact |
| RenderLine16BPP | 984 pixels differ |
| RenderPolygon16BPP | 4455 pixels differ |
| RenderPolygonClip16BPP | 2579 pixels differ |
| RenderPolygonDither16BPP | 5795 pixels differ |
| RenderRectangle16BPP | Exact |
| RenderRectangleClip16BPP | 232 pixels differ |
| RenderTexturePolygon15BPP | 3498 pixels differ |
| RenderTexturePolygonCLUT4BPP | 3498 pixels differ |
| RenderTexturePolygonCLUT8BPP | 3498 pixels differ |
| RenderTexturePolygonMASK15BPP | 1826 pixels differ |
| RenderTexturePolygonClip15BPP | 1804 pixels differ |
| RenderTexturePolygonClipCLUT4BPP | 1804 pixels differ |
| RenderTexturePolygonClipCLUT8BPP | 1804 pixels differ |
| RenderTexturePolygonClipMASK15BPP | 1724 pixels differ |
| RenderTexturePolygon15BPPDither | 26690 pixels differ |
| RenderTextureRectangle15BPP | Exact |
| RenderTextureRectangleCLUT4BPP | Exact |
| RenderTextureRectangleCLUT8BPP | Exact |
| RenderTextureRectangleMASK15BPP | Exact |
| RenderTextureWindowRectangle15BPP | Exact |
| RenderTextureWindowRectangleCLUT4BPP | Exact |
| RenderTextureWindowRectangleCLUT8BPP | Exact |
| RenderTextureWindowRectangleMASK15BPP | Exact |
| MemoryTransfer24BPP | Exact |
| HelloWorld16BPP | Exact |
| HelloWorld24BPP | Exact |
| ImageLoad | Exact |
| DCTBlockDecodeCLUT4BPP | 419 pixels differ |
| DCTBlockDecodeCLUT8BPP | 388 pixels differ |
| PlayADPCMSample | Exact |
| PlaySong | Exact |
