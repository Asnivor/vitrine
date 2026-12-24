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

**Since then, by hand with the same program:** a dozen IQ 151 games from hex, AMOS, MIKOS and Ondra+ tapes, the A 5105's
notes (section 8 of each document). The shelf's recognition and typed loading are corrected.

**To do, in this order:** (the build is asked for, 1 to 3 are done)

4. With it: the IQ 151's CP/M disks, hex games and AMOS; the Ondra's `.bin`; the E5101's disks; typed characters.
5. The documents' Status lines, section 8 and `docs/firmware.md`; then `suite` and `debug` builds.

**Documents** of all four are written; each section 8 waits for the first runs. `docs/firmware.md` waits for
`vitrine-cli firmware --markdown`.

**The Ondra+ ROM isn't shipped**: it contains ViLi and Tesla's BASIC, which its MIT licence can't cover (`docs/ondra.md`,
section 4).

