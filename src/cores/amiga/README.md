<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Commodore Amiga

The Amiga core covers Amiga models and Kickstart firmware, PAL and NTSC operation, RAM, floppy and other
attached media. See [`docs/amiga.md`](../../../docs/amiga.md) for the machines, settings, media, firmware,
tests and open items.

## Where it comes from

The Vitrine wrapper files are Vitrine's own GPL-3.0-or-later source. The vendored emulation is vAmiga by Dirk W.
Hoffmann under MPL-2.0 in `vamiga/`; it has its own licence and usage record in
[`vamiga/README.md`](vamiga/README.md), and vAmiga and its bundled third-party code are listed in
`THIRD-PARTY-NOTICES.md`.

| File | What it holds |
|---|---|
| `amiga_core.cpp/.h` | Vitrine `Core` implementation, settings, controller definition, savestates and factory. |
| `amiga_keyboard.cpp/.h` | Amiga keyboard controls and on-screen keyboard bindings. |
| `amiga_media.cpp/.h` | Media conversions for vAmiga: an IPF's decoded tracks as an extended ADF of raw MFM tracks. |
| `akiko.cpp/.h` | The CD32's Akiko: its CD controller and the drive behind it (timing, CD audio), the NVRAM, chunky to planar; ported from MiSTer's Minimig (GPL-3.0-or-later). |
| `action_replay.cpp/.h` | Datel's Action Replay MK II and MK III: its memory map, its button, breakpoints; after the Minimig's `ActionReplay3.v` (GPL-3.0-or-later). |
| `cdtv.cpp/.h` | The CDTV's DMAC: its registers, DMA and TPI, the CD drive behind it (timing, CD audio) and the battery RAM; ported from MiSTer's Minimig (GPL-3.0-or-later). |
| `whdload.cpp/.h` | WHDLoad packs: an LHA (`devices/storage/archive/lha`) or a zip's files made into a bootable FFS hard disk with WHDLoad, the Kickstarts its slaves may need and a startup-sequence that starts the chosen icon's slave; icon names and tool types are listed. |
| `sdmac.cpp/.h` | The A3000's Super DMAC with its WD33C93A, SCSI hard disks (a bare partition gets a rigid disk block) and CD drive. |
| `machine.cpp/.h` | Vitrine's bridge to vAmiga: model setup, floppy and hard disks, frame execution, video, audio and snapshots. |
| `tests/` | Catch2 Amiga wrapper and local-firmware/media tests. |
| `vamiga/` | Vendored vAmiga emulation and RV/utility libraries described in `vamiga/README.md`. |

The A3000's SCSI parts are `src/devices/storage/scsi/`'s; for the rest the wrapper uses no shared CPU or custom-chip
devices: vAmiga supplies the Amiga chipset and 680x0 emulation. It uses Vitrine's core/media services around that implementation.
