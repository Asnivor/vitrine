<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Colour Macintoshes: work in progress

Branch `cl/colourmac`, tree `G:\Repos\vitrine-wt\w-colourmac`. Remove this file at the end.

- Written: II, IIx, IIcx, SE/30 and IIci (`colour_mac.cpp`), LC, LC II (`lc_mac.cpp`), what they share (`board.h`), SWIM,
  SuperDrive, A2R, ASC, NuBus, the two cards, 68HC05, Egret, pseudo-VIA, Ariel, DFAC. The first build (2026-12-24) compiled all but
  a test of the Egret's, since put right; no test has run.
- To do: first build and boot; games; `docs/mac.md`, `docs/README.md`.
- 2026-12-24: merged with merge/night (fa73597), compared; the media tool reads A2R and 1.44 MB MOOFs; the shelf's `dc42` and
  `image` rows get "lisa" when that core is there, and its boot disk test must come before `is_macintosh_disk`.
- 2026-12-24, later: merged with merge/night (9f05648). When the models are seen to work, take the SE/30, II and LC out of
  `docs/remaining-machines.md` (two lists): "Classic, Classic II, IIfx, IIsi, LC III and later" are left.
