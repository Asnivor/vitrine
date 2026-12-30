# Tape and disk panels, and a tape-to-+3-disk utility

**Status:** design, 2026-10-13; questions answered the same day. Being built in the order below. Requested by the user:
1. a tape transport panel that can stay open while the machine runs, with program and block
   information, and jumps to another program or block on the same tape (other emulators have this);
2. a read-only disk information panel: the disk's structure, its catalogue, detected protections;
3. a utility that takes a Spectrum tape and walks the user through making a bootable +3 `.dsk`.

All three must be reachable headlessly (docs/development.md: every GUI feature goes through `host::Session`),
and anything that changes the machine must be deterministic and logged in movies.

---

## 1. Tape transport panel

### What it shows

A panel docked beside the picture (left or right, like the on-screen keyboard; or floating),
**non-modal**: the machine keeps running and the keyboard stays the machine's. Shift+F-key toggles
it; View has a setting for where it docks.

- **The tape as programs, not just blocks.** Standard ROM headers name what follows:
  `Program: "ROBOCOP"`, `Bytes: "SCREEN"` (6912 bytes at 16384 is shown as the loading screen),
  `Bytes: "CODE" 24000,32768`. The panel groups each header with its data block and folds turbo
  and custom blocks under the program they follow. TZX group, text-description, message and
  archive-info blocks give names where the tape has them; PZX and CSW have fewer.
- **Each block's detail on request:** TZX block type and ID, length, pilot/sync/bit timings (turbo
  and custom loaders show up here), pause after, checksum good or bad.
- **Where the tape is:** the current block highlighted, a progress bar within it, the counter and
  the elapsed / total time (`TapeDeck::elapsed_tstates` is already exact), and the datacorder's
  reels if wanted.
- **The loading screen**, once it has loaded (see 3a), as a thumbnail at the top.

### What it does

Play, stop, rewind; **jump to a program** (the header block) or **to any block**; next / previous
program. "Jump" is what other emulators call it: the tape winds to that block, as it would by hand.

### Determinism

The tape's position is machine state, so a jump must be **input**, logged by movies and replayed
exactly. Today only Next/Previous Tape Block are controls. Two ways:
- **A media event** (preferred): `Media.txt` gains `tape-seek <slot> <block>`, applied by the Session
  at the frame it happened, like `select`. One event per jump, whatever the distance. The core gets
  `TapeDeck::seek(block)` behind the MediaBay service.
- Or pressing Next/Previous N times over N frames (works with old movies, but slow and noisy).

A savestate already holds the tape position, so loading one restores where the tape was.

### Headless

`host::Session::tape_seek(slot, block)`; the automation API gets `tape.blocks()`,
`tape.position()`, `tape.seek(n)`, `tape.play()`, `tape.stop()` (Lua `tape.*`, remote methods).
A new core service `TapeInfo` returns the block list with types, names, timings and groupings, so
the frontend only draws.

---

## 2. Disk information panel (read-only)

The same docking, non-modal. For the disk in each drive:
- **Format and geometry:** the file format (EDSK, IPF, SCP...), sides, tracks, and per track the
  sectors with their IDs (C/H/R/N), sizes, gaps; flagged: deleted data marks, CRC errors, weak or
  fuzzy sectors, unformatted or long tracks, non-standard IDs. A grid of tracks coloured by state
  reads at a glance; clicking a track lists its sectors.
- **Catalogue:** the +3DOS directory (file names, sizes, +3DOS headers: BASIC with autostart line,
  CODE with load address), or the TR-DOS catalogue on the Pentagon. CP/M-style user areas shown.
