# VTech CreatiVision and Laser 2001

All nine machines boot with local firmware. Use the **Cartridge** slot for a console game or BASIC.
The Laser 2001 and Salora Manager start in BASIC without a cartridge. Console and Laser BASIC
can save programs on cassette and on disk and read them back.

## Models and firmware

Select `crvision` in the launcher. The `model` sync setting selects the board and firmware.
The ROMs are user-supplied dumps from the local MAME sets. Only the selected model's files are needed.
The firmware manager recognises them by SHA-1.

| Model values | Video | Firmware file | SHA-1 |
| --- | --- | --- | --- |
| `crvision` (default), `mk2`, `wizzard` | PAL | crvision_crvision.u20 | 5ac620c529e4965efb5560fe824854a44c983757 |
| `japan` | NTSC | crvision_crvision.u20 | 5ac620c529e4965efb5560fe824854a44c983757 |
| `funvision`, `rameses`, `vz2000` | PAL | crvision_fnvision_funboot.rom | c280b20c8074ba9abb4be4338b538361dfae517f |
| `laser2001` | PAL | lasr2001_laser2001.rom | c12e098c14ac0724869053df2b63277a3e413802 |
| `manager` (first half) | PAL | manager_01 | cd14ee74e787d24b76c166de484dae24206e219b |
| `manager` (second half) | PAL | manager_23 | 467f5bcd62d0b4117c443e13373df8f3c45df7b2 |

## Hardware and timing

The NMOS 6502 and SN76489A share a 2 MHz clock on the consoles and 17.734470 MHz divided by nine
on the computers. The MC6821 strobes the sound chip on CB2, with READY on CB1. Its four channels feed
StereoSynth. The TMS9929A (PAL) or TMS9918A (Japan) runs independently and signals IRQ directly.
One dot takes two periods of the 10.738635 MHz crystal. Each line has 342 dots, with 313 or 262 lines
per frame. The shared CRT monitor keeps the borders and produces two rows per scanline for a 4:3 TV.

| 6502 address | Console | Laser and Manager |
| --- | --- | --- |
| $0000-$0FFF | 1 KB RAM repeated four times | Same |
| $1000-$1FFF | MC6821 data and control registers, mirrored | Same, with optional disk interface |
| $2000-$2FFF | VDP data and status reads | Same, partly overlaid by Laser DOS |
| $3000-$3FFF | VDP data and control writes | Same |
| $4000-$BFFF | Two cartridge selects | 32 KB RAM with cartridge reads taking precedence |
| $C000-$FFFF | BIOS at $F800, printer data at $E800 and status/control at $E801 | 16 KB ROM including BASIC |

## Controls and media

- The two hand controllers form one keyboard. Use the on-screen keyboard or type letters and digits
  directly. Shift and the colon key (apostrophe on the host) produce the star in `PRINT 6*7`.
  F10 pulses Reset via NMI. Power restarts the board. Player 1 uses the arrows and Alt keys.
  Player 2 uses keypad 8, 2, 4, 6, 0 and decimal. The Laser and Manager keyboards have different
  punctuation on the same contacts. Laser BASIC has its translation table at $E8A3.
- Insert a BIN, ROM or CV image in slot 0. The 4, 6, 8, 10, 12, 16 and 18 KB boards use MAME's
  chip order. Numbered parent chips in a software-list ZIP are joined in socket order. The two
  TOSEC Chopper Rescue dumps are reordered by digest. Flat 32 KB images occupy the whole window.
- Slot 1 takes WAV and CSW. Insert a blank tape, enter a program, type `CSAVE`, press Record Tape and
  then Return. Stop Tape finishes the CSW. Rewind with RTZ Tape. Type `CLOAD`, press Play Tape and
  Return, then `RUN` once loading finishes. The console motor is active with PA6 low. PA7 carries
  its signal, while the Laser reads inverted CA1 edges and drives CA2. The formats differ.
- On the computers slot 2 takes a sector image (IMG or DSK). Insert the Laser software list's
  `disk.zip` in slot 0 to enable the interface. Laser BASIC probes $1200 and jumps through $2FFE.
  The DOS ROM uses Disk II switches at $1120 and $1180, including $112C,X with X=$60 at $1375.
  For a new disk, `vitrine-cli media create laser2001` or the media tool makes an unformatted one. DOS looks for
  a program on it first and says `DISK I/O ERROR`; then type `FORMAT`, which is done within a minute.

## Decisions

Keep the crystal-derived refresh rate. A 600-frame PAL capture of Soccer contains 574174 stereo
samples at 48 kHz (11.962 seconds, about 50.16 Hz). Using exactly 50 Hz would change CPU timing.
Keep tape timing deterministic too. The `tape_speed` sync setting is a percentage. Zero selects
100 for the console and 107 for the computers. Laser BASIC at $F07E looks for a shorter pilot pulse
after printing LOADING PROGRAM. A nominal-speed recording missed this transition during testing.
At 107% it detected the A5 99 5A header. Recording always uses normal speed. The default
`accelerate_loaders` setting skips complete polling iterations at $7B3F in the 1983 BASIC
cartridge and $F10A on the Laser, keeping the counter and final edge phase.

