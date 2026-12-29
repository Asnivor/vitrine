<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
## Which model to use

The Dragon 64 runs almost everything written for the Dragon 32. Tandy Color Computer programs want a Color Computer: the two are cousins, but their BASICs and disks differ. Pick the Color Computer 3 for programs that name it.

## Loading by hand

For a tape, `CLOAD` loads a BASIC program, which you start with `RUN`, and `CLOADM:EXEC` loads and starts a machine-code one. On a Dragon disk, `DIR` lists the files, `RUN"NAME"` runs a BASIC program and `RUN"NAME.BIN` a machine-code one. On a Color Computer disk, use `LOADM"NAME":EXEC` for machine code. OS-9 disks start with `BOOT` on the Dragon and `DOS` on the Color Computer.
