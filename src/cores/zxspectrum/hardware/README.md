<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# What is connected to a Spectrum

Its keyboard and tape deck, and the interfaces that were sold for it.

| File | What it is |
|---|---|
| `input.h` | the keyboard's matrix and the joysticks |
| `keyboards.*` | each model's keyboard, key for key, for the on-screen one |
| `datacorder.*` | the tape connection: EAR, MIC, and the tape started and stopped by itself |
| `flash_load.*` | flash loading: a standard block put in memory at once |
| `loader_accel.*` | faster loading for other loaders, by passing over their wait for the next edge |
| `disk_controllers.*` | a floppy interface with its drive: the +3's, the Beta 128 and others |
| `mgt_interfaces.*` | the DISCiPLE and +D, the Opus Discovery and the Didaktik 80 |
| `interface1.*` | Sinclair's Interface 1 and its Microdrives |
| `hc_disk.*` | the disk interface of ICE Felix's HCs |
| `cobra_disk.*` | the CoBra's floppy board |
| `multiface.*` | Romantic Robot's Multiface One, 128 and 3 |
| `currah.*` | Currah's MicroSpeech |
| `zxc_cartridge.*` | Paul Farrow's banked cartridges for the Interface 2 |
| `timex_dock.*` | Timex Command Cartridges |

The table in [the core's README](../README.md) says what each was ported from.