- **Protection:** the scheme detected, ported from BizHawk's `Floppy/DiskProtection.cs` (Speedlock,
  Alkatraz, Paul Owens, Hexagon, Opera Soft, Long Track, Shadow of the Beast, Rainbow Arts, KBI,
  DiscLoc, WRM, Exopal, Armourloc, Rubi, PMS, Latis, Micro Key System and others), with what
  makes it so (the track and the fingerprint). Report only: the flux model already reproduces the
  protections. **Pull this in first** (the backlog's DiskProtection item), with BizHawk's tests.
- **Live:** the head's track, motor, and the last command (read sector 0-2-1-2...), as the drive
  light and drive sounds already know.

Nothing here changes the machine. Headless: a core service `DiskInfo` (geometry, sector table,
catalogue, protection), and `vitrine-cli disk-info <file>` printing the same for a file.

---

## 3. Tape to +3 disk

A guided utility (a wizard in the GUI, and `vitrine-cli tape-to-disk <tape> <out.dsk>` for the
parts that need no decisions) that makes a `.dsk` a +3 boots from its Loader menu.

### How a +3 boots a disk

The +3's Loader runs the BASIC program called `DISK` on drive A. So the disk gets a `DISK` BASIC
program that loads and runs the rest, and the files it needs, each with a +3DOS header. Vitrine
writes the disk itself: a standard +3 format (40 tracks, 9 x 512-byte sectors, +3DOS directory),
built by a small `devices/storage/floppy/filesystems/plus3dos` writer, and saved as EDSK.

### a) The loading screen

- **Standard tapes:** a `Bytes` header for 6912 bytes at 16384 is the screen; show it at once.
- **Protected tapes:** the screen arrives through the custom loader, so run the tape in a hidden
  machine and watch screen memory: when the 6912 bytes stop changing for a while during loading,
  that is the screen. Show it in the wizard; put it on the disk as `SCREEN$` loaded first, so the
  disk shows it while it loads, as the tape did.

### b) Standard and protected loaders

Two routes, chosen per tape (the wizard detects which applies and says why):

1. **File copy (standard ROM loaders).** The tape's blocks are ordinary headers and data. The
   wizard copies each to a +3DOS file and writes a `DISK` program that mirrors the tape's own BASIC:
   `LOAD "name" SCREEN$`, `LOAD "name" CODE`, `RANDOMIZE USR` the same way, with the tape loads
   turned into disk loads (`LOAD "..."` reads drive A on a +3 by default). Where the tape's BASIC is
   simple, it is rewritten automatically and shown for the user to check; where it isn't, they edit
   it in the wizard. Small, clean, and the game runs from the real code.
2. **Snapshot (custom and protected loaders: Speedlock, Alkatraz, Bleepload...).** Copying blocks is
   useless when the loader decodes them itself. Instead the tape is loaded in a hidden machine (at
   full speed, unthrottled) until the game is running: the user presses "This is the game's start"
   when the title or menu shows (Vitrine can suggest the moment: the tape stops and the keyboard is
   being read). The machine's state - RAM (all banks on a 128K), registers, paging, AY, border - is
   then written to the disk as memory files plus a small machine-code restorer, and `DISK` loads
   them and jumps in. This is how snapshot-to-disk transfer tools worked. The restorer needs a few
   bytes of RAM the game doesn't use, found by watching what the game touches (or, failing that,
   tucked into the screen's attribute area while it restores and fixed up last).
   - 48K games run on the +3 in 48K mode only if the restorer sets that up; most 48K games run in
     128K mode anyway, and the wizard can test the result straight away (below).

Either way the wizard **boots the new disk in a +3 there and then**, so the user sees it work before
saving.

### c) Saving

The file dialog saves the `.dsk` (EDSK) anywhere; the default name is the tape's with `.dsk`. It
also goes in the disk slot's recent list, and can be inserted at once.

### d) Multi-load games

Rare on the 128K, as the user notes, but real. After the first part the game asks for the tape and
loads a level with its own loader. Options, best first:
1. **File copy, when the levels are standard blocks** and the game loads them through the ROM: the
   disk gets each level as a file, and the game's tape-load call is patched to a +3DOS load (a short
   routine that reads the named file into the same address). Needs the call site found: the wizard
   watches where the game enters the ROM's LD-BYTES routine during the first level load.
2. **Snapshot per stage, when they aren't:** load each level in the hidden machine and snapshot at
   each level's start, with a menu on the disk to pick the level. Loses the score and lives between
   levels; honest about it.
3. **Known-game patches:** a small table of per-title patches (as disk conversions were done by
   hand in the day) for the multi-loaders people care about. Data, not code; can grow over time.

The wizard detects a multi-load (the tape has more data after the game starts, or the game calls
the loader again) and says which option it can offer.

### Where it lives

- `devices/storage/floppy/filesystems/plus3dos`: format a disk, write files with +3DOS headers.
- `cores/zxspectrum/tools/tape_to_disk`: the analysis (header parsing, BASIC tokens to text and
  back, loading-screen capture, snapshot and restorer), UI-free and tested headlessly.
- `vitrine-cli tape-to-disk` for the automatic cases; the GUI wizard for the decisions.

---

## Order

