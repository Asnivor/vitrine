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
- **Controller:** the Pentagon's `BetaDisk` (a WD1793 and the system register at &FF). Its ports
  (&1F, &3F, &5F, &7F, &FF) answer only while TR-DOS is paged in.
- **Reset:** the interface starts paged out (the Pentagon's /RESET starts it in TR-DOS; this one
  doesn't).
- **Not modelled:** the Beta 128's "magic" (snapshot) button.

## Tests (`src/cores/zxspectrum/tests/beta128_tests.cpp`)

- **On a 48K:** `RANDOMIZE USR 15616` starts TR-DOS 6.04 ("* TR-DOS Ver 6.04 *", the `A>` prompt).
  `RUN "F.D.M."` then runs TOSEC's 1st Division Manager (Code Masters, an SCL) to its loading
  screen.
- **On a 128:** from 128 BASIC, `randomize usr 15616` starts TR-DOS. 128 BASIC runs USR through the
  48 BASIC ROM, so the fetch at &3D00 pages TR-DOS in.
- **Determinism** with the interface fitted.

The ROM and disk are local, in `tests/data/local`.
