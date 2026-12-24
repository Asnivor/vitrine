# Bally Astrocade

Core id `astrocade`: the Bally Professional Arcade, a games console of 1978 with a keypad, two built in games and a BASIC on
cartridge, sold as the Astrocade from 1981.

## 1. Status

Working: its cartridges and both kinds of BASIC tape run. What is here:
- **Models.** The console under its three names, each with its own version of the ROM.
- **Picture.** 160 x 102 dots in four colours at a time, of 256, with the left and right halves in colours of their own, the
  screen interrupt at a chosen line, and changes in the middle of a line.
- **The magic functions** that shift, rotate, mirror, expand and merge what is written to the picture.
- **Sound.** The I/O chip's three tones, vibrato and noise.
- **Controls.** The keypad and four hand controls, each with a stick, a trigger and a knob.
- **Cartridges.** Up to 8K, the banked ones of 256K and 512K, and AstroBASIC's with its cassette socket.
- **Memory boxes.** Blue RAM, Viper System 1, Lil' White RAM and the R&L 64K board.
- **Tape.** The Audio Interface's 300 baud and AstroBASIC's 2000 baud; `.prg`, WAV and CSW; recording.
- **Services.** Memory domains, registers, Z80 disassembler, tracer and hooks, on-screen keypad, tape panel.

## 2. The machines

| `model` | |
|---|---|
| `arcade` | Bally Professional Arcade; its ROM is the Astrocade's too |
| `home-library` | Bally Home Library Computer |
| `computer-system` | Bally Computer System |

All have the same hardware: a Z80, 8K of ROM and 4K of RAM, which holds the picture and leaves a program what the picture
doesn't use.

## 3. The hardware as emulated

- **Clock.** The dot clock is 7.159 MHz, half of the crystal's. The Z80 takes a quarter of it, 1.79 MHz. A frame lasts 1/60.05
  second.
- **Memory.** ROM at &0000, the cartridge at &2000, the RAM at &4000 and the expansion connector from &5000. A write below
  &4000 goes to the RAM &4000 above it by way of the magic functions.
- **Waits.** A RAM access takes one cycle more, and another while the picture fetches.
- **Data and Address chips.** `src/devices/video/astrocade/`: the picture, the magic functions, the interrupts and the light
  pen.
- **I/O chip.** `src/devices/sound/astrocade_io/`: the sound, and the keypad and hand controls read through its ports.
- **Audio Interface.** The 300 baud box plugs into the third hand control's socket and the light pen's input. It is always
  there when a tape is in the slot.
- **AstroBASIC's cassette socket.** Reads of &3800 and &3C00 move the output and return the input.
- **Blue RAM.** Its INS8154 is at ports &80 to &FF, with a cassette socket of its own.

## 4. Firmware

All local only: no permission to redistribute has been found. The ids, sizes and SHA-1s are in [firmware.md](firmware.md).

## 5. Controls

The keypad's buttons carry its own legends: `Key C`, `Key CE`, `Key 7`. On the host, the digits, `=`, `-`, `.` and `/` are
themselves, `C` is Enter, `CE` is E, `%` is \, `MR`, `MS` and `CH` are R, S and H, and the arrows are PageUp and PageDown.

BASIC's overlay gives each key more meanings, all printed on the on-screen keypad. Alone a key types a figure or a sign.
After the green, red or blue key (`CE`, `0` and `.`) it types one of three characters. After `=` ("WORDS") it types a
keyword:

| Row | Keywords, from the left |
|---|---|
| `C` ↑ ↓ `%` | none, none, RUN, LIST |
| `MR` `MS` `CH` `÷` | FOR, TO, STEP, NEXT |
| `7` `8` `9` `×` | GOSUB, RETURN, RND, IF |
| `4` `5` `6` `-` | CLEAR, LINE, BOX, GOTO |
| `1` `2` `3` `+` | none, INPUT, none, PRINT |