1. Disk panel's data first: port `DiskProtection` (with its tests) and add `DiskInfo` and
   `vitrine-cli disk-info`. **Done 2026-10-13** (`devices/storage/floppy/analysis`): the detector
   (with one fix: ids 1-9 on tracks 3-5 are the +3's own format, not Exopal, which the C# original
   reported for every ordinary +3 disk), `analyse_disk` (sectors, usual layout, boot sector, +3DOS
   and TR-DOS catalogues) and `vitrine-cli disk-info`. The core service comes with the panel.
2. Tape panel: `TapeInfo`, the tape-seek media event (with a movie test), the panel. **Done
   2026-10-13:** `TapeDeckStatus::block_details()` (programs from ROM headers or TZX groups, titles,
   fields, timings, checksums, the loading screen), `MediaBay::seek` and the `seek` media event
   (logged in a recording movie, kept out of `media_history()`), `tape.*` in Lua and the remote
   protocol, and the panel (`frontend/tape_panel`, `ui/tape.rml`): the core menu's Devices > Tape
   panel (docked left or right, or floating), Shift+F7. **2026-11-03:** the panel names the tape's loading
   scheme under its name ("Loader: Speedlock"), from `TapeDeckStatus::loader()` on the Spectrum and the CPC
   (`devices/storage/tape/analysis`); Lua's `tape.loader()` and the remote `tape.blocks` give it too.
