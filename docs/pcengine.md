<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# PC Engine

**Status.** HuCards run on the PC Engine and TurboGrafx-16. The eight case
variants share the same board model. The SuperGrafx runs all five dedicated
cards. All six local CDs reached game code with audio. The checks cover
startup and short runs. Sustained recording is unverified.

## Models

NEC and Hudson released the PC Engine on 30 October 1987. Select the machine
with `model`. Except for the region input and the LCD flag, the differences
below describe the physical machines. Analogue connectors, LCD response,
battery consumption and case-specific expansion restrictions are unverified.

| Model | Setting | Differences |
|---|---|---|
| PC Engine | PCE | Japanese RF console |
| TurboGrafx-16 | TG16 | US case and region input, 1989 |
| PC Engine Shuttle | Shuttle | Revised case without the standard expansion port |
| CoreGrafx | CoreGrafx | Composite output |
| CoreGrafx II | CoreGrafxII | Revised colours and case |
| SuperGrafx | SGX | 32K work RAM, two HuC6270s and HuC6202 priority controller |
| PC Engine GT | GT | Japanese handheld LCD |
| TurboExpress | Express | US handheld LCD |
| PC Engine LT | LT | Built-in folding LCD |
| PC Engine with CD-ROM² | PCECD | External drive and Japanese System Card |
| TurboGrafx-CD | TGCD | US drive and System Card |
| Super CD-ROM² | SCD | System Card 3.0 and 192K additional RAM |
| PC Engine Duo | Duo | Combined console, drive and Super System Card |
| Duo-R | DuoR | Revised Japanese integrated unit |
| Duo-RX | DuoRX | Six-button pad by default |
| TurboDuo | TurboDuo | US integrated unit |
| LaserActive with NEC's module (Japan) | LaserActiveJP | Pioneer's LaserDisc player with the PAC-N1 or PCE-LP1, 1993 |
| LaserActive with NEC's module (America) | LaserActive | The same with the PAC-N10 |

## Inserting a game

Use the cartridge slot for a .pce, .sgx or .bin file. Inserting one powers on the
console. A 512-byte copier header is discarded. The loader compares the reset
vector and first instruction in both bit orders. An ambiguous dump retains
its original order. With `detect_region` enabled, the SHA-1 of a recognised
US image selects the US input bit. Disable it to force the model setting.
Unknown US releases may need TG16 selected explicitly.

The five dedicated SuperGrafx games are identified by SHA-1. The .sgx
extension also selects the extra hardware. Each VDC has independent VRAM,
SATB and IRQ flags. The HuC6202 routes the ST instructions and combines
the two index lines using two window boundaries and four priority nibbles.
The window origin follows ares. BizHawk uses a frame-wide priority instead.

384K cards select a mirrored 256K chip below $80000 and a repeated 128K
chip above. Street Fighter II′ maps one of four 512K banks by writing
$1FF0–$1FF3. The two Populous dumps have 32K of RAM at $80000. Tennokoe
Bank decodes 8K there and uses a provisional unlock write in bank $F0000.
The host save holds the two boards' battery contents separately.

Player 1 uses the arrows, X and Z for I and II, Backspace for Select and
Return for Run. Both players have gamepad bindings. Select TurboTap to
scan five pads. The six-button setting alternates the normal and extra
button groups. The mouse setting uses relative Mouse X and Mouse Y and
the left and right buttons. Hold a turbo control for repeated presses.

The Memory Base 128 setting puts NEC's 128K box between port and pads
([its protocol](../src/devices/storage/memory_card/memory_base/README.md)). It
answers in the pads' place once the lines have carried the byte A8. Its
memory follows the cards' and the drive's in the host save, and stays there
while the box is out. *Nobunaga no Yabou: Bushou Fuuunroku* formats it and then
counts 11 places in it; *Tadaima Yuusha Boshuu-chuu* recognises it.

## Discs and firmware

Insert a CHD, cue sheet with its BINARY or WAVE tracks, or a data-only ISO
in slot 1 (`cd`). An ISO lacks the audio tracks. The original console can
attach the drive on insertion. Shuttle, GT and TurboExpress lack the slot.
The host loading script holds P1 Run for 12 frames after 150 frames.
For a US drive choose TGCD or TurboDuo. The firmware directory must contain
a corresponding System Card. The automatic choice uses the newest matching
regional card up to 2.1 on an original drive and 3.0 on Super and Duo models.
Override `system_card` for a particular version. The HuCard option uses
slot 0 for the diagnostic. No firmware is compiled in.