`P1 Up`, `Down`, `Left`, `Right` and `Trigger` are the first hand control, and `P1 Knob` its knob, which `P1 Knob Left` and
`P1 Knob Right` turn too. There are four. `Protect Expansion RAM` is the switch on a memory box: a program copied there then
runs as a cartridge would. Then the tape's six buttons, `Reset` and `Power`.

## 6. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `model` | sync | `arcade` | |
| `ram` | sync | `none` | `blue-4k`, `blue-16k`, `blue-32k`, `viper` (16K), `white` (32K), `rl64` (44K of its 64K) |
| `volume` | cosmetic | 60 | |

## 7. Media

| Slot | Files |
|---|---|
| Cartridge | `.bin`, `.rom` |
| Cassette | `.prg` (a Bally BASIC program), `.wav`, `.csw` |

A cartridge starts by itself or adds its name to the menu, where the keypad chooses.

A tape needs a BASIC cartridge: *Bally BASIC* reads 300 baud tapes and `.prg` files, *AstroBASIC* 2000 baud ones.
1. Put the cartridge in and choose BASIC.
2. Type `:INPUT` and GO: blue, `+` for the colon as the overlay shows, then `=`, `2` and, once the word is printed, `C`.
3. Press Play. Most `.prg` files end with `:RETURN;RUN` and most 2000 baud tapes start by themselves; after any other type RUN and GO.

The shelf and `--game` do all of that: they put in *Bally BASIC* for a `.prg` file or a recording with "300 baud" in its name, else
*AstroBASIC*, if the firmware folder has them. BASIC knows its words only by the WORDS key, so text typed by Vitrine presses that for them.

The media tool lists a `.prg` as BASIC text.

## 8. Checked with

All 100 cartridges of MAME's software list were started, and some thirty played into: among them *Galaxian*, *The Incredible
Wizard*, *Muncher*, *Treasure Cove*, *Cosmic Raiders*, *Solar Conqueror*, *Space Fortress*, *Amazing Maze*, *Space Invaders*
and *Seawolf*. Exceptions:
- *ICBM Attack* calls the ROM before it has set the stack, and starts only where there is RAM at the top of memory: with
  `ram` at `rl64`. Its prototype starts anywhere, with the second player's trigger.
- *Connect 4 / Simon* and *Outpost 19* ask for the cartridge to be changed while they run; that wasn't tried.

Tapes: with *AstroBASIC*, *Missile Defense*, *Castle Bally*, *Chicken*, *Life* and *Nam-Cap* at 2000 baud; with *Bally
BASIC*, *Life* and *Diamonds* as `.prg` files and *Arabic Language Quiz* as a 300 baud recording. In these a character in a
few hundred came out as `?`: an interrupt for the tape was lost when the picture's came with it. Both now wait their turn.

By reading only: the keyword table against the ROM's, and 618 of TOSEC's 735 `.prg` files known by their lines.

Speed: 11 to 15 times the machine's.

Tests: `[astrocade]` (`src/cores/astrocade/tests/`), those marked "(local)" with the firmware, `[astrocade_video]`,
`[astrocade_sound]` and `[bally_prg]`.

Our own test ROM, `tests/roms/astrocade/`, runs without anyone's firmware (`[testrom]`):
the memory boxes, the split picture's colours, the three voices and noise, the interrupt loops, the keypad and hand controls.

## 9. Not done

- **The ZGRASS keyboard** and the add-ons with a processor of their own.
- **The light pen** as a pen: only its input is there, for the tape.
- **The upper 20K of the R&L board**, which needs its own bank switch.

## 10. References

- *Nutting Manual* (Dave Nutting Associates) and the *Bally Professional Arcade service manual*: the chips, ports and waits.
- MAME `src/mame/bally/astrocde.cpp`, `astrohome.cpp` and `src/devices/bus/astrocde/` (BSD-3-Clause; Nicola Salmoria, Mike
  Coates, Frank Palazzolo, Aaron Giles, Dirk Best, Fabio Priuli): what those leave out, and the keypad's legends.
- TOSEC's collection: the layout and timing of `.prg` files.