3. Disk panel UI. **Done 2026-10-13:** the `DiskInfo` core service (the report, cached per disk;
   the head's track and motor live) and the panel (`frontend/disk_panel`, `ui/disk.rml`): layout,
   protection, boot sector, catalogue, a grid of tracks coloured by state with the head marked, a
   track's sectors on a click. Devices > Disk panel (docked beside the tape panel or
   floating), Shift+F5.
   - **Both drives, 2026-10-30:** a machine with two drives (the SAM, the BBC, the CPC with drive B,
     the Spectrum's +D and DISCiPLE) gets a button per drive at the panel's top, named as its media
     slot ("Drive 1", "Drive B", "Disk (D2)"); the panel then shows that drive's disk, head and queue.
     An 80-track side's grid wraps onto a second line rather than over the key.
   - **The cartridge panel (backlog 15), 2026-10-20:** the same way, for a core with a cartridge port:
     `emu::CartridgeInfo` (the cartridge's name, type, ROM and RAM; how it is set now as labelled values
     and lit lines) and `frontend/cartridge_panel`, `ui/cartridge.rml`. The C64 shows its bank, map
     (8K, 16K, Ultimax, off) and EXROM and GAME, with a freezer's NMI, RAM and Freeze button (the
     controller's "Freeze", so a movie records it); the CPC Plus and GX4000 their lower ROM's bank and
     page and the upper ROM. Devices > Cartridge panel (docked beside the tape and disk panels, or
     floating); "Show the cartridge panel" in the core menu.
4. Tape to disk: the +3DOS writer and the file-copy route (with the boot test), then the snapshot
   route, then multi-load.
   - **4a done 2026-10-13:** `devices/storage/floppy/filesystems/plus3dos` (a standard +3 disk with
     +3DOS headers, written as EDSK), `cores/zxspectrum/tools/tape_to_disk` (the plan: header-and-data
     files, DISK, the loading screen, why a tape needs the snapshot route; the BASIC rewrite of
     `LOAD ""`/`MERGE ""` by type, with the listing) and `vitrine-cli tape-to-disk <tape> [out.dsk]`.
     Tested end to end: a synthetic tape converted boots on a +3 and runs; Rebelstar II too (local).
   - **4b done 2026-10-13:** the tool window (`frontend/tape_disk_tool`, `ui/tapedisk.rml`), opened
     from the tape panel's "Make +3 disk...": the loading screen (rendered from the tape's bytes), the
     route and why, the files as they go on the disk, the rewritten DISK listing, Save disk... and
     Save and insert (through the media path, so it joins Recent). Esc closes it.
   - **4c done 2026-10-13:** the snapshot route. `cores/zxspectrum/tools/snapshot_to_disk` turns
     any snapshot (`.z80`, `.sna`, `.szx`, or the running machine) into a +3 disk, for any 48K or
     128K game:
     - Each bank the game uses is a headerless file, first on the disk, so each starts on a
       sector at a known place. Then come DISK, SCREEN and S1.
     - DISK: `LOAD "SCREEN" SCREEN$ : CLEAR 24575 : LOAD "S1" CODE 24576 : RANDOMIZE USR 24576`.
     - S1 fills the banks that are one value throughout, copies L into two sectors of bank 2 (on
       one track) and jumps to it.
     - L drives the uPD765 itself and reads every bank into place a track at a time, paging each
       in at &C000. It skips only its own two sectors. Polled from bank 2, which is uncontended,
       a byte takes 78 T-states, inside the drive's 112. L then restores the AY, the border, AF',
       BC', DE', HL', IX, IY, I and IM, puts T in a run of one value in an uncontended bank (bank
       2 at &8000, else 0, 1 or 3 paged in at &C000), seeks, sets R and jumps to T.
     - T reads L's two sectors back and sets the game's &1FFD. It then jumps to fifteen bytes
       just below the game's SP: `LDIR` (wiping T back to its value), `OUT` the game's &7FFD (last,
       as T may be at &C000), `POP BC/DE/HL/AF`, `EI`/`DI`, `RET`. Those bytes and the words they pop were written into the bank images
       beforehand.
     - The first version loaded banks through +3DOS and needed banks 3, 4 and 6 free. That ruled
       out real 128K games: Robocop uses all eight. +3DOS also loaded headerless files wrongly
       with the cache off (the directory turned up in the game's memory) and was slow (5 x 16K
       took about 30 s; L reads 128K in about 24 s).
     - Limits: banks 0 to 3 need a run of one value of about 100 bytes for T (Smash TV's bank 2
       has none; its bank 1 does), and the game can't be
       caught in the +3's all-RAM paging. The plan says why when either fails.
     - 48K games run in the +3's 48K mode (&7FFD = &30, &1FFD = &04).
     - `plus3dos::make_disk` now writes sectors with an interleave of 3 (1,4,7,2,5,8,3,6,9).
       +3DOS reads a sector at a time, and with 1-9 in order it missed the next one every time.
       A 16K file now loads in about 5 s instead of 9 s, for both routes.
     - Capture: `SpectrumBase::request_capture()` sets up a snapshot outside the frame, and the
       next opcode fetch fills it in, so the capture is on an instruction boundary and emulation
       is untouched. The `emu::SnapshotExport` service (ServiceId 12) hands it over as `.z80` (the
       new `zx::write_z80`, v3, uncompressed).
     - CLI: `vitrine-cli snapshot-to-disk <snap> [out.dsk]`, and `vitrine-cli run ...
       --save-snapshot f.z80` (one more frame, then the snapshot).
     - The tool: for a tape that needs this route, "Capture the game now" takes the running game.
       It runs one frame through the input chain, so a movie stays in step, then shows the
       captured screen, the files and DISK. It can capture again. `--pause-screen
       tapedisk:capture` presses it for screenshots.
     - Tested: a synthetic 48K snapshot, and a 128K one using all eight banks, boot on a +3 with
       every register, bank and the paging back. A capture round-trips through the writer.
       Starbike (turbo), Robocop (Speedlock, all 128K in use), Midnight Resistance (Speedlock 4,
       128K) and Smash TV (Speedlock 7), all local, were loaded on a 128, captured at their titles
       and converted. Each comes back on the +3 and runs.
     - Not done: the hidden full-speed machine that loads the tape by itself (the user loads it
       in the running machine instead), and the boot-it-now check in the tool.
   - 4d: multi-load. Findings so far (2026-10-14, the TOSEC tapes, local):
     - **Street Fighter II** (U.S. Gold, 128K) loads everything through the ROM: the main code
       `sf2c0` (36K at 28928), then 54 level files `sf2-00`... (505K in all, so three 3" sides at
       least). The game's routine at &A8D9 reads headers with `CALL &0556` until one is named
       `sf2-NN`, then loads its data at the header's address, after paging a bank in at &C000
       (`&7FFD` = &16, &17...). It has "REWIND TAPE TO START OF SIDE A/B" prompts (the tape is two
       sides). It uses bank 7, so +3DOS (whose workspace is there) can't be called mid-game: a disk
       version needs its own uPD765 loader, as the snapshot route has. Banks 1 and 3 are empty at
       the title, but the levels may fill them later, so free RAM for the patch isn't known.
     - **Final Fight** (U.S. Gold, 128K) and **Midnight Resistance** (Ocean, 128K) load with their
       own (Speedlock-style) loaders: no ROM calls to redirect. Both had official +3 disk releases
       (Final Fight on two sides), which TOSEC has.
     - The +3's drive is the 3" EME-150: one side, 40 tracks, 173K usable. More means flipping or
       swapping disks.
     - **Decided (the user, 2026-10-14):** both several 3" sides (the default) and a 3.5" 80-track
       double-sided drive option for the +3 (one 720K disk). Custom-loader multi-loads aren't
       converted; the tool says an official +3 version exists, where one does.
     - **Not multi-loads after all:** Midnight Resistance (Ocean, 128K) loads all of its 128K in
       one go at the start (Speedlock 4), and Smash TV (Ocean, Speedlock 7) is one 51K load. Both
       are single loads in 128K mode, so the snapshot route handles them.
     - **Other 128K multi-loads** (PixelatedArcade's "multi-loader in 128K mode" list, 53 titles,
       checked against TOSEC 2023-09 for an official +3 disk release):
       - With a +3 release: Afterburner, Alien Syndrome, California Games, Darius+, Double Dragon,
         Double Dragon II, Fiendish Freddy's Big Top o'Fun, Gauntlet, Hostages, Motorbike Madness,
         NARC, The New Zealand Story, The Ninja Warriors, North & South, Rainbow Islands, Rick
         Dangerous 2, Shinobi, Turbo Out Run, X-Out, Xenon; and Final Fight.
       - Without: Aaargh!, Ace of Aces, Altered Beast, Black Tiger, Crack Down, Double Dragon III,
         Dragon's Lair, Frank Bruno's Boxing, Hammerfist, Indiana Jones and the Last Crusade,
         Indiana Jones and the Temple of Doom, Infiltrator, Karateka, Karnov, Knight Force, Koronis
         Rift, Lemmings, Meganova, Rastan, The Real Ghostbusters, Skate or Die, Summer Games, Techno
         Cop, Times of Lore, Wild Streets, Wizard Warz, World Class Leader Board, World Games; and
         Street Fighter II.
       - Not found in TOSEC under those names (to check): Bad Street Brawler, The Games: Summer and
         Winter Editions, Gun.Smoke, N.Y. Warriors.
       Which of the ones without a +3 release load through the ROM (convertible, like Street
       Fighter II) and which through their own loaders is still to be checked tape by tape.
     - **Built (2026-10-14): `cores/zxspectrum/tools/multiload`**, the general approach. A
       captured game's calls to the ROM's LD-BYTES go to a disk routine:
       - `CALL`/`JP &0556` with an SCF just before.
       - `&0562`, inside LD-BYTES after its preamble, with an EX AF,AF' just before. Lemmings and
         Skate or Die call it like this; it returns with interrupts off and the border as it was.

       The routine serves the tape's ROM blocks from a "virtual tape" on the disk, in tape order,
       one block per call:
       - Each block is sector-aligned and prefixed with its length.
       - A flag that doesn't match passes the block over and fails, as on tape.
       - The tape wraps round at the end, as a rewind would.

       So the game's own header searches and headerless loads run unchanged. The routine drives
       the uPD765 itself, because the game may use bank 7, where +3DOS keeps its workspace. Its
       byte loop runs from uncontended bank 2, copied there for each read when the routine itself
       is in bank 5.

       The 3" and 3.5" layouts:
       - **3":** side 1 holds the game and TAPE1, and further sides one TAPEn file each. Each starts
         with a label sector. When the wrong side is in, the routine flashes the border in the
         side's colour until the right one is.
       - **3.5":** one double-sided 80-track disk, using the new `plus3_drive` sync option. The
         +3DOS area is on side 0, tracks 0-39; the raw tape follows on the rest.

       A tape in several files (side A, side B) goes on in order. The position the game was
       captured at (side, block) is where the virtual tape starts. Tested:
       - **Synthetic:** a game loading levels by name, with headers through &0556 and data through
         &0562. All levels load, on the 3" set (asking for side 2, then side 1 again for the
         rewind) and on the 3.5" disk (36 levels, onto the second head). Each level's sum checks.
       - **Street Fighter II:** the game's own loader, called directly, loads `sf2-00`, `sf2-14`,
         `sf2-55` and `sf2-00` again byte-exact from the 3.5" disk, and from the four 3" sides with
         the side changes.
       - Core fix found on the way: the +3 split double-sided images into flip sides A and B even
         with the 3.5" drive. It now only does that for the 3" drive.
     - **Every candidate checked (2026-10-14).** All 33 multi-load titles without a +3 release
       were downloaded from TOSEC and classified by their tape blocks. The 17 with ROM blocks
       were loaded on a 128, captured after the first load, converted, booted on a +3, then
       compared with the tape version under the same key presses.
       - **Convert, and their loads work from disk:** Lemmings (reaches "Level 01" after two
         headerless loads), Karnov (reaches play) and Street Fighter II (as above).
       - **Convert, but not yet seen loading:** World Class Leader Board. It waits at "press 0"
         on disk while the tape version goes on. **2026-10-15: refused now** by the BASIC check:
         its line 0 is `... : LOAD "" CODE : GO TO USR 1366` (LD-BYTES called from BASIC, the
         block loading over the stack so that it "returns" into the game), and line 10 has two
         more LOADs (with a SAVE "WCLEADER": a mastering line, most likely never run). Its later
         loads come from game code that doesn't call LD-BYTES in a way the tool recognises;
         finding how would take tracing the game.
       - **Not converted, no room for the routine** (about 940 bytes of one value, outside every
         place a later load writes): Dragon's Lair, Frank Bruno's Boxing, Karateka, Knight Force,
         Meganova, Skate or Die, Wild Streets. Dragon's Lair, Knight Force and Wild Streets
         loaded correctly from disk before the rule was added, but there their routine sat
         where a later load lands. The fix: the routine now keeps out of each load named by an
         `LD IX,nn : LD DE,nn` before a call, or by a CODE header on the tape.
       - **Not converted, turbo or custom blocks still to come:** Altered Beast, Times of Lore.
       - **Not converted, their own loader:** Gunsmoke, Koronis Rift, The Real Ghostbusters,
         World Games. Gunsmoke jumps into LD-START; Koronis Rift and World Games use the ROM's
         edge timing directly.
       - **Custom loaders throughout (16):** Aaargh!, Ace of Aces, Black Tiger, Crack Down,
         Double Dragon III, Final Fight, both The Games, Hammerfist, both Indiana Jones,
         Infiltrator, Rastan, Summer Games, Techno Cop, Wizard Warz.
       - **The banked routine (2026-10-14)** brings in most of the seven "no room" games. They are
         48K games that leave the 128's other banks unused, so the routine goes in one of them
         (bank 3, else 1: uncontended on the +3; "unused" is one value throughout, 0 or the +3 RAM
         disk's &E5), paged in at &C000 while it runs. A resident part of 173 bytes stays in the
         game's memory, near the end of a free stretch in bank 2 (else 5):
         - the entries, which save SP, BC and A in place (no stack: the game's may be at &C000),
           switch to a stack at the top of the routine's bank, page it in and call it; and on the
           way back page the game's bank in, and EI for LD-BYTES (an EI/NOP slot set by the entry);
         - the copies of the 3 bytes before a load's place, with the game's bank in;
         - the byte loop, run in place: it pages in the bank a read is for (the game's for a load,
           the routine's for its own reads) and keeps DE in IX rather than on the stack. In place,
           because a load can cover all of bank 2 (Karateka's 40K from &5F50), where the in-memory
           routine copies its loop. In bank 5 it is contended during the display: fine in Vitrine,
           whose uPD765 waits 256 us for a byte; a real +3 might overrun.
       - **Calls in code that loads later** are redirected too: the tape's blocks are scanned for
         the same calls, patched (the checksum kept right) and laid out again (same sizes, same
         places). Karateka's loader arrives with its 40K block.
       - **Capture on a +3.** A game captured on a 128 or 48K has run on that model's 48K ROM, and
         the +3's ROM 3 differs from both (the part the 48K leaves spare, &386E-&3C96, and some
         patched bytes): Dragon's Lair lost its high-score digits, Knight Force its messages and
         Karateka its text on a +3 disk made from a 128 capture. "Capture as it loads" now
         restarts as a +3 for the capture.
       - **Refused: a BASIC loader with a LOAD still to come** (after PPC/SUBPPC in the program):
         those loads go through the ROM's LOAD, which can't be pointed at the disk.
       - **Results, captured on a +3** (the same keys on the snapshot with its tape and on the
         disk): Dragon's Lair, Frank Bruno's Boxing, Knight Force and Wild Streets behave the same
         from disk. Karateka loads its 40K from disk, then waits at "Pulse PLAY y espacio" (it
         wants the tape's signal before its next load, not through the ROM). Skate or Die is
         refused (its BASIC loads the later parts); Meganova has no room even for the resident
         part (its free-looking stretches are where its levels load).

## The capture and the loading screen (2026-10-14)

The user's points: the disk showed the screen at the capture, not the tape's loading screen; and
Capture had to be pressed the moment loading ended, or the start of the game (its music, say) was
lost.

- **Capture as it loads** (the tool's button, `SnapshotExport::arm_load_capture`, Lua
  `tape.armcapture()` / `tape.takecapture(path)`):
  - The tool rewinds the tape, powers the machine off and on, and types the load: Enter at a
    128's or +3's menu, or `LOAD ""` on a 48K.
  - The core captures the machine each time a tape block's data ends. That is when the block's
    last period (its pause) begins; a block without a pause ends when the next one starts.
  - The capture is taken at the next instruction fetched from RAM. Code in ROM (BASIC, after a
    loader returns to it) carries the 128's ROM addresses on its stack, and a +3's different ROMs
    would not resume them.
  - When the tape has stayed stopped for 10 seconds, the last capture is the game the moment
    loading ended, along with the block that comes next (where a multi-load goes on). Robocop's
    loader stops the tape for nearly 7 seconds between its parts.
  - The buffers are allocated when the capture is armed, never inside a frame.
  - **It goes as fast as it can (2026-10-14).** The machine restarts for the capture with
    **Flash loading** on (below), from the saved machine settings; the user's own setting stays
    saved as it was, so the next reset puts it back. Blocks the ROM loads go in at once. The rest
    of the tape (a turbo or protected loader's blocks) plays with the machine unthrottled until the
    capture is taken. Colony, Street Fighter II and All Hallows capture in about 2 seconds, where
    they took 28-40 at normal speed; the captures are the same block for block.
- **Flash loading** (the Spectrum's sync setting `flash_load`, off by default;
  `hardware/flash_load.*`, ported from Fuse's tape traps, GPL-2.0-or-later). When the 48K BASIC
  ROM's LD-BYTES reaches its first `RET NZ` (&056B) with a standard-speed block next on a stopped
  tape, the block's bytes go straight into memory, the registers are left as the ROM leaves them
  (Fuse's `trap_load_block`), and PC moves to the `RET` at &05E2. The tape moves on to the next
  block. The ROM is recognised by its bytes at &0556, &056B and &05E2 (the 48K, the 128's ROM 1,
  the +3's ROM 3), whatever the model. A turbo or custom block, a part load or a playing tape
  loads for real; so does everything while an RZX recording plays or records. The core's capture
  counts a flash-loaded block as played (`SpectrumBase::flash_loads`, `last_flash_block`).
- **Loader acceleration** (the Spectrum's sync setting `accelerate_loaders`, **on by default**, the
  user's choice; `hardware/loader_accel.*`, after Fuse's `loader.c`, GPL-2.0-or-later). Nearly every
  loader finds each edge with a short loop: INC B (or DEC B) : RET Z, an IN from &FE, a test of the
  EAR bit against C, a jump back; each pass changes only A, F and B.
  - **Recognised** by Fuse's patterns for the known loaders (the ROM's, Speedlock, Alkatraz and its
    variant, Dinaload, Bleepload, Microsphere, Paul Owens, the Search Loader, Digital Integration),
    or by that shape in general (2026-10-15): Ballbreaker II's own loader tests the EAR bit with
    `OR A : AND &40` instead of `RRA : AND &20`, which no Fuse pattern has.
  - **Accelerated exactly** (2026-10-15). A pass's length is measured from two INs in a row; at an
    IN with no edge yet, the passes until an IN would see the edge are counted, B is given what they
    would have made, and the tape jumps to the edge and as far past it as that last pass would be
    (`TapeDeck::cycles_to_next_edge`, `skip_edge`). The IN reads the new level, so the loop ends by
    itself and the loader's own code after it runs: the ROM's border stripes (its `OUT (&FE)` after
    each edge), its handling of C. The loader sees every pulse's true length, so pilots and syncs
    are accelerated as well as data (the ROM's pilot check wants B over &C6, its sync check under
    &D4; a fixed "short" or "long" count can't stand in for those), and so are custom timings and
    raw-pulse blocks (CSW, WAV). A count that would run out before the edge (the loader timing out,
    in a pause) is left to happen in time.
  - **Superseded** (2026-10-14, first version): Fuse's own way, which only touched pulses marked as
    data bits, set B to &00 or &FE, set C's bit 5 and the carry, and did the loop's RET itself. That
    skipped the loader's code after the loop (no border stripes) and left pilots in real time.
  - An edge since the last IN that came by itself is left to the loop (Fuse's bug #387).
  - B is set at the next instruction's fetch (`SpectrumBase::accel_pending_`); the state is in the
    Datacorder's section (v3; v2's first-version fields are read and dropped).
  - Each edge taken counts as loading for auto-stop, which otherwise looks for a loader's tight
    polling (cut short here) and would stop the tape part way through a block.
  - Not while an RZX recording plays or records.
  - What is left of the time is mostly the loaders' own work: the ROM's LD-EDGE counts down a
    358 T-state delay before it samples, every edge. All Hallows' first header: 295 frames plain,
    141 accelerated (50 of them its 1 s pause).
  - Measured (frames to the capture as it loads on a 128, flash loading off; the same block and
    screen as without): All Hallows (ROM) 15312 to 7127, Colony (custom) 13820 to 6575,
    Infiltrator (Alkatraz) 7908 to 5297, Aaargh! (Speedlock 7) 12676 to 4948, Ballbreaker II 12547
    to 5901.
- **Fast tape loading** (the machine's menu › Devices › Tape loading: Normal or Fast, **Fast by default** since 2026-10-15, as Fuse's fastload is; any core
  with a tape): while the tape plays, the GUI runs the machine unthrottled, a frame at a time
  through the input chain, so every loader works and movies are the same either way. BizHawk's
  ZXHawk has the same idea ("Turbo Loading", several machine frames per host frame) but has to turn
  it off for movies; here it needs nothing turned off. Not while a video is recorded.
- **Loading screens**, the first of:
  1. The tape's own blocks (`find_loading_screen`, `vitrine-cli tape-screen`), as
     screen-extracting tools find them:
     - a 6912-byte block (or 6913/6914 with its flag and checksum, or 6911, one attribute short);
     - Speedlock's 6144-byte bitmap with its 768-byte attributes up to four blocks later;
     - the screen's part of a CODE file whose header loads it over 16384.

     A candidate counts only if it is a picture: its attributes are not all one value, and at
     least 8% of its bitmap is 0x00 or 0xFF. Every real screen tried has 16% or more, while
     encrypted or compressed ones (Speedlock 4 and 7, Alkatraz) have none. This finds 16 of the
     55 local tape files, with no false ones; most of the misses are side Bs and protected tapes.
  2. The screen as loading left it (`SnapshotExport::tape_loading_screen`): what is on screen
     when each block's data ends. However the loader drew it (in one go, in parts, line by line),
     it is complete then and not yet touched by the game.
  3. Spectrum Computing's `.scr`, through ZXInfo: the artwork service now fetches the "Loading
     screen" screen dump with the box art (cache version 3).
  4. The capture's own screen.
- **Limits found:**
  - **Starbike** won't run on a +3 at all after loading (its start-up resets the machine). Only
    a capture taken later, at its title, after that start-up code has run on the 128, makes a
    working disk. "Capture now" stays for that.
  - A capture made on a 128 while the game is still being started by 128 BASIC can't resume on
    a +3, because the editor ROMs differ.

## Decided (the user, 2026-10-13)

- **Panels:** both docking (making room beside the picture, like the on-screen keyboard) and
  floating over it; a setting chooses.
- **Tape to disk:** a separate tool window, opened from the tape transport panel.
- **Snapshot conversions** target the +3 only (128K mode): a user who drops to 48K mode loses the
  disk drive anyway. Per-game exceptions can come later.

## Panels on every machine (2026-12-27)

`src/host/media/drives.h` lists a machine's drives from its media slots: floppy drives, hard disks, CD drives, memory cards.
A core that describes its disks itself (`emu::DiskInfo`) is asked first. For any other drive the media library reads the
image, on a thread of its own and once for each disk, so a new core has the panel without doing anything. What the panel
says then is what was on the image when it went in: what the machine has written since doesn't show.

The motor comes from `emu::DriveActivity`, and the head's track where the core gives it (`Drive::cylinder`). A cartridge
slot works the same way without `emu::CartridgeInfo`: the panel has the name and the size only. Machines that wind their
tape themselves (HP-85, Sega AI, Poly-88) use `cores/shared/automatic_tape.h`. The `[drives]` tests check that no slot of
any model is left without its panel.
