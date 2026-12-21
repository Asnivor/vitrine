<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Moira (vendored)

Moira's `Moira/` folder by Dirk W. Hoffmann (github.com/dirkwhoffmann/Moira, commit 990e3d5, MIT:
`licenses/Moira-MIT.txt`), with its `Cache/`, `FPU/` and `MMU/` subfolders, vendored unmodified apart from the
three lines at the top of each file. Do not edit these files; take a newer Moira by copying it in again. How Vitrine
builds and binds it (one copy per machine, no virtual call per bus access) is in `../README.md`.
