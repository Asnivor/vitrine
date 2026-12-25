<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Core audit against the standard core

Backlog item 25 (2026-12-21). What every core is expected to have, checked core by core. Regenerate the table with a
script like the one used here (it reads `src/cores/*`, `docs/`, `ui/models/` and `vitrine-cli list-cores`).

## The checklist

From CLAUDE.md and the core contract (`emu/core.h`, `emu/services.h`):

- **Determinism**: save at N/2, run to N, reload, replay, compare the frames; a second power-on matches; the state
  round-trips. Covered for every core by `tests/integration/determinism_tests.cpp` (its default machine, seeded
  random input), on top of the cores' own tests.
- **Settings**: SyncSettings fixed per instance; cosmetic Settings applied at creation (`put_settings(params.settings)`
  or the core's own equivalent) and at run time. Every core with cosmetic settings applies them at creation; the
  others have none.
- **Firmware** declared with SHA-1s, none compiled in: every core declares its own (docs/firmware.md).
- **Services** a core of its kind offers: MediaBay, MemoryDomains, Debuggable and Disassembler, ExecHooks and Tracer
  (Lua's execution hooks and the trace logger), DriveActivity and DriveLight where it has drives, OnScreenKeyboard
  where it has a keyboard, SaveRam where it has battery-backed memory, CartridgeInfo where it takes cartridges.
- **Controls**: ported cores keep BizHawk's names; lag means no input polled; frame, lag count and is-lag in the state.
- **Licence**: SPDX headers on every file, `Derived from:` on ported code, THIRD-PARTY-NOTICES. Every source file in
  `src/cores` has its SPDX header.
- **Documents**: a README in the core's folder and in every device folder; a `docs/<core>.md`.
- **Model cards** for every model (CLAUDE.md, backlog 24); **presets** where it has machine configurations (decision
  in backlog 17: the Amiga first).

## The table

README: the core folder's; Doc: `docs/<core>.md`; Tests: the core's own; Presets: machine presets (backlog 17);
Cards: model cards missing ("all": every model has one; "-": no model setting).

| Core | README | Doc | Tests | Presets | Cards | Services |
|---|---|---|---|---|---|---|
| abc80 | yes | yes | yes | - | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| abc800 | yes | yes | yes | - | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| adam | yes | yes | yes | - | - | CartridgeInfo, Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, SoundChipLog, Tracer |
| agat | yes | yes | yes | - | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| amiga | yes | yes | yes | yes | 2 missing | Debuggable, Disassembler, DriveActivity, DriveLight, MediaBay, MemoryDomains, OnScreenKeyboard, SaveRam |
| amstradcpc | yes | yes | yes | - | all | CartridgeInfo, Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, SoundChipLog, TapeDeck, Tracer |
| apple2 | yes | yes | yes | - | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| apple1 | yes | yes | yes | yes | all | Debuggable, Disassembler, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| apple3 | yes | yes | yes | yes | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Tracer |
| applix | yes | yes | yes | - | 1 missing | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, TapeDeck, Tracer |
| aquarius | yes | yes | yes | - | all | Debuggable, Disassembler, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| archimedes | yes | yes | yes | - | 2 missing | Debuggable, Disassembler, DriveActivity, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Tracer |
| atari800 | yes | yes | yes | - | all | CartridgeInfo, Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| atom | yes | yes | yes | - | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| bbcmicro | yes | yes | yes | - | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, SaveRam, SoundChipLog, TapeDeck, Tracer |
| bk | yes | yes | yes | - | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| c128 | yes | yes | yes | - | all | Debuggable, Disassembler, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| c16 | yes | yes | yes | - | all | CartridgeInfo, Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, TapeDeck, Tracer |
| c64 | yes | yes | yes | - | 1 missing | CartridgeInfo, Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, TapeDeck, Tracer |
| cbm2 | yes | yes | yes | - | 5 missing | Debuggable, Disassembler, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Tracer |
| cgenie | yes | yes | yes | - | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| cortex | yes | yes | yes | - | 1 missing | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, TapeDeck, Tracer |
| crvision | yes | yes | yes | - | all | Debuggable, Disassembler, DriveActivity, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| dai | yes | yes | yes | - | all | Debuggable, Disassembler, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| dragon | yes | yes | yes | - | all | CartridgeInfo, Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, TapeDeck, Tracer |
| einstein | yes | yes | yes | - | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Tracer |
| electron | yes | yes | yes | - | all | CartridgeInfo, Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, SaveRam, TapeDeck, Tracer |
| enterprise | yes | yes | yes | - | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| exl100 | yes | yes | yes | - | 2 missing | Debuggable, Disassembler, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeckStatus, Tracer |
| fm7 | yes | yes | yes | - | 1 missing | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| fp1100 | yes | yes | yes | - | 1 missing | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, TapeDeckStatus, Tracer |
| galaksija | yes | yes | yes | - | all | Debuggable, Disassembler, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, SoundChipLog, TapeDeck, Tracer |
| hector | yes | yes | yes | - | 7 missing | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, TapeDeck, Tracer |
| jukebox | yes | yes | yes | - | - | MediaBay, MemoryDomains, SoundChipLog |
| jupace | yes | yes | yes | - | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| kc85 | yes | yes | yes | - | all | Debuggable, Disassembler, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| kc87 | yes | yes | yes | yes | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, TapeDeck, Tracer |
| korvet | yes | yes | yes | - | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| lviv | yes | yes | yes | - | all | Debuggable, Disassembler, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| lynx | yes | yes | yes | - | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| m5 | yes | yes | yes | - | all | CartridgeInfo, Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, SoundChipLog, TapeDeck, Tracer |
| mc10 | yes | yes | yes | - | all | Debuggable, Disassembler, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| microbee | yes | yes | yes | - | 2 missing | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, TapeDeck, Tracer |
| microtan | yes | yes | yes | - | 1 missing | Debuggable, Disassembler, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| msx | yes | yes | yes | - | 3 missing | CartridgeInfo, Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, SaveRam, SoundChipLog, TapeDeck, Tracer |
| mtx | yes | yes | yes | - | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, SoundChipLog, TapeDeck, Tracer |
| multi8 | yes | yes | yes | - | 1 missing | Debuggable, Disassembler, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, TapeDeckStatus, Tracer |
| mz | yes | yes | yes | - | 1 missing | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| mz2500 | yes | yes | yes | - | 2 missing | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| mz80b | yes | yes | yes | - | 1 missing | Debuggable, Disassembler, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| nascom | yes | yes | yes | - | all | Debuggable, Disassembler, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| newbrain | yes | yes | yes | - | all | Debuggable, Disassembler, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, TapeDeck, Tracer |
| tiki100 | yes | yes | yes | - | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, Tracer |
| alphatronic | yes | yes | yes | - | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, TapeDeck, Tracer |
| nabu | yes | yes | yes | - | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, Tracer |
| pk8000 | yes | yes | yes | - | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, TapeDeck, Tracer |
| rm380z | yes | yes | yes | - | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck (COS 3.4), Tracer |
| rm480z | yes | yes | yes | - | all | Debuggable, Disassembler, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| jr100 | yes | yes | yes | - | all | Debuggable, Disassembler, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| jr200 | yes | yes | yes | - | all | Debuggable, Disassembler, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| basicmaster | yes | yes | yes | - | all | Debuggable, Disassembler, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| bml3 | yes | yes | yes | - | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| oric | yes | yes | yes | - | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, SoundChipLog, TapeDeck, Tracer |
| orion128 | yes | yes | yes | - | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| osi | yes | yes | yes | - | 3 missing | Debuggable, Disassembler, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| p2000t | yes | yes | yes | - | 1 missing | Debuggable, Disassembler, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| pasopia | yes | yes | yes | - | 2 missing | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| pc6001 | yes | yes | yes | - | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| pc88 | yes | yes | yes | - | 5 missing | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| pcw | yes | yes | yes | - | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Tracer |
| phc25 | yes | yes | yes | - | 2 missing | Debuggable, Disassembler, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, TapeDeckStatus, Tracer |
| pegasus | yes | yes | yes | - | 1 missing | Debuggable, Disassembler, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| pet | yes | yes | yes | - | all | Debuggable, Disassembler, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| pmd85 | yes | yes | yes | - | all | Debuggable, Disassembler, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| iq151 | yes | yes | yes | - | all | Debuggable, Disassembler, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| ondra | yes | yes | yes | - | all | Debuggable, Disassembler, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| juku | yes | yes | yes | - | all | Debuggable, Disassembler, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Tracer |
| a5105 | yes | yes | yes | - | all | Debuggable, Disassembler, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| poly1 | yes | yes | yes | - | 5 missing | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, Tracer |
| nimbus | yes | yes | yes | yes | 1 missing | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, SaveRam, Tracer |
| mindset | yes | yes | yes | yes | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Tracer |
| compis | yes | yes | yes | yes | 1 missing | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, Tracer |
| yes | yes | yes | yes | yes | 1 missing | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, Tracer |
| primo | yes | yes | yes | - | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| pv2000 | yes | yes | yes | - | 1 missing | CartridgeInfo, Debuggable, Disassembler, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, SoundChipLog, TapeDeck, Tracer |
| radio86rk | yes | yes | yes | - | 1 missing | Debuggable, Disassembler, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| rx78 | yes | yes | yes | - | 1 missing | Debuggable, Disassembler, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, TapeDeckStatus, Tracer |
| samcoupe | yes | yes | yes | - | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, MidiOut, OnScreenKeyboard, Printer, SoundChipLog, TapeDeck, Tracer |
| sc3000 | yes | yes | yes | - | all | CartridgeInfo, Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, SoundChipLog, TapeDeck, Tracer |
| smc777 | yes | yes | yes | - | 2 missing | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, TapeDeckStatus, Tracer |
| sorcerer | yes | yes | yes | - | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, TapeDeck, Tracer |
| specialist | yes | yes | yes | - | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| super80 | yes | yes | yes | - | all | Debuggable, Disassembler, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| svi | yes | yes | yes | - | all | CartridgeInfo, Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, SoundChipLog, TapeDeck, Tracer |
| thomson | yes | yes | yes | - | 2 missing | Debuggable, Disassembler, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| ti99 | yes | yes | yes | - | all | Debuggable, Disassembler, DriveActivity, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, SaveRam, TapeDeckStatus, Tracer |
| triton | yes | yes | yes | - | 4 missing | Debuggable, Disassembler, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, TapeDeck, Tracer |
| tutor | yes | yes | yes | yes | all | Debuggable, Disassembler, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, TapeDeck, Tracer |
| trs80 | yes | yes | yes | - | 1 missing | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, TapeDeck, Tracer |
| trs80m2 | yes | yes | yes | yes | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, Tracer |
| tvc | yes | yes | yes | - | all | CartridgeInfo, Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| uknc | yes | yes | yes | - | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| vector06 | yes | yes | yes | - | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| vg5000 | yes | yes | yes | - | 2 missing | Debuggable, Disassembler, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| vic20 | yes | yes | yes | - | all | CartridgeInfo, Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, SaveRam, TapeDeck, Tracer |
| vtech | yes | yes | yes | - | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| x1 | yes | yes | yes | - | 2 missing | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| z1013 | yes | yes | yes | yes | all | Debuggable, Disassembler, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| z88 | yes | yes | yes | yes | all | Debuggable, Disassembler, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, SaveRam, Tracer |
| husky | yes | yes | yes | yes | all | Debuggable, Disassembler, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, SaveRam, Tracer |
| psion2 | yes | yes | yes | yes | all | Debuggable, Disassembler, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, SaveRam, Tracer |
| m100 | yes | yes | yes | yes | all | Debuggable, Disassembler, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, SaveRam, TapeDeck, Tracer |
| hx20 | yes | yes | yes | yes | all | Debuggable, Disassembler, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, SaveRam, TapeDeck, Tracer |
| segaai | yes | yes | - | yes | all | Debuggable, Disassembler, DriveLight, ExecHooks, MediaBay, MemoryDomains, Tracer |
| zx80 | yes | yes | yes | - | all | Debuggable, Disassembler, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| zx81 | yes | yes | yes | - | all | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, MediaBay, MemoryDomains, OnScreenKeyboard, TapeDeck, Tracer |
| zxspectrum | yes | yes | yes | - | 1 missing | Debuggable, Disassembler, DiskInfo, DriveActivity, DriveLight, ExecHooks, InputRecording, MediaBay, MemoryDomains, OnScreenKeyboard, Printer, SnapshotExport, SoundChipLog, TapeDeck, Tracer |

## Gaps found, and what became of them

- **Determinism tests**: about a dozen cores had none of their own (the Amstrad CPC, Apple II, Archimedes, C128,
  CreatiVision, EXL 100, FM-7, Hector, MZ-2500, MZ-80B, PC-6001, PC-88, Thomson and X1, by name). The all-core test now
  covers every core. Its first run found one: the **Camputers Lynx** didn't save whether Shift Lock's key was down,
  which its toggle is measured against, so a restored state took the next press differently (fixed: the state's
  machine section, version 2). Every core passes now.
- **Documents**: the ZX Spectrum had no core page; `docs/zxspectrum.md` now maps its topics. The vendored Moira folder
  had no README; it has one.
- **The Amiga has no ExecHooks or Tracer**, which every other machine core offers: backlog 31, fixed the same night.
- **The Archimedes and TI-99 have no drive light** (DriveLight), though they have floppy drives: backlog 32, fixed the same night. The
  CreatiVision and EXL 100 have no drives.
- **Machine presets** exist only on the Amiga: backlog 33 for the other cores with models and expansions.
- **Model cards**: backlog 24.
- SoundChipLog is offered by the cores whose chips the jukebox plays (the AY, SN76489, SID, SAA1099 and the like); it
  is not expected of the others.
