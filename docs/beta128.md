<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# The Beta 128 disk interface on the 48K, 128 and +2

Technology Research's Beta 128 (1987) gave the Spectrum TR-DOS, the disk system of the Pentagon,
Scorpion and most Russian clones. The Pentagon and Scorpion models have it built in. Since
2026-11-02 the 48K, 128 and +2 can have it fitted too.

## Using it

- **Setting:** the sync setting "Disk interface", choice "Beta 128 (TR-DOS)".
- **Firmware:** `zx.romtrdos`, the Pentagon's TR-DOS ROM (6.04 in the local set).
- **The drive:** the "Beta 128 disk drive" setting chooses 3.5" or 5.25", as on the Pentagon.
- **Disks:** the "Disk" slot takes TRD and SCL images (and the flux formats).
- **Starting TR-DOS:** `RANDOMIZE USR 15616` (&3D00), as on a real one. TR-DOS shows its title and
  the `A>` prompt. Its `RUN` runs `boot`, and `RUN "name"` runs a named program.
- A written disk is saved back as a TRD (decision 20).
- **With other interfaces:**
  - The Interface 1 can be fitted alongside. Their ports don't overlap: the Beta's answer only while
    TR-DOS is paged in, and the Interface 1 answers only ports with A3 or A4 low.
  - The +D and DISCiPLE can't, because they take the same setting.

## The hardware, as built (`machine/spectrum_base.*`)

- **Paging, as on the Pentagon:**
  - An opcode fetch from &3D00-&3DFF pages the 16K TR-DOS ROM in over &0000-&3FFF. On a 128 or +2
    this happens only while the 48 BASIC ROM is selected.
  - An opcode fetch from RAM (&4000 up) pages it out. TR-DOS calls the Spectrum's ROM through a
    `RET` in RAM, as on the real interface.
- **Controller:** the Pentagon's `BetaDisk` (a WD1793, reading and writing at the drive's own speed, and the system register at &FF). Its ports
  (&1F, &3F, &5F, &7F, &FF) answer only while TR-DOS is paged in.
- **Reset:** the interface starts paged out (the Pentagon's /RESET starts it in TR-DOS; this one
  doesn't).
- **The magic button** (the "Snapshot Button" control, under "Disk Interface"): it holds the NMI, and
  the NMI pages TR-DOS in as the CPU takes it (Fuse's `z80_nmi`), so it runs TR-DOS's &0066.
  - TR-DOS 6.04's handler (&0830) saves the registers on the stack, then the 48K from &4000 to drive
    A as `@` (CODE; on a 128K machine also bank 7 as `@7` and 256 bytes as `@8`), and goes back to
    the `A>` prompt.
  - TR-DOS must have started first. The handler calls the Spectrum's ROM through the `RET` TR-DOS
    puts at &5CC2; before TR-DOS has run, that is BASIC's memory, and the machine runs off into it
    (on the 48K, its ROM's NMI at &0066 then resets it). The real interface does the same.
  - **The Pentagon** has the same button, and **the Scorpion** its own: there the NMI pages in ROM 2
    through &1FFD (as Fuse), the Shadow service monitor, whose "0. Continue program" goes back.

## Tests (`src/cores/zxspectrum/tests/beta128_tests.cpp`)

- **On a 48K:** `RANDOMIZE USR 15616` starts TR-DOS 6.04 ("* TR-DOS Ver 6.04 *", the `A>` prompt).
  `RUN "F.D.M."` then runs TOSEC's 1st Division Manager (Code Masters, an SCL) to its loading
  screen.
- **On a 128:** from 128 BASIC, `randomize usr 15616` starts TR-DOS. 128 BASIC runs USR through the
  48 BASIC ROM, so the fetch at &3D00 pages TR-DOS in.
- **The magic button:** on a 48K at the TR-DOS prompt, it saves `@` (49,152 bytes) to the disk and
  comes back to `A>`; on the Pentagon, from its menu's TR-DOS, `@`, `@7` and `@8`. The files are read
  from the disk panel's catalogue. The Scorpion's opens its service monitor and continues
  (`scorpion_tests.cpp`).
- **Determinism** with the interface fitted.

The ROM and disk are local, in `tests/data/local`.
