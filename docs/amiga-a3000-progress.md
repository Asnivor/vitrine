<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Amiga 3000: progress

Working notes, removed when the machine is finished. Brief: the A3000 and A3000T on vAmiga's A3000 preset.

**Where things are**
- `tools/vamiga/vendor_vamiga.py`, `A3000_PATCHES`: the CPU's own clock (`vitrineHz`), wait states, bursts only from
  Ramsey, Fat Gary's timeout and bus error, the SDMAC bank and its reset sent to Vitrine's device.
- `src/cores/amiga/sdmac.*`: the Super DMAC, the hard disks (a bare partition gets a rigid disk block), CD audio.
- `src/devices/storage/scsi/`: `controllers/wd33c93`, `chain`, `cdrom`; `disk` minds IDENTIFY's logical unit.
- `machine.*`, `amiga_core.cpp`: the models `a3000` and `a3000t`, their settings, Kickstarts, display enhancer.
- Tests: `[wd33c93]`, `[sdmac]`, `[amiga3000]`.

**Left**
1. The boots checked, pictures looked at (every Kickstart, Workbench from floppy and SCSI, CD).
2. SysInfo's figures against the published ones for an A3000/25; adjust the wait states in the patches.
3. Speed of emulation (at least 1.5 times real time).
4. Launcher cards, docs, firmware rows, game shelf.