| Setting | Firmware | SHA-1 |
|---|---|---|
| `pcengine.jp30` | Super System Card 3.0 (Japan) | `79f5ff55dd10187c7fd7b8daab0b3ffbd1f56a2c` |
| `pcengine.us30` | Super System Card 3.0 (US) | `d02611d99921986147c753df14c7349b31d71950` |
| `pcengine.jp21` | System Card 2.1 (Japan) | `88da02e2503f7c32810f5d93a34849d470742b6d` |
| `pcengine.jp20` | System Card 2.0 (Japan) | `f92ea593c8a935f58f8e1c3b2fc730951ec4fa71` |
| `pcengine.us20` | System Card 2.0 (US) | `2bea3dac98f84b2f2f469fa77ea720b8770d598d` |
| `pcengine.jp10` | System Card 1.0 (Japan) | `a39a66da7de6ba94ab84d04eef7afeec7d4ee66a` |
| `pcengine.express` | Games Express CD Card | `014881a959e045e00f4db8f52955200865d40280` |

The drive answers through Vitrine's ScsiBusTarget and CdImage. READ(6)
transfers one sector per 75th of a second. Commands D8, D9, DA, DD and DE
control audio and report disc position and track information. Audio sectors
supply 44.1 kHz stereo. The MSM5205 reads high nibbles first at 32 kHz
divided by 1–16. The fader operates on CD audio or ADPCM. The interface
has 64K of CD RAM, 64K of ADPCM RAM and 2K of battery RAM at bank F7.
Reading $1803 locks the battery RAM and writing bit 7 at $1807 unlocks it.
The drive's current block and audio sector, pending acknowledgements,
DMA bytes and decoder state are saved.

For Arcade Card discs set `arcade=Duo` on a Super or Duo model, or
`arcade=Pro` on the original drive with 3.0 firmware. Four ports and
banks $40–$43 access the same 2 MB. Negative rotations follow MAME
pce_acard.cpp, where a count of 15 rotates right by one. The local
ares implementation rotates left in this case. The Super Card reports
its memory at $18C7 and the integrated Duo at $18C3, following ares.
BizHawk reports zero at $18C3. Automatic ACK and ADPCM RAM latency use
the ares estimate of twenty interface clocks, about 47 master clocks.
Mechanical seek time, exact bus delays and analogue mix levels remain
approximate.

## LaserActive

Pioneer's LaserActive with NEC's module is a Duo whose drive also turns LaserDiscs. It has a boot ROM of 512K of its own
(`pcengine.laseractive_jp`, `pcengine.laseractive`), and starts at the player's screen. Slot 1 takes `.mmi` images of
LaserDiscs as well as CDs. "Disc Side" turns the disc. The player is the one that Sega's module uses
(`src/devices/storage/optical/laserdisc/README.md`); its registers are at $1920 to $195F.

* The console's picture lies before the disc's with four faders: sprites, background, the backdrop where a picture is, and
  what is outside it. Lines in burst mode count as outside. Sega's module has two of these.
* Where the two pictures meet was found by eye by ares's authors (e4500a5579): 1,176 master clocks of a line go on the
  disc's 910 dots from the 118th, and the disc's lines are three earlier.
* The CD unit's fader comes before the player's mixing of the disc's digital and analogue sounds.
* The test ROM `laser.asm` has the player go to pictures, stop, step and obey the disc, with our own LaserDisc.

## Timing and decisions

The 21,477,270 Hz master clock drives the CPU at one third or one twelfth,
the PSG sequencer at one sixth and the video dots at one quarter, one third
or one half. A line lasts 1,365 master clocks and a frame 262 or 263 lines.
The 1,128 by 242 buffer has a 4:3 display aspect. One sample per master
clock lets consecutive lines use different dot clocks. The VDC draws a
line at display start and the VCE colours it at line end. Mid-line changes
and sprite starvation still need work. The DMA rate is provisional.

Hudson's HuC6280 Hardware and Software Manuals, PSG Manual and HuC6270
and HuC6260 manuals are the primary references. The sources are original
C++; where the manuals are silent they follow ares (620acad1fa, ISC), BizHawk
(b30494f03b, MIT) and MAME (db241df3f0, BSD-3-Clause). The device READMEs give the details.

