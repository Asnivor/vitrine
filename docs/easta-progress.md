# IQ 151, Ondra, Juku and A 5105: progress

Working document of branch `cl/easta`; removed in its last commit.

- **IQ 151:** core, media, tests, cards written.
- **Ondra:** core, media, tests, cards written; loading keys to check with real tapes.
- **Juku:** core, media, tests, card written.
- **A 5105:** core, media (cassette, BAS, disks with SCPX), tests, card written.

**Shared changes:** `DiskGeometry::fm`; `Z80TapeSkip::PollLoop::step`; `DiskLight` in `disk_station.h`; the AnaDisk reader; CP/M of Robotron's 800K disks.

**Built last:** c19b02f. Nothing after it is compiled; the next build request goes from the branch's head.

**Seen with c19b02f:**

- IQ 151: BASIC runs, and a BASIC text loads with MLOAD. CP/M didn't start: wrong drive units, motors off (changed since).
- Ondra: Jetpac, Galaxians, Jet Set Willy and Tenebra load and start. A `.bin` loaded but didn't start (changed since).
- Juku E5104: BASIC, EKDOS, Arkanoid, Robbo, Boulder and Indiana Jones run, the last with sound. Tetris and Xonix reach
  their menus. Digger wants a RAM disk.
- Juku E5101: BASIC runs; no disk starts, because monitors 32 and 43 look for the controller on a card at &30 to &35
  (written since, from the monitor's code; monitors 24 and 3.3 invert its data, also written since).
- Juku monitors: 31 starts EKDOS. 24 reads the keys otherwise. 3.3 runs its BASIC with the cartridge out, and prints
  `?14` without end with it in. 43 needs a PC's keyboard, which isn't emulated.
- A 5105: games from tape, SCP disks, BASIC disks and Cross Chase run.

**To do, in this order:**

1. `src/host/typing/loading.cpp`: the A 5105 is ready at about frame 340 with the disk unit, not 150; look without it.
2. `src/host/shelf/recognise.cpp`: it sees only a file's first bytes, so the IQ 151's `.hex` and larger Ondra `.bin` and
   `.tap` files fail their whole-file checks. Read the hex to its last complete line. A `.BAS` in an A 5105 folder isn't
   taken either; an MSX's looks the same, so go by the folder.
3. Ask for the build: `[iq151],[iq151_tape],[ondra],[ondra_tap],[juku],[a5105],[a5105_tape],[anadisk],[cpm-disk],[osborne],
   [kaypro],[qx10],[media],[typing],[shelf],[allcores],[input],[presets],[z1013],[d88],[bk],[pasopia],[newbrain],[floppy]`.
4. With it: the IQ 151's CP/M disks, hex games and AMOS; the Ondra's `.bin`; the E5101's disks; typed characters.
5. The documents' Status lines, section 8 and `docs/firmware.md`; then `suite` and `debug` builds.

**Documents** of all four are written; each section 8 waits for the first runs. `docs/firmware.md` waits for
`vitrine-cli firmware --markdown`.

**The Ondra+ ROM isn't shipped**: it contains ViLi and Tesla's BASIC, which its MIT licence can't cover (`docs/ondra.md`,
section 4).

