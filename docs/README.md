# Vitrine documentation

All working documents for the project live here. **When you add a document, add it to this index.**

| Document | Contents |
|---|---|
| [implementation-plan.md](implementation-plan.md) | The architecture and phased plan for the base application. **Start here.** |
| [licensing.md](licensing.md) | GPL-3.0-or-later policy, the compatibility table, and how to record borrowed code |
| [ui-spike.md](ui-spike.md) | Phase 2 spike: RmlUi on SDL_GPU, findings and recommendation |
| [media-queue.md](media-queue.md) | Media queues per slot (multi-tape and multi-disk games), and media inside zip archives |
| [backlog.md](backlog.md) | Requested features not yet scheduled (model images, monitor overlays, on-screen keyboard, animated datacorder...) |

## Research (AIHawk survey, 2026-10-12)

These notes were written from a read-only survey of `D:\Repos\AIHawk`. The `file:line` anchors point
into that repo and will drift.

| Document | Contents |
|---|---|
| [research/aihawk-core-contract-and-shared-components.md](research/aihawk-core-contract-and-shared-components.md) | `IEmulator` and services, settings, states, controllers; the shared Z80/AY/tape/floppy components; MSXHawk native pattern |
| [research/aihawk-frontend-av-input-loop.md](research/aihawk-frontend-av-input-loop.md) | Graphics filter chain, sound output and rate control, input adapter chain, main loop and throttle, config and firmware |
| [research/aihawk-movies-savestates-rewind.md](research/aihawk-movies-savestates-rewind.md) | `.bk2` format, movie state machine, savestate container, Zwinder rewind, determinism rules |
| [research/aihawk-remote-control-and-testing.md](research/aihawk-remote-control-and-testing.md) | Lua, ApiHawk, IPC, CLI flags, how AIHawk actually tests, what a remote interface needs |
| [tape-disk-panels-and-tape-to-disk.md](tape-disk-panels-and-tape-to-disk.md) | Design: a live tape transport panel (programs, blocks, logged jumps), a read-only disk information panel (geometry, catalogue, protection), and a tape-to-+3-disk utility (loading screens, standard and protected loaders, multi-load) |
| [branding.md](branding.md) | The icon and logo: the design (a glass V on a display shelf, the VITRINE wordmark in Inter, OFL), its distinctiveness, the files and where each is used |
| [fdc-suites.md](fdc-suites.md) | Kevin Thacker's uPD765 suites run on the +3 for the first time: the harness, the six bugs in the Spectrum builds it patches, the skipped tests, results per suite against AIHawk's CPC runs, the failures by kind |
| [aihawk-backport-log.md](aihawk-backport-log.md) | Running log of fixes Vitrine has made to behaviour AIHawk shares (uPD765 polling, the +3 FDC suite patches...), written for AIHawk's maintainer to backport |
| [disciple.md](disciple.md) | The MGT DISCiPLE: history, machines (48K, +, 128K, +2), the hardware from the PAL equations (paging at &0001/&0008/&0066/&028E, the boot flip-flop, ports, a WD1772 like the +D's), what it shares with the +D, and the recommendation to build both on one WD1772 and MGT-format implementation |
| [plusd.md](plusd.md) | The MGT +D disk and printer interface: its history and who used it on which machines (48K, 128K, +2; +2A/+3 with Datel's Fixer), the hardware (WD1772, paging, ports, from the PAL equations), G+DOS and the system tape, the MGT disk format and images, the ROM's licence (Datel's permission), test media and the plan |
| [ulaplus.md](ulaplus.md) | ULAplus on the ZX Spectrum: the 64-colour palette, its ports, drawing, snapshots (SZX PLTT) and RZX, the sources, and the test software |
| [rzx.md](rzx.md) | RZX input recordings on the ZX Spectrum: the format, how playback and recording follow Fuse's interrupt rules, the core menu, test files and results |
| [ci.md](ci.md) | CI and dev builds: the one manual Windows dev-build workflow while private; what follows once public |
| [research/bezels-and-overlays.md](research/bezels-and-overlays.md) | TV and monitor bezels: which open-source bezels and overlays are licence-clean (Mega Bezel's GPL-3+ generated bezel is), and the plan |
| [ferranti-ula.md](ferranti-ula.md) | The Ferranti archive (2026): what Ferranti's own ULA drawings, timing diagrams and test notes establish about the Spectrum (5C102/5C112/6C001) and 128 (7K010) ULAs, checked against Vitrine (timing confirmed; the Issue 2 EAR read-back and ULA snow added; a measured palette to derive), and the ZX81, printer and interface material for later cores. The scans stay local; [ferranti/index.md](ferranti/index.md) describes all 169 documents |

## Decisions log

| # | Date | Decision |
|---|---|---|
| 1 | 2026-10-12 | Licence: **GPL-3.0-or-later** |
| 2 | 2026-10-12 | The Z80 is **Vitrine's own C++ rewrite of AIHawk's managed `Z80AOpt`**, keeping its accuracy fixes. MSXHawk's `Z80A.cpp` is not used. |
| 3 | 2026-10-12 | **No TAS functionality.** Savestates, rewind and movie recording are in scope, because they reproduce a play session for longplays. TAStudio-style tooling is out of scope. |

| 5 | 2026-10-12 | Movies get a Vitrine-specific file extension, not `.bk2` (`.vtm` proposed; confirm at phase 4). Shared components are laid out by function, then component, one folder each (plan §16, phase 7). |
| 4 | 2026-10-12 | D1–D9 resolved. 48 kHz audio; in-window UI (RmlUi shell plus ImGui tools, subject to a spike); media inserted after boot with `Media.txt`; `.bk2` structure-compatible; SDL_GPU only; BizHawk-like Lua names; single main thread; firmware manager with ROMs shipped as files rather than embedded; vcpkg. Details in [implementation-plan.md §18](implementation-plan.md#18-decisions-resolved-2026-10-12). |
| 5 | 2026-10-13 | **Bezels:** drawn by Vitrine (procedurally, after Mega Bezel's GPL-3+ generated bezel), modelled on the user's reference photos of the Amstrad CTM644, GT65 and the white Plus-range monitor, and a Matsui portable TV for the Spectrum. The Amstrad monitors keep the **AMSTRAD** logo (the user's call: it is the hardware being emulated); the TV's maker name is replaced by **Vitrine** in a similar typeface. Logos are separate, swappable assets. Vitrine's cores are named after their system, never ZXHawk or CPCHawk. See [research/bezels-and-overlays.md](research/bezels-and-overlays.md). |
| 6 | 2026-10-13 | **Bezel lettering:** at the user's request the Amstrad monitors now read **VITRINE** instead of AMSTRAD (superseding decision 5's logo), in the style of Amstrad's lettering (Anton, OFL: tall condensed capitals, in outline on the CTM644's badge); the TV reads **VITRINE** after Matsui's wide capitals (Krona One, OFL). **CI:** while the repository is private, the only workflow is a manual Windows dev build published as a dated release ([ci.md](ci.md)); push/PR CI waits until it is public. |
| 7 | 2026-10-14 | **Multi-load tape to disk:** a converted game whose data won't fit one 3" side goes on **several 3" sides** by default (the patched loader asks for the side it needs, as the real EME-150 drive is one-sided, 40 tracks), **and** a new +3 option adds a **3.5" 80-track double-sided drive** (a common real mod) so one 720K disk holds it. Games whose levels load through **their own loaders** are not converted: the tool says so and points out that an **official +3 disk version exists** where TOSEC has one. See [tape-disk-panels-and-tape-to-disk.md](tape-disk-panels-and-tape-to-disk.md). |
| 8 | 2026-10-14 | **RZX recordings** play and record in the ZX Spectrum core. They follow Fuse's interrupt rules, the de facto standard, since the specification leaves them open. A recording is a medium (movies and states carry it), playback starts paused with a notice, and the GUI reaches it through a new **core menu**, opened from the system's name at the left of the menu bar, for what only that system has. See [rzx.md](rzx.md). |
| 9 | 2026-10-14 | **The icon and logo:** a geometric glass V standing on a display shelf, which reflects it, on a black rounded tile, in the UI's blue; the wordmark VITRINE in Inter Display Bold (OFL, already vendored). Redrawn from the first choice, a two-tone prism, to keep clear of similar two-tone V marks (Vuetify, Vue.js). Check the trademark databases before a public release. See [branding.md](branding.md). |
| 10 | 2026-10-14 | **The core menu holds everything machine-specific** (the user: "anything that might not exist on a future computer core shouldn't be in the generic menus"). The system's name opens its recordings, tools, panels and its own settings sheet: **Machine** (sync settings), **Picture & sound**, **Devices** (the tape, disk, keyboard, artwork and drive-sound options, stored under `devices` and shown only for the devices the machine has), **Controls** and **Panel keys**. The generic **Settings** keep View, Speed, Vitrine and Hotkeys. View › Bezel is the machine's own or Off; a CPC's choice of monitor will be in the CPC's menu. Older configs' values move across on first run. |
| 11 | 2026-10-14 | **Faster tape loading, two ways.** **Fast** tape loading (Devices › Tape loading, any core with a tape) runs the machine unthrottled in the GUI while the tape plays: every loader works and movies are unaffected, unlike BizHawk's ZXHawk "Turbo Loading", which must be off for movies. **Flash loading** (a Spectrum sync setting, off by default, ported from Fuse's GPL-2.0-or-later tape traps) loads standard ROM blocks at once; it changes emulation, so movies and states record it. **Accelerate loaders** (a Spectrum sync setting, **on by default**, the user's choice; after Fuse's `loader.c`) skips a loader's polling passes up to each edge, giving B the count they would have made, so every pulse (pilots too) is accelerated, the loader's own code still runs (border stripes), and loops Fuse doesn't list are recognised by their shape. "Capture as it loads" uses all three. See [tape-disk-panels-and-tape-to-disk.md](tape-disk-panels-and-tape-to-disk.md). |
| 12 | 2026-10-15 | **The TV's VITRINE in the logo's typeface** (the user): Inter Display Bold, widely tracked, as in the logo and the launcher, in place of decision 6's Krona One, which is no longer shipped. The monitors keep Anton. |
| 13 | 2026-10-16 | **The Scorpion ZS-256** is a ZX Spectrum model, built on Vitrine's own Pentagon and Beta 128 code with Fuse as the reference for what BizHawk doesn't have (`&1FFD`, M1 on even T-states, TR-DOS paging). Its ROM is not distributable and is resolved by the firmware manager like any other. Where the Scorpion's ROM meets a Kempston joystick (the service monitor reads port &1F), Vitrine behaves as Fuse would: no invented quirks. |