* Hudson's software manual specifies three extra cycles after SET for
  the affected ALU instructions. The ares immediate path appears to add two.
* The timer ticks every 3,072 clocks. Battle Royale polls a zero-reload
  counter at $E2F3. BizHawk's HuC6280.ReadTimerValue describes a short
  interval when the borrow is visible before the interrupt.
* H7-4 says cancelled VRAM DMA produces no completion flag. H7-12 arms
  SATB on a high byte write. The local ares implementation signals on
  cancellation and accepts either byte. Here the manual takes precedence.
* H6-3 lists only divide by four and three. The faster setting and the
  extra line follow ares and BizHawk. The PSG manual P8-6 permits audible
  channel 2 during modulation. Noise feedback taps follow MAME c6280.cpp.

## Checks

The test card assembles with
`python tools/testrom/asm.py tests/roms/pcengine/pcengine.asm tests/roms/pcengine/pcengine.bin --size 0x2000`.
It draws a cyan and violet lattice and an amber sprite. Run changes the
background. It records timer, raster, controller and block move results in
work RAM. The SuperGrafx diagnostic draws red and green bars crossing in
the middle. The System Card diagnostic turns green for an empty drive
returning CHECK CONDITION. All ten cases passed `vitrine-cli test-rom tests/roms/pcengine`.
The CPU and core filters include a 256-encoding matrix, video DMA, PSG,
pad, board, local software and mid-transfer replay checks.

On this shared Windows machine the debug CLI measured **59 fps** over 600
frames of Bomberman ’94. A second run after the CD and raster changes took
13.93 seconds including startup and WAV output (**43 fps**). The stereo WAV
had 481,395 sample frames at 48 kHz
(10.029 s). The initial sweep ran 325 Japanese and 98 US files, including
alternate dumps and System Cards, for 300 or 600 frames with repeated Run.
All CLI runs exited successfully. All pictures were inspected. 97 uncertain
cases were sampled again at frames 161, 442 and 720. These are startup checks.

| Software | Observation |
|---|---|
| Street Fighter II′ | Character selection and fight |
| Populous, both dumps | Isometric landscape |
| Tennokoe Bank | Title, then reports absent backup unit |
| Bonk's Adventure | Stage 1-1 |
| After Burner II | Flight over the sea |
| Out Run | Music selection, driving still to verify |
| Bomberman ’94 with tap | Area map, five-player play still to verify |
| Bomberman Users Battle | Requests tap when run without one |
| Dungeon Explorer | Player selection |
| Final Soldier, both dumps | Scrolling playfield |
| R-Type, Japanese parts and US | Ship and playfield |
| 1941 | Aircraft over clouds |
| Aldynes | Stage 1 |
| Battle Ace | Cockpit view |
| Daimakaimura | Castle courtyard |
| Granzort | Side-scrolling stage |
| Shingen | Title at frame 1200 without Run |
| Battle Royale | Initially black, wrestling demo after timer fix |
| Susanoo Densetsu | Start and Continue menu at frame 600 and illustrated dialogue at 2100 after raster fix |
| 1943 Kai | Complete title over the sea at frame 900 and plane at 1200 on standard hardware |
| Monster Lair, TGCD | Title then beach stage, health and lives visible after raster fix |
| Ys Book 1 and 2, TGCD | Mountain logo then Beginning and Continue menu by frame 3000, sound from about 24 seconds |
| Gate of Thunder, Duo | Title with ship and audio |
| Dracula X, SCD | Konami logo, opening subtitles and audio |
| Strider Hiryuu, Duo-R with Arcade Card Duo | Opening and options, audio, six frames dropped by the 3001-frame dump during timing changes |
| Garou Densetsu 2, PCECD with Arcade Card Pro | Level selection and audio |

## Raster timing check

The VDC raster comparison counter keeps running through vertical sync.
Monster Lair sets VPR to $0F02 and RCR to $013F. Counting from $40 on
line 19 reaches $013F on line 12 of the next 262-line frame. Resetting
the counter at sync lost the interrupt and displayed tile data in place
of the status bar. This case has a regression test.

## Open items

In the issue tracker, under [`core: pcengine`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+pcengine%22).
