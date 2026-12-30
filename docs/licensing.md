# Licensing policy

**Vitrine is licensed GPL-3.0-or-later.** The full text is in [`../LICENSE`](../LICENSE).

The licence was chosen so that code from other emulators can be reused wherever it is legally
possible. GPL-3.0-or-later can absorb the widest range of open-source emulator code, including
Apache-2.0 and GPL-3.0-only code, which a GPLv2 project cannot.

---

## Rules

1. **Every source file carries an SPDX header.** Vitrine's own code:

   ```cpp
   // SPDX-License-Identifier: GPL-3.0-or-later
   // Copyright (C) 2026 Vitrine contributors
   ```

2. **Borrowed or ported code keeps its original notice.** Leave the upstream copyright and SPDX
   identifier in the file. Add a `Derived from:` line naming the project, file and commit or
   version. The commit is not optional: a project may change its licence later, and the version that we took keeps the one it
   had. The commit goes into [`../licenses/sources.json`](../licenses/sources.json) too, with its date and licence; the
   `[licences]` test checks both. Then add Vitrine's line underneath.

   ```cpp
   // SPDX-License-Identifier: MIT
   // Copyright (c) BizHawk team
   // Derived from: BizHawk @ <commit> src/BizHawk.Emulation.Cores/CPUs/Z80A/*.cs
   // Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
   ```

   For MIT sources (BizHawk) the licence's one condition, keeping the notice with
   "substantial portions", is met by the full text in `licenses/` plus the entry in
   THIRD-PARTY-NOTICES. The per-file SPDX/`Derived from` lines are a convenience for tooling and
   for tracing provenance; keep them short. Code the user wrote themselves (ZXHawk, CPCHawk) is
   theirs to relicense and owes no notice. Other BizHawk contributors' work (e.g. the original Z80A)
   does.

3. **Record every third-party origin in [`../THIRD-PARTY-NOTICES.md`](../THIRD-PARTY-NOTICES.md):**
   the component, the upstream source, the licence, and which files were taken from it. Do this in
   the same commit that brings the code in.

4. **Check the licence *before* reading code closely with intent to port.** If it is incompatible,
   we cannot use it. Rewriting it from memory does not get around that. Behaviour can still be
   learned from documentation, test ROMs and hardware captures.

5. **Vendored libraries** (`external/` or package-manager deps) are listed in
   THIRD-PARTY-NOTICES with their licence. They link into a GPL-3.0 binary, so they must be
   GPL-3.0-compatible.
   Their licence texts ship in the package's `licenses/libraries/` folder: `cmake/VitrinePackaging.cmake`
   installs each vcpkg port's own copyright file there (and the vendored RmlUi backend's licence), so the texts
   always match the versions linked. A new dependency needs no extra step beyond its THIRD-PARTY-NOTICES row.

---

## Compatibility table

| Source licence | Can be included? | Notes |
|---|---|---|
| MIT / Expat, BSD-2/3, ISC, zlib, Unlicense, public domain | **Yes** | Keep the notice. |
| Apache-2.0 | **Yes** | Keep NOTICE file contents. (GPLv2 projects can't take it, but GPLv3 can.) |
| LGPL-2.1-or-later, LGPL-3.0 | **Yes** | e.g. `blip_buf` (LGPL-2.1+). |
| MPL-2.0 | **Yes** | GPL-compatible through its "Secondary Licenses" clause, unless a file says "Incompatible With Secondary Licenses". File-level copyleft: a ported file keeps `SPDX-License-Identifier: MPL-2.0` and its notice, and our changes to it stay MPL-2.0. e.g. vAmiga's core. |
| GPL-2.0-**or-later** | **Yes** | The combined work is distributed as GPL-3.0. |
| GPL-3.0-only / GPL-3.0-or-later | **Yes** | |
| AGPL-3.0 | Technically yes (GPLv3 §13) | **Avoid.** It would put AGPL network terms on the whole program. |
| **GPL-2.0-only** (no "or later") | **No** | Incompatible with GPLv3. Check each file's header, because projects are often mixed. |
| **Non-commercial** (Snes9x, original Genesis Plus GX, old MAME licence) | **No** | Incompatible with every GPL version. |
| No licence stated | **No** | All rights reserved by default. Ask the author or don't use it. |

---

## Known sources

| Source | Licence | Status |
|---|---|---|
| BizHawk `src/**` (C# — includes ZXHawk, CPCHawk, managed `Z80A`, Floppy, Tapes, Sound) | MIT | **Usable.** This is the primary porting source. Keep the MIT notice on ported files. Asnivor's own ZXHawk/CPCHawk work may also be relicensed directly. |
| BizHawk **outside `src/`** (`libHawk/`, `waterbox/`, submodules) | Mixed / unclear. BizHawk's README says it is "not ours" | **Not assumed usable.** Check file by file. |
| `libHawk/MSXHawk/Z80A.cpp` | Unclear | **Not used.** Vitrine writes its own Z80, ported from BizHawk's managed `Z80A` with its accuracy fixes. |
| `blip_buf` (Shay Green) | LGPL-2.1-or-later | Usable. |
| FUSE | GPL-2.0-or-later | Usable as a reference/test source. |
| MAME | GPL-2.0-or-later (project); many files BSD-3 | Usable; check the file header. |
| Caprice32 | GPL-2.0 — **check each file for "or later"** | Check before use. |
| SDL3, Dear ImGui, Lua, zstd, miniz/zlib | zlib / MIT / MIT / BSD / zlib | Usable (planned dependencies). |
| Tsugaru (Soji Yamakawa, CaptainYS) | BSD-3-Clause | **Usable.** The FM Towns' reference. |
| Neko Project II kai | BSD-3-Clause for the files used; check each header | Usable; the PC-98's disk images. |
| vAmiga `Core/` (Dirk W. Hoffmann) | MPL-2.0 (the app outside `Core/` is GPL-3.0-or-later) | **Usable.** The Amiga core's source. |
| Moira (Dirk W. Hoffmann) | MIT | **Usable.** The 68000 (`src/devices/cpu/m68000/`). |
| WinUAE / UAE, FS-UAE, libretro-uae; Hatari's `cpu/` (from WinUAE) | GPL-2.0: the files name no version, the repositories ship GPL v2 | **Not usable** for porting. A binary may be run as a behavioural reference. |
| Hatari (its own files) | GPL-2.0-or-later (stated per file) | Usable; check each file's header. |
| 86Box | GPL-2.0-or-later (its README says so for the whole; the newer files name no licence themselves) | Usable; check the file's header for another one. |
| Arculator | GPL-2.0 only ("Licensed under GPL v2.0") | **Not usable.** |
| ArcEm: `armemu.c`, `arminit.c`, `armsupp.c`, `armcopro.c` (ARM's ARMulator) | GPL-2.0-or-later | Usable. ArcEm's own `arch/` files name no version and point to a GPL v2 COPYING: **not usable**. |
| vAmigaTS | GPL-3.0 | Test data only (local, not committed). |

## In the programs

The GPL (section 5(d)) asks a program with an interface to show its copyright, that it has no warranty, that it may be passed on and how to
read the licence. The About window (`src/window/about_window`, shared by `vitrine` and `vitrine-media`) and `vitrine-cli --version` show
that from `src/common/legal`. The window also shows `LICENSE` and every row of `THIRD-PARTY-NOTICES.md`, read from the files beside the
program, so a new row needs nothing more.
