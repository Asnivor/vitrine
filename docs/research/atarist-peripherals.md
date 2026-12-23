<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Atari ST: popular peripherals (research, 2026-12-22)

What ST owners plugged in, and what each would take in the `atarist` core ([atarist.md](../atarist.md)). This is
the research only: nothing here is decided until it moves into atarist.md, the [backlog](../backlog.md) or the
decisions log. Since then (2026-12-23) hard disks, memory upgrades, MIDI out, the printer and the
four-player adapter are done. Claims marked *unverified* need checking against a source before code depends on them.

## The references and their licences

| Source | Licence | Use |
|---|---|---|
| Hatari 2.6.1 (`gemdos.c`, `hdc.c`, `ncr5380.c`, `ide.c`, `midi.c`, `printer.c`, `rs232.c`, `joy.c`, `cart.c`) | GPL-2.0-or-later | Usable under GPL-3.0-or-later with its notice and `Derived from:` (already credited for the core) |
| MAME `atarist.cpp`, `st_cart.xml` (the diagnostic cartridges, The Ultimate Ripper) | BSD-3-Clause | Wiring and the cartridge software list |
| Munt (`mt32emu`, the Roland MT-32 and CM-32L) | LGPL-2.1-or-later | A candidate for an MT-32 on the MIDI port *(its licence to be confirmed per file before vendoring)* |

The ST already has in the core: both joystick ports (the mouse in port 0), drive B, the SC1224 and SM124 monitors, the
STE's enhanced ports, paddles and light pen registers, the Mega ST's clock and blitter.

## The peripherals, most used first

| Peripheral | What it was | What it would take |
|---|---|---|
| **Hard disks** (Atari SH204/SH205, Megafile 20/30/60, ICD and Supra host adapters) | ACSI drives on the DMA port; HDX or ICD's driver; the STE's TOS 1.62 waits for one at boot | The ACSI command set on the existing DMA chip (Hatari `hdc.c`); an image format (raw, or AHDI-partitioned); a driver on the image or in the boot sector |
| **A host folder as a drive** (no hardware: Hatari's GEMDOS drive) | How most emulator users install and run ST software | Trap GEMDOS calls for a drive letter and serve them from a host folder (Hatari `gemdos.c`). Sits beside backlog 35's Amiga WHD: question: one design for both |
| **MIDI** (built in: the ST's hallmark, with Cubase, Notator and MIDI-equipped games) | MIDI out to a Roland MT-32, CM-32L or a General MIDI module; many Sierra games and others play their music that way | The MIDI ACIA's bytes to a synthesiser in the core (Munt for the MT-32), or out to the host's MIDI. Determinism: the synth is listening only, like the jukebox's reverb |
| **MIDI Maze and other MIDI-ring games** | Up to 16 STs in a ring through their MIDI ports | Two (or more) machines linked byte for byte: the same multi-instance problem as the Amiga's null-modem link (backlog 18); solve once |
| **Four-player adapter** (Gauntlet II, Leatherneck) | Two more joysticks on the printer port | The parallel port's data lines read as two sticks *(the exact wiring unverified: check Hatari `joy.c`)*; controls appended after the existing ones |
| **The Jaguar pad on the STE** | The enhanced ports' full pad, keypad included | The core has the directions and buttons; the keypad's rows remain (atarist.md) |
| **Printers** (Atari SMM804 dot matrix on the parallel port; the SLM804 laser on the DMA port) | Printing from GEM programs | The parallel port to Vitrine's existing printer devices (text or a page image). The SLM804 renders in the ST's own memory: rare, leave |
| **RS-232 modem or null modem** | BBSes; two-player games over a cable | The MFP's USART bytes to a link, as MIDI |
| **Cartridges** (diagnostic cartridges, The Ultimate Ripper, Spectre GCR) | The 128K cartridge port at &FA0000 | A ROM image mapped there: simple. MAME's `st_cart.xml` lists the dumped ones. Spectre GCR (a Mac emulator) needs Apple ROMs: leave |
| **Sound samplers** (MicroDeal's Replay and Replay 16, the MV16) | Cartridge-port ADCs for sampling and replaying | Replay's playback through the cartridge port is used by some games for speech *(which games unverified)* |
| **Memory upgrades** (STFM to 2.5 or 4 MB) | Common for music and DTP users | The MMU already maps up to 4 MB on the Mega; offer the sizes on the STFM models |
| **The TV modulator** (the "M" in STFM) | Most home STFMs were played on a TV | A cosmetic display setting, as other cores offer (an RF or composite picture) |
| **Accelerators** (16 MHz boards, the PAK 68) | Rare in games | Leave |

## A suggested order

1. **The host-folder drive and ACSI hard disks**, designed together with the Amiga's WHD: volume (backlog 35).
2. **MIDI out**: an MT-32 (Munt, after a licence check) and General MIDI to the host, as listening-only output.
3. **STFM memory upgrades** and **the TV modulator look**: small.
4. **The four-player adapter** and **the Jaguar keypad**.
5. **Cartridges** from MAME's list, then the **parallel printer**.
6. **Machine links** (MIDI Maze, null modem) with the Amiga's null-modem link.
