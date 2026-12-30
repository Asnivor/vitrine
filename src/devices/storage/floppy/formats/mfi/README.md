<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MAME's floppy images

Reads `.mfi`, in which MAME keeps disks as the places of the flux changes on each track. Every core with a drive for IBM's FM
or MFM takes it (`docs/flux-formats.md`).

- Both versions are read: `MAMEFLOPPYIMAGE`, whose words are the changes, and the older `MESSFLOPPYIMAGE`, whose words are the
  stretches between them.
- A turn has 200,000,000 parts, whatever the drive's speed, so the cells come out right for 300 and 360 turns a minute.
- A stretch without magnetism reads as noise. Half and quarter tracks are left out.
- Vitrine doesn't write the format.

Written for Vitrine from the description at the head of MAME's `src/lib/formats/mfi_dsk.cpp` (BSD-3-Clause, Olivier Galibert).
