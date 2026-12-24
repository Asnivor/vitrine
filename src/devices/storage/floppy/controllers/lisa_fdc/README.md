<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# The Lisa's disk controller

`LisaDiskController`: a 6504 at 2 MHz with 4 KB of ROM and 1 KB of battery-backed memory. The 68000 sees the memory,
puts an order in it, and is interrupted when the order has been carried out. The machine's parameter memory is the
last half of it. The controller's program finds and measures everything on the drive for itself, so this is the real
ROM on a model of the parts around it, not a model of its behaviour.

| Board | Machines | ROM | Around the 6504 |
|---|---|---|---|
| `kIwm` | Lisa 2/10, Macintosh XL | 341-0281 (400K), 341-8003 (800K) | An IWM at 8 MHz, and a pulse-width register for the drive's speed |
| `kTwiggy` | Lisa 1 | 341-0138 | The Disk II's sequencer in discrete parts at 4 MHz with the PROM 341-0172, and two `TwiggyDrive`s, each with an enable line and a motor line that clocks its speed in |
| `kLisaLite` | Lisa 2, 2/5 | 341-0290 | The same board as the Lisa 1's, and the Lisa Lite adapter, which takes the drive's speed a bit at a time and turns the SEL line over |

## Origin

The memory maps and the scale of the speed come from MAME's `src/mame/apple/lisafdc.cpp` (BSD-3-Clause, Olivier
Galibert; `licenses/MAME-lisa-BSD-3-Clause.txt`), which has the IWM board working and leaves the reading of the other
one out. The rest is from Apple's schematics (050-4033) and the listing of the controller's program, and for the
adapter from its ROM. The order of the PROM's address lines is that of the Disk II's own PROM as it comes off the
chip.

On the boards with a sequencer the data register is on the bus at every even address, as on the Disk II. The Lisa 1's
program ends a write by reading 040A, which gives it the write-protect switch's bits, and reports them as the result.

The controller takes the shared memory away from the 68000 while it is busy with a disk (DIS, 0818/0819 or 0418/0419;
Apple's *Lisa Hardware Manual*, 1982, 6.2.2): `locked()`. The machine gives the 68000 no answer then.

## Not modelled

The line that stops the speed's counter. The other boards' drive is a `Sony35Drive`.

## Tests

`tests/lisa_fdc_tests.cpp` runs small programs on both boards. With the real ROMs, the Lisa's tests
(`cores/lisa/tests`) start its software from floppy disks.
