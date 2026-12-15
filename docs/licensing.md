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
   version. Then add Vitrine's line underneath.

   ```cpp
   // SPDX-License-Identifier: MIT
   // Copyright (c) BizHawk team
   // Derived from: BizHawk src/BizHawk.Emulation.Cores/CPUs/Z80A/*.cs @ <commit>
   // Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
   ```

   For MIT sources (BizHawk/AIHawk) the licence's one condition, keeping the notice with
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
| AIHawk / BizHawk `src/**` (C# — includes ZXHawk, CPCHawk, managed `Z80A`, Floppy, Tapes, Sound) | MIT | **Usable.** This is the primary porting source. Keep the MIT notice on ported files. Asnivor's own ZXHawk/CPCHawk work may also be relicensed directly. |
| AIHawk / BizHawk **outside `src/`** (`libHawk/`, `waterbox/`, submodules) | Mixed / unclear. BizHawk's README says it is "not ours" | **Not assumed usable.** Check file by file. |
| `libHawk/MSXHawk/Z80A.cpp` | Unclear | **Not used.** Vitrine writes its own Z80, ported from AIHawk's managed `Z80A` with its accuracy fixes. |
| `blip_buf` (Shay Green) | LGPL-2.1-or-later | Usable. |
| FUSE | GPL-2.0-or-later | Usable as a reference/test source. |
| MAME | GPL-2.0-or-later (project); many files BSD-3 | Usable; check the file header. |
| Caprice32 | GPL-2.0 — **check each file for "or later"** | Check before use. |
| SDL3, Dear ImGui, Lua, zstd, miniz/zlib | zlib / MIT / MIT / BSD / zlib | Usable (planned dependencies). |
