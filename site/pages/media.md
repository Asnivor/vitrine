<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Tapes, disks and other media

The **Media** menu shows every drive, tape deck and cartridge slot that the machine has. You can put several files into one of them, which is how you load a game that came on two tapes or four disks. When the game asks for the next disk, choose it from the machine's menu.

Each machine's page on this site lists the file types it accepts, and [Formats](../formats.html) lists them all together.

## Automatic loading

If you use **Run**, drop a file on the start screen, or start a game from the Games list, Vitrine types the loading command and starts the tape for you. Pressing any of the machine's keys stops it, in case you want to take over. You can turn this off with **Start a shelf game by itself** in **Settings > Vitrine**.

## Tapes

Tapes play through the machine's own loading routines, so fast loaders and loading screens work as they used to. The panel at the side lists what is on the tape, and clicking an entry winds the tape to it.

You don't have to sit through the loading. **Tape loading** is set to **Fast** to begin with, which runs the machine as fast as your computer can manage while the tape is playing. Change it to **Normal speed** if you want the full wait. The Spectrum and a few others have further options for this in their own menus.

On some machines you can also record: press **Record** on a blank tape and save from the machine as usual.

## Disks

Vitrine emulates the disk controller, so most copy-protected disks work if the image kept the protection. IPF, SCP, HFE, MFI and KryoFlux images do, and so do some of the formats particular to one system.

When a game saves to its disk, the change is kept in the running machine and in your saved states, and your file is left alone. If you want it written to the file, turn on **Write changed disks back to their files** in **Settings > Vitrine**.

## Saved games from other emulators

The Media menu has a slot for each memory that a console saves games to. Leave it empty and the console uses its own, which Vitrine keeps for you. To carry on
with a save from another emulator, insert its file. To take one with you, press **Save a copy**: the file goes into `userdata/cards`.

| Console | Files |
|---|---|
| PlayStation, PocketStation | whole cards (`.mcr`, `.mcd`, `.srm`, `.gme`, `.mem`, `.vgs`, `.vmp`) and single saves (`.mcs`, `.psx`, `.psv`) |
| Saturn | the console's memory (`.bkr`), the memory cartridge (`.bcr`), images with a byte before each (`.bin`, `.ram`, `.sav`), and single saves (`.bup`) |
| Mega-CD | the console's memory of 8K and the cartridge (`.brm`, `.srm`) |
| Visual Memory | the whole memory (`.vmu`, `.bin`, `.dcm`) and single files (`.dci`, `.vms`) |
| Neo Geo | the memory card of 2K |
| PC-FX | the console's memory of 32K, and the FX-BMP card of 128K |
| 3DO | the console's memory of 32K (`.srm`) |
| Tandy VIS | the memory card of 32K |

**New card** makes an empty card and puts it in. What a game saves goes straight into its file, so you can keep a card for each game, or use one for several.
Vitrine doesn't change a file that you brought along unless **Write changed disks back to their files** is on in **Settings > Vitrine**.

The [media tool](media-tool.html) lists the saves on the PlayStation's, the Saturn's, the Mega-CD's and the Visual Memory's, and copies them between files.

## Memory cards and hard disks

A few machines are of little use without a card or hard disk that has their system on it. The ZX Spectrum Next is one. Vitrine tells you when you start one of these without it.
