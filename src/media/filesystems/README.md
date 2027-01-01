<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Filing systems

One folder for each filing system that the media library reads. Each has a README with the layout of its disks and
what can be done with them.

A filing system sees a disk as a `Source` (`media/volume`): its bytes in the disk's own order, whatever file they came
from.

| File | What it is |
|---|---|
| `filing_system.*` | `FilingSystem`, which each of them implements: list, read, add, rename, delete, check; and the function that finds which one a disk has |