## Verification

Run `vitrine_tests.exe "[crvision]"` with local firmware and media. The suite checks all nine
prompts and replay, cartridge mapping, typed arithmetic, real-time and accelerated CSW round trips,
and Sonic Invader audio and replay. Each round trip compares loaded program memory with the original,
lists the line and runs it on a fresh machine. The first five cases passed 167 assertions.

Visual checks covered all models, the answer 42, a BASIC quiz loaded from tape and 15 TOSEC
cartridges including Air Sea Attack, Astro Pinball, Auto Chase, Chopper Rescue, Crazy Chicky,
Deep Sea Adventure, Hapmon, Locomotive, Mouse Puzzle, Planet Defender, Police Jump, Soccer,
Sonic Invader, Tank Attack and Tennis. Soccer needed a longer run to reach the World Cup pitch.

## Notes

MAME's BSD-3-Clause `src/mame/vtech/crvision.cpp` (Wilbert Pol and Curt Coder) supplies the
board wiring and matrix. Fabio Priuli's BSD-3-Clause `src/devices/bus/crvision/rom.cpp` and
`slot.cpp` supply cartridge decoding. See [third-party notices](../THIRD-PARTY-NOTICES.md).
The disk overlay and timing were inferred from the Laser firmware and interface ROM.
Laser DOS uses 40 tracks of 14 physical 256-byte sectors, as seen in its format routine at
$17CD and $17F8. The shared Apple GCR codec handles those sectors with the DOS skew applied
by the ROM at $187C. On the supplied Kaarme image, DIR reads the disk but lists no files.
Track 17 is blank. A sector list survives on track 19, but a scratch copy with a reconstructed
directory entry has not yielded a playable game. On a new disk FORMAT, SAVE, DIR and LOAD work, and the
disk's file does so in another machine (the `[laserdos]` test). Two things make FORMAT work. A turn of the
disk is 45,000 cells, inferred from its loops: it writes about 45,400, of which the first 1,280 are a gap
for the end to run into, and on a longer turn it finds an old sector after its last one and gives up. And a
file of zeros is a disk without sectors: DOS takes the number of sectors a track from any disk that it can
read as it starts, and would take none from zeros. Expansion RAM boards and
intermediate 16-way joystick positions are unimplemented. The local collection
has no commercial cassette images. External recordings may need speed adjustment.
- **The Laser tape speed.** Laser BASIC loads its own CSAVE recording only with playback at 107% (the
  `tape_speed` default for the computers). On the real machine a recording loads at normal speed, so a
  timing or polarity difference between the recording (CA2) and playback (inverted CA1) paths is
  likely: find it and return the default to 100%. **Investigated 2026-12-21, cause not found; code
  left as it was.** The recording and playback paths check out: the CSW's pilot halves are 355 and
  391 CPU cycles, exactly what the ROM's loops at $E834/$E87B and the standard 6502 timings make
  (the high half carries the routine's return, the pilot loop's `CLC/DEX/BNE/JSR` and the next call's
  prologue); the CSW round trip reproduces 746.04 cycles a bit; the deck's T-state ratio cancels
  between recording and playing and matches the CPU rate. CA1 polarity and edge selection, CSW
  rounding, interrupts (I=1 during the load), the VDP's access slots (the print's VRAM read returns
  the real byte), the motor line and the Play/Return lead order make no difference. What remains is
  the phase of `$F07E`'s first `$F108` after LOADING PROGRAM: it takes the leftover CA1 flag set
  during the print, so its `Y` is a partial pulse whose size depends only on the chain from the
  last synced pilot edge (about 3405 CPU cycles: `$E84F`'s 143 cycles, the print's 3177 cycles and
  the small epilogues) modulo the pilot period (746). At nominal speed that leaves 182 cycles after
  `$E865`'s delay, Y=20, against a pilot of Y=28/29, so `$F084` sees a rise of exactly 8, restarts,
  stores the long bit that is the marker's 1 and A5's bit 7 in a row, and then reads from A5 bit 4
  as `$2C`; the sliding read never recovers. Both the Laser and Salora Manager ROMs (period 970
  there, Y=36 against a pilot of 40/41) fail the same way in this core. Every instruction in the
  chain and the print matches the 6502 datasheet, so a faithful 6502 model gives this phase at
  100%; it only lands in the loader's other accepted window at about 95% or 104-107% tape speed.
  This matches MAME's note that the Manager "can load its own recordings if you try a few times".

## Open items

In the issue tracker, under [`core: crvision`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+crvision%22).
