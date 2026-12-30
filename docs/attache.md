<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Otrona Attache

A portable computer for CP/M of 1982, the size of a lunch box, with a green 5.5-inch tube: core id `attache`. What it
shares with the Osborne and the Kaypro is in `src/cores/cpm/`.

## 1. Status

Seen to work with ROM H and Otrona's CP/M 2.2.5 (2026-12-25): the system starts by itself, `DIR`, `STAT`, `TIME`,
`CHARTON`'s bar chart in graphics, `MUSIC`, printing, and the ROM's own tests of the display's memories, the battery's
memory, the clock, the memory map and the RAM.

## 2. The machine

A Z80A at 4 MHz, 64K, 4K of ROM, a CRT 5027 with 80 columns by 24, 320 by 240 dots that can lie under the text, an
AY-3-8912, a clock and 64 half bytes of memory on a battery, two drives of 360K and two serial ports. The later Attache 8:16
adds an 8086; it isn't modelled.

## 3. The hardware, as emulated

- **Memory:** eight blocks of 8K. Port FF says which one lies where. The place comes from the upper three bits of the port's
  address, as the ROM's own test of the map needs; MAME takes them from the data, which is the same for `OUT (n),A` alone.
- **The display:** port EE chooses a row and one of the memories (characters, attributes, five planes of graphics) or a
  register of the CRT 5027, and port FE reads and writes it, with the column in the port's upper address.
- **Attributes:** bright, reversed, wide, underlined, raised, lowered and struck through. The dump of the attribute PROM
  (U413) says which line of a character is shown on each: raising and lowering are by one line, and the lines are the
  character ROM's last row, which is full. MAME squeezes the letters to half their height instead.
- **The PIO:** port B says what port A is for: the sound chip, the clock, the battery's memory, or a latch with the motors,
  the graphics and the ROM. The keyboard's data and clock are on it too.
- **The clock:** the ROM and the BIOS try which of two clock chips is fitted, whose read and write are on opposite lines.
  Ours is the MSM5832 of the schematics.
- **The disks:** a uPD765A with a DMA controller, whose interrupt is the CTC's fourth channel.
- **The keyboard:** its data line says that a key waits, and nine pulses of a clock read its number. A key that is
  held is told of again after half a second and then about eight times a second. The keyboard's counter (a 4040) sets these
  two times in a ratio of 4 to 1; a knob at the back sets both, and ours stands where the manuals' half second comes out.
  While a key is down the scan stands still, so a second one waits until the first is let go.
- **The picture's brightness** (five bits of the latch) isn't modelled, nor the attributes' two spare bits.

## 4. Controls

The keys by their legends, `Reset` and `Power`. LOCK gives capitals until it is pressed again. Shift on 6 to 9 and 0 is
`&`, `*`, `(`, `)` and `^`, as on the machine. The on-screen keyboard (shape `attache`) wasn't checked with a photograph.
Without a disk the ROM is a terminal; Ctrl and LINE FEED enter its monitor, where `U` and Return run all its tests.

## 5. Settings

| Setting | Kind | What it does |
|---|---|---|
| `rom` | sync | the ROM's revision: H, G or F |
| `printer` | sync | a printer on the printer port (the BIOS's choice until `PORTS` changes it), the communications port, or none |
| `clock_start` | sync | the clock's first moment. It keeps the time that `TIME` sets until the machine is started again |
| `phosphor` | cosmetic | green, white or amber |
| `sound_volume` | cosmetic | the sound chip |

The battery's memory is kept between runs. A new one says that the clock has been set, since it has: `TIME` looks for
0Eh and 05h in its cells 3 and 4, and says "CLOCK NOT SET" without them.

## 6. Media

Two disk drives, for IMD, Teledisk (TD0), DSK and Extended DSK, HFE and SCP, and for IMG files of the sectors alone
(ten sectors of 512 bytes a track, the first side's 40 tracks and then the second's). A system disk starts by itself.

A `.com` file gets a disk of its own. Put a system disk in drive A and the program in drive B, then type `B:` and its name.

## 7. Firmware

Local only; the SHA-1s are in [firmware.md](firmware.md#otrona-attache-attache). MAME's set is `attache`.

## 8. References

- MAME `src/mame/otrona/attache.cpp` (BSD-3-Clause, Barry Rodewald). Notices in `THIRD-PARTY-NOTICES.md`.
- The listing of the start-up ROM, which we disassembled.

## 9. Notes

- `SQ.COM` on MAME's system disk is blank in the dump.

## Open items

In the issue tracker, under [`core: attache`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+attache%22).
