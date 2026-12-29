<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The jukebox: an AY player, and music ripped from tapes and disks

**Status:** design 2026-10-16; the first parts built 2026-10-17. Requested by the user:
- an AY player that loads `.ay` files and plays them;
- one that also finds AY music in tapes and disks by heuristics;
- built as a top-level "jukebox" that handles AY, possibly beeper music, and later the music formats
  of the machines Vitrine adds;
- and ripped music must export as `.ay` files.

**Built (2026-10-17):**
- **The `jukebox` core** (`src/cores/jukebox/`, §2-3; `aymusic` until 2026-10-18): the `.ay` reader and writer (`ay_file.*`), and
  the player machine.
  - It runs the Spectrum and CPC buses, found from the ports, with the beeper and a level meter for
    video.
  - Songs are the media slot's positions; the Next/Previous Track buttons move between them.
  - Its "AY registers" memory domain shows the chip's registers at each frame's end.
  - Every file in Project AY's archive (1,175 of them: 961 Spectrum, 214 CPC) parses and plays.
    Only 3 are silent at 5 s (the hidden test `[.jukebox-archive]`, with the archive in
    `tests/data/local/ay`).
- **The `jukebox` component** (`src/jukebox/`, §2, §4):
  - `Track` and `tracks_in` (the songs of a file);
  - `Player` (the length, the fade-out and the end on silence, applied to a copy of the core's
    sound);
  - `render`.
- **Method B ripping** (`src/jukebox/rip/`, §5.2):
  - `AyRipper` follows calls and interrupts as a shadow stack (`ExecHooks::set_step_hook`) and sees
    the AY writes (`set_port_write_hook`).
  - It takes a tune once the interrupt has played it for 3 s, with the memory as the frame it began
    started. On a 128, the bank the music played from goes at &C000.
  - `verify` plays each routine on the path back as an `.ay` and keeps the one that reproduces the
    game's registers.
  - The `.ay` it writes starts with an INIT that sets the AY's registers as they were.
  - `rip_media` loads the media on the right model and starts it (the 128 or +3 menu, LOAD "",
    TR-DOS's RUN). If nothing plays for 6 s, it tries Space, Return, 1 and 0 in turn.
- **The CLI:**
  - `vitrine-cli jukebox list <file|folder>`
  - `vitrine-cli jukebox render <file> [--track N] [--seconds S] --dump out.wav|.flac`
  - `vitrine-cli jukebox rip <tape|disk|snapshot> [out.ay] [--sync machine=M] [--frames N] [--tunes N]`
- **First result:** *Final Fight* (U.S. Gold, 128K) from its tape. The tune is found at frame 7,266
  (player &F000, called from the IM 2 handler at &7070, music in bank 4). The `.ay` reproduces 100%
  of 500 frames of the game's AY registers, and it plays in any `.ay` player.

- **The GUI (2026-10-17):** the user decided that the jukebox is reached from a launcher card *and* from
  inside a running machine. Exports go to `userdata/jukebox/`. A player for loose tracker modules
  (`.pt3` etc.) is wanted. The user asked that a scan *shows* what it found, leaving what to keep to
  them.
  - **The "AY music" launcher card** opens the player.
  - **The player's screen** (drawn by the core, with its own 5x7 font, so it shows in captures and
    dumps):
    - the track and the time;
    - per channel, its note, volume, and tone/noise/envelope;
    - the beeper;
    - the shared noise and envelope settings;
    - the song's progress.
  - **A Now playing panel** (`frontend/now_playing`): the song, author and notes, the file's songs to
    click, and Previous/Next. The core reports the song through `MediaBay::position`.
  - **The music finder** (`frontend/music_browser`, `app_jukebox.cpp`) scans a tape, disk or snapshot
    on a worker thread with a Spectrum of its own. You reach it by:
    - opening a game's tape or disk in the player (Insert, or dropping it on the window);
    - the player's core menu;
    - a running Spectrum's core menu, "Find the music in this game…" (its last inserted medium, on
      its model).
  - **The finder's window** shows live progress, then each tune: when it starts in the game, its
    player and bank, and how exactly it plays back. You tick tunes, play them, and choose:
    - **Open in the player:** save them as one `.ay` and open it;
    - **Save as .ay;**
    - **Render WAV.**
  - **Dev option:** `--find-music <file>`.
  - **The jukebox window** (2026-10-17, the user's request for transport controls and file management):
    - **Transport:** Previous, Restart, Play/Pause, Next, with the time and progress. The core
      reports the song's time through `MediaBay::position_frames`.
    - **The file's songs**, each with + to add it to the playlist.
    - **File actions:** Save file as…, Export song… (WAV, FLAC, MP3, Ogg; `host::make_audio_writer`
      encodes through ffmpeg), and All to playlist.
    - **A playlist** of songs from any files, with Up and remove. It plays, saves as one `.ay`
      (`jukebox::build_playlist`; identical blocks are shared, and it is refused past the format's
      64K), exports as one recording, or clears.
  - **Ripping, improved the same day:**
    - Every Spectrum format, zipped or not. A zip is tried on the 128, +3 and Pentagon in turn.
    - TR-DOS disks without "boot" are started with `RUN "name"` of their first BASIC program, read
      from the catalogue, with keys held long enough for TR-DOS.
    - Music played from the main program once a frame (*Chronos*, from its BASIC loop) is followed
      like interrupt music, and the routine nearest the writes that plays back wins.
    - A second start at the first audible frame, for games that start the player before the tune
      (*Renegade* +3: 2% became 100%).
    - A tune heard again from the same player and bank is the same tune, not a new one.
    - **Beeper music** (the user asked, for *Chronos*, Tim Follin's 48K beeper score):
      - A frame with 40 or more speaker toggles, three frames running, is music.
      - At the next instruction boundary the whole machine is taken: memory, and every register
        through the Debuggable service (which now includes IM and IFF1/2).
      - The `.ay` (player version 3, beeper) has an INIT that restores the registers and jumps back
        into the loop: the tune carries on as in the game.
      - When the loop runs with interrupts on, the game's handler time is measured and a handler of
        the same length is put at &0038, so the tempo holds.
      - The check compares the speaker's changes per frame (game vs `.ay`). 70% of frames within 5%
        keeps a tune: they drift within a frame. *Chronos*: 79%, and its second-by-second pitch
        activity matches the game's.
      - The key nudge counts beeper music as music: it no longer presses a key over a beeper title.
  - **Channels in the jukebox window** (the user asked):
    - A, B, C and the beeper, each with Mute, a level in 10% steps (0-200%) and Reset.
    - They are the AY player's cosmetic settings (`gain_a` to `gain_c`, `mute_a` to `mute_c`,
      `beeper_volume`, `mute_beeper`). They are kept in the config, and they change what is heard and
      exported, never the chip.
    - `Ay3891x::set_channel_gain` scales a channel's entries in the volume tables. At 100% they are
      unchanged, so the Spectrum's sound and the golden digest are untouched.
    - The user noted that "AY player" may need a new name once other sound chips arrive.
  - **ProTracker 3 modules** (`.pt3`, from ProTracker 3.x and Vortex Tracker II; the user asked for
    loose modules):
    - `devices/sound/music/tracker/pt3.*` is a native player: the module is read whole, and its patterns are decoded
      as it plays, a channel at a time, as the replay routine does.
    - The per-line logic, frequency tables and volume tables come from ZXTune (LGPL-3.0, credited).
    - The core feeds the player's registers to the same AY each frame (R13 only when a note sets the
      envelope), so the screen, channels, export, states and determinism all work as for `.ay`.
    - A module's length is found by playing it silently to its loop point (exact, in microseconds),
      with a 5 s fade into the loop.
    - **Checked against ZXTune's own register dumps** of two modules (its regression files,
      `*.debugay`, local in `tests/data/local/pt3`): every frame identical (4,720 and 1,400 frames).
    - A playlist holds `.ay` songs only: a module has no Z80 player to go in an `.ay`. Modules export
      as audio.
  - **ProTracker 2 and Sound Tracker modules** (`.pt2`, compiled `.stc`; added 2026-10-17 at the
    user's request):
    - `devices/sound/music/tracker/tracker.*` holds the common interface: a `TrackerModule` (title, author, the
      tracker) makes a `TrackerPlayer`, which gives each frame's registers and saves its own state. PT3
      is a `TrackerModule` too, and the core and jukebox only see the interface.
    - PT3 is known by its header; PT2 and STC have none, so the extension says which format to read,
      and the module must then read consistently (positions, pattern and sample offsets in range).
    - Ported from ZXTune as for PT3 (`protracker2.cpp`, `soundtracker.cpp`, their format readers and
      the frequency tables), with the same register handling: registers persist between frames, R7 is
      rebuilt each frame, R13 is written only when set.
    - **Checked against ZXTune's dumps** (`13.pt2`, `Agent-X_-_Film_Music_002.stc`, local): every
      frame identical, in the same test as the PT3 modules.
    - Other formats (SQT, ASC, PSC, ST3...) would follow the same pattern.
  - **Two-sided tapes** (the user: side B is usually where the level data lives, often duplicated):
    - `rip_media_set` and `rip_images` scan a game's several media together.
    - Tape sides are first played through in one machine: when a side has run out, the next goes in
      for the loader (side B's levels load only after side A).
    - Then each later side is scanned alone, for sides with a loader of their own.
    - `remove_duplicates` drops a tune that is the same music as one found before. AY tunes are the
      same if their registers agree frame for frame over at least 4 s, tried up to a second apart;
      beeper tunes if their speaker changes agree in 95% of frames.
    - The finder takes several files (or a zip of the sides), and a running Spectrum scans every
      medium in its drive's queue. Names drop "- Side A".
    - Robocop's sides showed a tape-loading fault rather than a ripping one (backlog 12).

**Done (2026-10-18): one Jukebox core for every sound chip** (§7a):
- `aymusic` is now `jukebox` (`cores/jukebox/`). The old id still finds it (`find_core`), and a
  config's `cores/aymusic` settings move to `cores/jukebox` on load.
- **VGM/VGZ logs** (`devices/sound/music/vgm/vgm.*`, from the VGM 1.71 specification): the AY (&A0) and the
  SAA 1099 (&BD) play from their writes; other chips' writes are passed over, and a log with none of
  ours is refused. A log runs on its own clock (4,410,000 Hz: 100 per 44.1 kHz sample, so every write
  lands on its exact sample), 88,200 a 50 Hz frame. One track per log, its length from the header,
  with a 5 s fade if it loops. The GD3 tag gives title, game, system and author.
- **The SAA view:** six channels, each a left and right level bar, its note, tone/noise, envelope.
- **Per-chip mix rows** in the jukebox panel: the AY's A-C and the beeper, or the SAA's 1-6
  (`saa_gain_n`, `saa_mute_n`), chosen from the core's "Chips" domain (bit 0 AY, bit 1 SAA).
- **Reverb** (`devices/sound/reverb/`, after Freeverb): off by default; the panel's Reverb row turns
  it on and shows Room, Damping, Level and Width. Applied to the core's output only, never in a state.
- Tests: `cores/jukebox/tests/vgm_tests.cpp` (header and GD3, gzip, write timing and loops, AY and SAA
  tones, a muted SAA channel, state reload with both chips, the reverb's tail, the old id).

**The SN76489 (2026-10-18):** VGM logs of the SN76489 play (header &0C its clock, &28-&2B its noise
variant: the taps, the register's length, and whether a period of 0 is 1024; command &50 its byte), on
the BBC Micro's device made configurable (`Sn76489::set_variant`), so Sega's and others' logs play with
their own noise. The SN view: three tones (their notes) and the noise (white or periodic, its rate),
each an attenuation bar. Mix rows "Tone 1-3" and "Noise" (`sn_gain_n`, `sn_mute_n`; the "Chips" domain's
bit 2). The BBC Micro reports its chip through `SoundChipLog`, and `jukebox rip` takes the BBC's media
(.ssd, .dsd, .uef): a Model B boots a disc with SHIFT+BREAK or CHAINs a tape, and the music is looked
for after that (the power-on beep isn't it). Since the SN76489 has no registers to read back,
`VgmRecorder` follows its latches from the bytes, and a rip starts by setting every latch.

**E-Tracker modules (2026-10-18)** (`devices/sound/music/tracker/etracker.*`, ported from ZXTune, LGPL-3.0):
- Known by "ETracker (C) BY ESI." at offset 10, whatever the file is called; the open dialog offers
  `.etc`, `.m`, `.sng` and `.cop` (no one extension is standard).
- As ZXTune does, the patterns are read into lines when the module opens; each frame builds the SAA's
  registers afresh (levels, tones, octaves, mixers, noise clocks) and writes those it set, plus an
  envelope when a line asks. A module plays on the SAM's 8 MHz SAA, on the VGM clock.
- Tests (`src/cores/jukebox/tests/etracker_tests.cpp`): a module assembled byte by byte (note and sample, rest,
  transposition, envelope, noise, loop, length), the core with a state reload, and a real module
  from the Poker 18 disk (TOSEC, local: `tests/data/local/samcoupe/etracker/`).
- Not checked against ZXTune's own output: there are no register dumps of an E-Tracker module to
  compare with, as there were for PT3.

**VGM logs from a running machine (2026-10-18):**
- A new core service, `emu::SoundChipLog`: while on, the core keeps the frame's chip register writes,
  each at its T-state (room set aside when logging starts, so `run_frame` allocates nothing), and
  reports its chips and clocks. The SAM Coupé (the SAA 1099), the Spectrum (the AY, on the 128K
  models and the AY interface) and the CPC (the PSG, including the Plus ASIC's DMA writes) have it.
- `jukebox::VgmRecorder` (`src/jukebox/rip/vgm_recorder.*`) turns them into a VGM: every write at
  its exact 44.1 kHz sample. `whole()` is everything recorded; `rip()` starts at the first audible
  frame, finds the loop where the chips' registers repeat (`loop_length`, as the .ay ripper does),
  and ends one time round it with the loop point set.
- CLI:
  - `vitrine-cli jukebox rip game.dsk out.vgz --core samcoupe` boots the medium, presses a key in turn
    while nothing sounds, records four minutes (`--frames`) and writes the rip. For the Spectrum
    (`--core` left out) it loads the game as the `.ay` ripper does (the 128's menu, LOAD "", TR-DOS).
  - `vitrine-cli run --core samcoupe --media 0=game.dsk --frames 12000 --vgm out.vgz --vgm-mode rip`
    records a run as it goes (`--vgm-mode whole` keeps everything).
  - `.vgz` gzips the log (`common::gzip`).
- Checked on Manic Miner (SAM, TOSEC): the music starts at frame 687 and loops after a 19 s intro
  every 68 s. Played back in the jukebox, its loudness every tenth of a second matches the SAM's own
  sound (correlation 0.995 over 20 s).
- Final Fight (Spectrum 128, tape): music from frame 8,771, a 32 s intro then a 33 s loop.
- Tests: `tests/unit/jukebox/vgm_recorder_tests.cpp` (a SAM booting a program that steps a tone each
  frame: the whole log's length, the rip's start and 256-frame loop, the jukebox playing it back);
  `cores/amstradcpc/tests/cpc_vgm_tests.cpp` (BASIC's SOUND: its period, volume and end logged).
- Seen while testing, and settled:
  - Midnight Resistance's loader runs eight minutes at the tape's speed (its countdown says so;
    loader acceleration runs the host faster, not the tape), so the ripper gave up mid-load. Frames
    while the tape plays no longer count against `--frames` (up to 15 minutes of loading), and no keys
    are pressed while it plays. Its tune is now found at frame 17,826 and reproduced 100%.
  - The local Smash TV `.tap` is an incomplete dump: a trainer's BASIC loader and three small blocks;
    its `RANDOMIZE USR 27000` returns to BASIC ("0 OK, 70:1") with no game on the tape.

**Any jukebox tune as a VGM (2026-10-18):** the jukebox core logs its own chips too, so
`jukebox::export_vgm()` plays a track (an `.ay` song, a PT3/PT2/STC or E-Tracker module), records it
and rips it as above. The jukebox panel's *Export song…* offers "VGM log" and "VGM log, gzipped"; the
CLI takes `vitrine-cli jukebox render tune.pt3 --dump tune.vgz`. A value a register already holds is
left out of the log (the players write every register every frame), except where the write itself
does something (the AY's envelope shape, the SAA's envelopes and control). Test: an E-Tracker module
saved as VGM and played back gives the module's SAA registers frame for frame.

**CPC media in the music finder (2026-10-18):** the CPC's discs share the +3's image formats, so a
medium is told by its contents (`jukebox::is_cpc_medium`): a `.cdt`, a `.cpr`, a `.sna` with "MV - SNA",
or a disc whose first track numbers its sectors as the CPC's formats do (&C1-&C9, &41-&49; the +3's
1-9). Those are played on a CPC (a tape on the 464, a disc on the 6128, a cartridge on the GX4000),
started by typing `RUN"` (the disc's DISC program, else its first BASIC or binary file; `|CPM` for a
disc with no AMSDOS files), and ripped as a VGM log; the browser offers it to play, save (`.vgz` in
the jukebox folder) or export as audio. `jukebox rip` does the same from the CLI. Checked on The Living
Daylights (CPC, TOSEC): music from frame 1,181, a 12.8 s loop.

**In the GUI:** *Video → Record sound chips (VGM)…* records a running machine's chips from then until
*Stop recording* (or the machine is closed), the whole log as played, to `.vgz` or `.vgm` in the
videos folder. It goes frame by frame with the A/V dump, so rewound frames are recorded as played.

**TurboSound modules (2026-10-31):** a file of two modules for two AYs, then a 16-byte footer (the first's type and
size, the second's, "02TS"; ZXTune's `turbosound.cpp` read for the layout), reads as one module: its player gives
both chips' registers each frame, and the jukebox plays the second module on a second AY set up as the first (its
volume, gains, DAC and stereo). The display and the VGM log show the first chip. Tested with two local PT3s joined.

**Not yet:**
- gapless play and the library;
- Method A (player signatures) and Method C (savestate tracks for beeper and multi-bank music);
- rip while playing.

(Done since: loop detection, in the VGM rips above (`VgmRecorder::rip`: where the chips' registers repeat); several
tunes per game in the GUI's music finder, which takes every tune it hears in the time, while the CLI still stops
at `--tunes`, default 1.)

## 1. What the user gets

The launcher gains a **Jukebox** card beside the systems. It opens a player window drawn in the same
RmlUi shell, with these parts:
- **A library:** `.ay` files, folders of them, and tracks ripped by Vitrine. They can be grouped by
  file, by game, or by author.
- **A transport:** play, pause, previous and next, and a seek bar (by frames, see §4.3).
- **A visualiser:** the three AY channels' levels, with the tone, noise and envelope shown per
  channel. Nice to have, but it costs little (§4.4).
- **Track facts:** the title, author and comment from the `.ay` file, the length, and the loop.
- **Export to audio:** WAV or FLAC through the A/V dump that longplays already use. Vitrine's
  product is audio fidelity, so a clean render of a game's music is a natural addition.
- **Rip music from…:** a tape, a disk or a snapshot (§5). It produces new library tracks, and
  **exports them as `.ay` files** (the user, 2026-10-16: ripped music must be exportable as `.ay`).
  An export is a standard ZXAYEMUL file, with the game's name as the misc text, a track per tune, and
  the length found by loop detection. It plays in other `.ay` players (aylet, AYEmul, ZXTune), and
  Vitrine's `.ay` writer is tested by reading its output back through our own parser and against
  aylet's loader rules. Tracks that only Method C can hold (§5.3) can't become `.ay`; the export says
  which, and why (beeper engine, paged 128K music).

Everything is reachable headlessly first (CLAUDE.md: every GUI feature through the host):
- `vitrine-cli jukebox list <file.ay>`
- `vitrine-cli jukebox render <file.ay> --track N --seconds S out.wav`
- `vitrine-cli jukebox rip <tape|disk|snapshot> [--out dir]`
- the same through Lua (`jukebox.*`) and the remote protocol.

## 2. Where it lives: a player is a core

The cheapest route that keeps every existing facility is this: **a music format is played by a
core.** An `.ay` file is Z80 code plus a sound chip, so playing it means running a small machine. That
machine is exactly what an `emu::Core` already is:
- it produces audio frames;
- it has deterministic state (so seeking is a savestate, and a rewind buffer comes free);
- `host::Session` already pipes its audio to the speakers, the A/V dumper and automation.

- **`src/cores/jukebox/`**, a core called "Jukebox" (`jukebox`; it was "AY music", `aymusic`). It is a tiny Z80 machine with an
  AY, a beeper and 64K of flat RAM, after the ZXAYEMUL rules (§3). Its media slot takes `.ay` files.
  Its video is the visualiser, drawn by the core into its frame, so it shows in any build, the CLI
  capture included. A sync setting picks the clock (the Spectrum's 3.5 MHz or 1.77345 MHz AY; the
  CPC's 4 MHz or 1 MHz AY), and port autodetection picks the bus, as aylet does (§3.3).
- **`src/jukebox/`**, a new top-level component (`vitrine::jukebox`, target `vitrine_jukebox`). It has
  no UI and sits beside `host`. It holds:
  - **the library:** scanning folders, the metadata index and the playlists. It lives in the config's
    `jukebox/` and a cache file beside the artwork cache.
  - **the track model:** a `Track` is a source, an entry (a sub-song) and metadata. It is played by
    opening a `host::Session` on the right core.
  - **the rippers (§5):** they take any machine core's media, run it, and produce tracks.
  - **the format registry:** extension and sniffing → which core plays it. New machines register
    their own formats (a CPC `.ay`, a future `.ym`/`.psg` register dump, `.vgm` for a console core,
    SID for a C64 core).

The frontend gets a **Jukebox screen**. It is a front end to `jukebox::Player`, which wraps a
`Session` and adds track changes, a fade-out, silence detection and gapless queueing. **No player
logic goes in the frontend.**

**Why not one bespoke "music engine" outside the core contract?** It would duplicate audio output, the
dumper, states, Lua and the remote protocol. A core costs a factory, a schema and a `run_frame`.
Ripped tracks that need the real machine (§5.3) are played by the machine's own core in the same
way, so the jukebox has one code path for both.

## 3. The `.ay` format (ZXAYEMUL)

### 3.1 Origin and references

Patrik Rak designed the format for DeliAY (DeliTracker on the Amiga). James McKay brought it to the
PC (AYPlay, and the AYMakeR/AYSplitR tools). It is the format of Project AY, World of Spectrum's
archive of Spectrum and CPC music: about 7,000 files. The full specification is in the AYMakeR zip on
World of Spectrum. The references used here:
- **aylet 0.5** by Russell Marks and Ian Collier (GPL-2.0-or-later; compatible: read as reference,
  and port only with the licence's notice kept). Its loader and the player stub are summarised below.
- The AYMakeR documentation, for the parts aylet leaves out (the `I` register; player versions).
  It still has to be fetched and read before building, and the points below marked "check" depend on it.

### 3.2 The layout

All words are **big-endian**. "Pointers" are signed 16-bit offsets from the pointer's own position.

| Offset | Field |
|---|---|
| 0 | `ZXAY` (file ID) |
| 4 | `EMUL` (type; `AMAD` is a rarer FXM-like type that aylet doesn't play: out of scope) |
| 8 | file version |
| 9 | player version: 0 unknown, 1 and 2 (2: the first 256 bytes are filled with RET), 3 (full Z80 and the beeper) |
| 10 | pointer to a special player (unused: always 0) |
| 12 | pointer to the author (ASCIIZ) |
| 14 | pointer to the misc text (ASCIIZ) |
| 16 | the number of songs − 1 |
| 17 | the first song to play |
| 18 | pointer to the song table: per song, a pointer to its name and a pointer to its data |

Song data:

| Offset | Field |
|---|---|
| 0–3 | the channel map: which of A/B/C/noise the Amiga's four channels take (ignored on a PC) |
| 4 | the length in frames (0: unknown) |
| 6 | the fade length in frames |
| 8 | HiReg and LoReg: every register pair starts as Hi:Lo (AF, BC, DE, HL and the shadow set; IX = IY = HL) |
| 10 | pointer to the points: stack, INIT, INTERRUPT (words) |
| 12 | pointer to the blocks: address, length, offset (an offset is a pointer), ending at address 0 |

### 3.3 The player procedure (from aylet)

1. **Memory.** &0000–&00FF are filled with &C9 (RET), &0100–&3FFF with &FF, and &4000–&FFFF with 0.
   &0038 is &FB (EI).
2. **The stub at &0000.**
   - With no INTERRUPT: `DI; CALL init; loop: IM 2; EI; HALT; JR loop`.
   - With an INTERRUPT: `DI; CALL init; loop: IM 1; EI; HALT; CALL interrupt; JR loop`.
   - A zero INIT means the first block's address.
3. **Blocks.** Each block is copied to its address, with the length trimmed to the file and to 64K.
4. **Registers** as in §3.2. `I` is 0 in aylet, but the AYMakeR spec gives **I = 3** (check). With
   I = 3, IM 2 vectors through &03FF/&0400 (&FF &FF) to &FFFF. SP is the stack point and PC is 0.
5. **Interrupts** come at 50 Hz: 69,888 T-states on the Spectrum. On the CPC it's 4 MHz / 50.
6. **Ports.**
   - **Spectrum:** an exact match on &FFFD (select) and &BFFD (write). With a low byte of &FD, the
     high bits are masked (&C0 select, &80 write), for loose conversions.
   - **Beeper:** port &FE, bit 4.
   - **CPC:** port &F4 latches the data, and &F6 writes it (bits 7–6 = 10) or selects (11). The first
     &F4 output switches to the CPC's clock and frame. A Spectrum port seen first rules the CPC out.
   - Every IN reads &FF.

Our Z80 is cycle-exact and our AY is the one the Spectrum core uses, so a `.ay` track sounds as the
Spectrum core does. That is better than aylet, whose AY and beeper are approximate.

### 3.4 What the core needs that the Spectrum core doesn't

- **No contention and no ULA:** this is a flat 64K machine.
- **The visualiser** as video: the registers sampled per frame. Envelope and noise use are read from
  the mixer register.
- **The track as a sync setting** (`track`). A track change rebuilds the machine, as any sync change
  does, so states and movies stay well defined.
- **The length and fade** come from the file. When the file gives 0, silence detection takes over
  (aylet: N seconds of no AY change and a flat beeper).

## 4. The jukebox player

### 4.1 Gapless and fades

Each track runs in its own `Session`. Pre-rolling the next session a second early, and cross-fading
or butting them together in the host's audio path, gives gapless play. The fade-out at the track's
length is applied in the jukebox's mixer, never in the core. The core's output stays the exact
emulation, so a render is reproducible.

### 4.2 Loop and length detection

Many tracks loop forever. Two heuristics, both cheap with a deterministic core:
- **Register stream:** hash the 14 AY registers each frame. A repeat of a window of N frames (with
  N ≥ 2 s) that recurs marks the loop. The length is then intro + one loop, plus the fade.
- **Memory:** the player's song-position bytes repeat. This is used only when the register test is
  ambiguous (arpeggio-heavy tunes).

### 4.3 Seeking

Seeking is a savestate every few seconds, kept as the track plays (the rewind buffer already does
this), then a run-forward to the target frame. This is instant in practice: the AY core runs at
hundreds of times real time.

### 4.4 The visualiser

The core draws it into its own frame, so it is in captures and video dumps:
- per channel, the tone period as a note name, the volume bar, and the noise and envelope flags;
- the envelope's shape.

A scope view per channel needs the chip's per-channel output. That is a small addition to
`Ay3891x`: a tap, debug only, that never changes the mix.

### 4.5 The AY or the YM (2026-10-29, backlog 16)

Much Spectrum scene music (Vortex Tracker II's PT3 modules, zxart.ee's) was written for the YM2149F, the Yamaha
version of the AY that many Pentagons and clones had. Its volume steps differ: its quiet ones are quieter, and its
two lowest are silent. The jukebox's setting "AY chip's sound" picks whose steps the music is heard through:
Automatic (the YM where the file says so, a VGM's header; else the AY), the AY-3-8912, or the YM2149F. It changes
only what is heard, so it can be switched while a tune plays; a tune saved as VGM records the chip heard. The
levels are measured ones: Lion17's for the AY (as ZXTune has them) and ayumi's for the YM (ZXTune's agree within
3%); see `devices/sound/ay3891x/README.md`.

## 5. Ripping music from tapes and disks

**The aim:** given a game's tape, disk or snapshot, produce its tunes as jukebox tracks, and as
`.ay` files where the format can hold them. Two independent methods; the second covers what the
first can't.

### 5.1 Method A: recognise the music player's code (static)

Most Spectrum music in games and demos is a tracker module (Sound Tracker, ProTracker 2/3, ASC Sound
Master, SQ-Tracker, Pro Sound Creator, Fast Tracker, Global Tracker...) **compiled together with its
replay routine**. The replay routines are standard and recognisable by their code.
- **ZXTune** (LGPL-3.0, compatible) has detectors for these "compiled" forms. See
  `src/formats/chiptune/aym/*_compiled.cpp`, e.g. `protracker3_compiled.cpp` and
  `soundtracker_compiled.cpp`. It also reads the containers (TRD, SCL, Hobeta, snapshots, raw dumps).
  It is the reference for the signatures: its byte patterns with wildcards, and the offsets of the
  module inside the player.
- **What a hit gives:** the player's base address and its INIT and PLAY entry points, which are fixed
  offsets in each player. With the load address of the block it was found in, that is an `.ay` file
  directly: one block (the player and module), INIT, INTERRUPT = PLAY, and the stack somewhere free.
  This is what AYMakeR users did by hand.
- **Sources to scan:**
  - every **tape** block (we parse TZX/TAP/PZX already, and the tape panel lists the blocks);
  - every file on a **disk** (the +3 catalogue, TR-DOS, MGT; the disk panel lists them);
  - **snapshots;**
  - and, best of all, **memory after loading** (§5.2), which also finds compressed or relocated
    music.
- **Limits:**
  - It only knows the players it has signatures for.
  - Bespoke in-house engines (Ultimate, Rob Hubbard's Spectrum ports, most 48K games' beeper
    routines) are invisible to it.

### 5.2 Method B: watch the machine play (dynamic)

This is general, and it is our strength: we have a deterministic machine with instrumentation hooks
(the exec hook the FDC suite harness uses, and the debugger's).
1. **Load and run** the media in the real core, headless and unthrottled. Fast tape loading or
   Accelerate loaders apply, and auto-type gets past the menus as tape-to-disk does
   (`capture_tape_disk_loading`).
2. **Watch the AY writes**: port &FFFD/&BFFD on the 128, the CPC's &F4/&F6, and their timing. Also
   record **the call stack at each write**. The exec hook tracks CALL/RET and the interrupt entry,
   so the writer is known: "inside the IM 2 handler at &FE00, in a routine at &C006 called from it".
3. **Classify:**
   - **Interrupt-driven music:** most AY music. Writes cluster once per frame, from a routine called
     from the interrupt handler. That routine is PLAY.
   - **Its INIT:** the last call before the writes began, to code that cleared the AY (registers 7
     and 8–10 written to "off") and set the module pointers. Often it is the same entry with a flag,
     as in PT3's INIT = base, PLAY = base+5.
   - **CPU-bound music:** beeper engines, and AY-plus-beeper "digi" routines. The writes come from
     the main program in a busy loop with interrupts off. These can't be separated from the game
     reliably; Method C covers them.
4. **Capture.** When PLAY is identified and the AY has been playing for a few seconds, the memory is
   snapshot.
   - **48K:** the 64K map at that moment becomes the `.ay` blocks (trimmed to what PLAY touched, by
     a read/write coverage map from the exec hook, so files stay small).
     - INTERRUPT = PLAY.
     - INIT = a RET, because the module is mid-song: to start the song from its beginning, INIT is
       the INIT found in step 3 and the memory is the snapshot taken *before* INIT ran.
     - The stack is a free area that PLAY's coverage never touched.
   - **128K:** if PLAY never pages (the coverage map shows it stayed in one bank set), the 64K seen
     through the current paging is an ordinary `.ay`. If it pages, `.ay` can't hold it, and the track
     is kept as Method C.
5. **More than one tune.** Keep running, and watch for INIT being called again with different
   registers (A, or a module pointer). Each call is a new track. For a game whose tunes follow its
   levels, an automated run won't reach them; the user can **rip while playing** (§5.4).

### 5.3 Method C: the machine itself as the player

Some music can't become an `.ay`:
- the beeper engines;
- 128K music that pages;
- music that depends on the ULA's timing;
- CPC music that uses the CRTC's interrupts.

For these, a track is **a savestate of the real machine plus its core and sync settings**. Played
back, it runs that core with video hidden. Input is held at "no keys", or a recorded input log if
the tune needs a key to start. This always works, and it is still exact: the same core, the same
determinism. It is not portable to other players, so these tracks stay in Vitrine's library as a
small Vitrine-specific file. A Vitrine extension, never anything that looks like `.ay`.

**Beeper music** is handled by Method C, and also by `.ay` player version 3 when the engine is a
self-contained loop. In that case INIT is the loop's entry, captured with its registers set by a tiny
stub in the `.ay` (LD the registers, JP entry); INTERRUPT is 0.

### 5.4 Ripping while playing

A **Rip music** action in the running machine's core menu (Decision 10: machine-specific things live
there). It arms Method B on the live session. When the next tune starts, it is captured and offered
to the library ("Rip 2 tunes: title, in-game"). This is the counterpart of the tape-to-disk tool's
"Capture as it loads", and it reaches every tune, however deep in the game.

### 5.5 Telling music from sound effects

Sound effects also write the AY from the interrupt. Three things separate them from music:
- **Duration:** effects are short bursts.
- **Periodicity:** music has a steady row rate, with register changes every 2–6 frames, aligned.
- **The routine:** effects usually have their own routine, or a different entry in the same player
  (e.g. PT3 has no effects, and a game using an AFX-style effects player calls it separately).

A track is only offered after N seconds of continuous periodic activity.

### 5.6 Fitting a game's tunes in one `.ay` (2026-10-19)

An `.ay` file's pointers are signed 16-bit offsets, so its blocks must lie within about 32K either side of the
tables that point at them: roughly 64K in all. Each ripped tune is its machine's memory as it played, about 36K
of it once runs of zeros are dropped. A game's or demo's tunes, caught at different moments, can need more than
64K between them: the user's rip of The Deep (a demo) found four tunes, 80K of distinct memory, and couldn't be
saved. Two things now make them fit:
- **Shared pages** (`devices/sound/music/ay/ay_file.cpp`, `share_pages`): when the file is written, every block is cut at
  256-byte pages. Each run of pages that the same songs hold alike becomes one block, written once.
- **Only the pages a tune reads** (`jukebox/rip/ay_ripper.cpp`): the jukebox notes which 256-byte pages its Z80
  reads (the "Pages read" memory domain). `measure_length` plays the ripped tune through a whole loop, or for
  12 minutes, so the tune's `.ay` keeps only those pages. The trimmed tune is checked against the game's
  register log again, and it keeps all of its memory if it plays back any worse.

The Deep's four tunes now save as one 30K `.ay`.

**Parts of one song** (the user: a demo crew may start its player part-way through a song, so each part of the
demo loops its own section). A ripped tune whose first 8-10 seconds of AY registers, as the game played them,
come in an earlier tune's `.ay` as it plays is marked as part of that tune (`RippedTune::part_of`, in
`remove_duplicates`). The results list shows it ("part of tune 1's music") and leaves it unticked; the CLI leaves
it out. The Deep: 4 tunes, of which 2 and 4 are parts of tune 1; it saves as 2 tracks, 28K.

**Songs play on into the next** (§4.1, built 2026-10-19): the frontend fades a song with a length out over its fade
time, then starts the next song of the file. After the last song it stops at the first. The core's output is
never faded.

### 5.7 Ripping SID music from C64 media (2026-10-29)

The user asked for the jukebox to find the SID music in C64 games, as it finds AY music in Spectrum ones.
`jukebox/rip/sid_ripper.*` is Method B (§5.2) for the C64, and `vitrine-cli jukebox rip <disk|tape|prg|crt> out.sid
--core c64` runs it (a C64 medium's extension picks it without `--core`).
- **Loading:** the medium goes into a C64 with Commodore's ROMs, started as the core starts it (autostart). While
  nothing sounds, after the first minute, a key is pressed every 10 seconds (Space, fire on port 2, Return, F1, 1),
  for a crack's intro or a title waiting for fire; never while it loads (the 1541's light or the datasette's motor
  on), since a key then can stop the loading (Commando's disk, which takes nearly two minutes).
- **Watching:** the C64 core's hooks give each instruction (with S, and whether an interrupt was just taken), each
  write to the I/O area, and each access that reaches RAM (`ExecHooks::set_ram_access_hook`, new). A shadow stack
  follows the interrupt's handler into its JSRs (the only instruction that lowers S by exactly two). The SID writes
  in an interrupt give the path; PLAY is the routine the handler calls on the way to them.
- **Taking a tune:** after 3 seconds of the same player. The machine's 64K of RAM as that frame began, the SID's
  registers as written, CIA1's timer A latch and the VIC-II's interrupt enable (a CIA tune or a raster one), the
  6510's $01, and the SID's registers each frame for 10 seconds, to check against. A second start three frames in is
  kept too: a game may call its music's INIT in the first frame, after the frame began, so the first start's player
  has no song yet (Commando).
- **The PSID:** its memory from the lowest page to the highest that the player used (with its calls; the RAM-access
  hook says which), an INIT and a PLAY in a page it didn't use below $A000:
  - INIT puts back the zero page and OS-area bytes the player used (not the stack, the interrupt vectors at
    $0314-$0319 or the cassette buffer, where a player's driver lives), the SID's registers, and a CIA tune's timer;
  - PLAY sets $01 as the game had it around the player (so tunes under the KERNAL or BASIC play), or, for the
    handler itself as PLAY, pushes a return and the flags so its RTI comes back.
- **Checked:** each candidate (the routines on the path, outermost first, then the game's own handler) is played in
  the jukebox and its SID registers compared frame by frame with the game's. The playback may start a few frames
  early or late and drift a frame (the jukebox's PLAY timer runs a cycle short of a frame); the best is kept.
- **Several interrupts a frame:** a game may run more than one raster interrupt a frame, each with its own handler;
  the SID writes are grouped by handler, and the one being followed (or that wrote most) is taken.
- **Where INIT and PLAY go:** any page the player didn't use that is RAM both as the jukebox banks for it and once
  PLAY has set the game's $01: $0800-$9FFF and $C000-$CFFF always, under BASIC or the KERNAL if the game had them
  out; never the I/O area. The PSID's range grows to take it in.
- **Saved** only if its PSID reproduces at least 90% of the game's frames (`jukebox::can_export`).
- **Where:** `vitrine-cli jukebox rip <medium> out.sid` (any C64 disk, tape, program or cartridge, or a zip of
  them: `jukebox::is_c64_path`; a .tap only if it is a C64 TAP); in the GUI, the C64's core menu has "Find the
  music in this game…" (its own media, on its own model), and the jukebox's "Find music in a tape, disk or
  snapshot…" takes C64 media too. The music browser lists each tune with its player and how well it plays back;
  Save writes each ticked tune as its own .sid (each has its own memory, so one PSID can't hold two), Play plays
  one in the jukebox, and Export renders the first ticked.
- **Results on the local TOSEC disks (2026-10-29):**

  | Game | Player | Reproduced | PSID |
  |---|---|---|---|
  | Commando (Rob Hubbard; HVSC's PLAY is $5012 too) | $5012 | 100% | 7.8K |
  | Winter Games (the main tune) | $B056 | 100% | 2.9K |
  | Pitstop | $A2F2 | 100% | |
  | Mercenary (two stretches of one tune) | $8DC3, and the handler $BA1E | 91-93% | |
  | Winter Games (a short jingle first) | $A925 | 4% | not saved |
  | Super Cycle | $868F, $85EE | 1% | not saved |
  | Bruce Lee | $E006, $1103 | 3% | not saved |

  Super Cycle's and Bruce Lee's players stall after their first notes, in either form. Not the main program's doing
  (checked 2026-10-30 with the RAM-access hook): while their tunes play, neither main program writes the SID, nor
  any byte the interrupt's code reads (Bruce Lee's 128 main-program SID writes all come before its tune). A
  temporary I/O-read hook then showed what they do read:
  - **Bruce Lee's player reads the SID's write-only registers** (`$D400-$D414`, read-modify-write). A SID gives
    back the last value on its data bus, fading; in the game that is the player's own last write, after a PSID's
    INIT whatever INIT wrote last, so the player's sums go another way. A PSID would need INIT to leave the bus as
    the game had it, or the reads replaced.
  - **Super Cycle's player polls the raster** (`$D012`, `$D019`, three times a frame): called from the jukebox's CIA
    timer rather than its own raster interrupt, its waits fall elsewhere. It would need an RSID that keeps the
    game's raster interrupt.
  - Commando's player, which rips exactly, reads only the VIC-II's sprite registers.
  - **Tried (2026-10-30), not kept: an RSID keeping the game's interrupts.** All the RAM as the tune began (or three
    frames on), and an INIT that put back the low memory, the VIC-II's registers as the game left them that frame
    (its raster interrupt), CIA1's mask and timer, the SID's registers and `$01`, then idled. Super Cycle's
    interrupts then ran and its notes came, but about ten times too slowly (1% of frames matched); Bruce Lee's no
    better. Something else drives their tempo: CIA2 (its NMI timer, which that INIT switched off) is the next
    suspect, then the main program's timing of the raster interrupts' lines.
  Wizball's and Uridium's cracked disks stop at their crackers' intros, which the keys tried don't get past;
  Cauldron, Impossible Mission and Elite made no music in the time.
- **Not yet:** music played from the main program or an NMI; players that read the SID's write-only registers or
  wait on the raster (an RSID keeping the game's raster interrupt would take those); several tunes from one game
  (each player's start is taken once).

## 6. Licensing

- **aylet** (GPL-2.0-or-later): the `.ay` loading rules and stub. Re-implemented after reading. If any
  code is ported, it keeps its notice, a `Derived from:` line and a THIRD-PARTY-NOTICES row.
- **ZXTune** (LGPL-3.0): the player signatures. Porting its detector tables means its notice, a
  `Derived from:` line and THIRD-PARTY-NOTICES. LGPL-3.0 code may be used in a GPL-3.0 program.
- **The AYMakeR documentation:** a specification, used as one.
- **No tracker replay code is needed**: Method A uses the game's own player, run by our Z80.
  - A native PT3 player (to play `.pt3` files on their own) would need a replay routine.
  - Vortex Tracker's and Ay_Emu's code are Sergey Bulba's, and their licences need checking.
  - ZXTune has its own LGPL replays.
  - This is out of scope for the first version.
- **Test media:** Project AY's archive and TOSEC games. Like other media, they stay local and are
  never committed (`tests/data/local/`).

## 7. A plan in steps

1. **`aymusic` core** (now `jukebox`).
   - `.ay` parsing and the player procedure, the Spectrum and CPC buses, the beeper, the visualiser,
     length and fade, and silence detection.
   - Tests: parse edge cases (bad pointers, trimmed blocks), a determinism test, and golden audio
     hashes for a few Project AY files (local).
   - CLI `jukebox render`.
2. **`jukebox` component and screen.**
   - The library, the player with fades and gapless play, the launcher card, the screen, and export
     to WAV/FLAC.
3. **Method B on the Spectrum core:** the AY write tracer with call stacks, PLAY/INIT detection,
   coverage maps, and the `.ay` writer and export (CLI `jukebox rip --out`). Then rip while playing.
4. **Method C** tracks (savestate + core), for beeper and paged music.
5. **Method A** signatures from ZXTune for the common players, scanning tape blocks and disk files
   without running the game.
6. **Later machines:** CPC `.ay` (the core already handles the bus), and register-dump formats
   (`.ym`, `.psg`, `.vtx`) as a "register log" core. Other systems register their own formats.

## 7a. One jukebox for every sound chip (the user, 2026-10-17)

The user: the jukebox must take the SAM's music, and later other chips', as **one** jukebox core that
handles every format, not a core per chip. "AY music" becomes **Jukebox**.

**The core** (`cores/jukebox/`, id `jukebox`, the launcher's "Jukebox" card; it replaces `aymusic`):
- **Chips as parts.** A song brings the chips it plays on: the AY (with the Spectrum beeper), the
  SAA 1099, and later the SN76489, the SID and others. Each is the device Vitrine's machines use, so
  the jukebox sounds exactly as the machine does.
- **Sources** (how a song drives its chips):
  - **a Z80 machine** (`.ay`: the Spectrum and CPC buses, as now);
  - **a tracker module** (a `TrackerModule` gives each frame's registers: PT3, PT2, STC for the AY;
    E-Tracker for the SAA);
  - **a register log** (VGM/VGZ: timed writes to any chip it names; the AY-3-8910 and the SAA 1099
    first).
- **One screen, drawn per chip:** each chip shows its channels in rows (the AY's three and the beeper;
  the SAA's six with its two noise generators and two envelopes), with the shared transport and
  progress.
- **One set of channel controls:** each chip's channels get Mute and a level, named for the chip
  (`ay_gain_a`, `saa_gain_1`...). They stay cosmetic settings.

**SAM formats, in order:**
1. **VGM/VGZ** (the SAA 1099 since VGM 1.71: header &C8 is its clock, command &BD writes a register).
   VGM also brings AY rips from other machines (MSX, CPC, arcade) for free. Written from the VGM
   specification.
2. **E-Tracker modules** (ESI's tracker, the SAM's commonest), ported from ZXTune's E-Tracker player
   (LGPL-3.0, as PT3), checked against ZXTune's register dumps as PT3 was.
3. **Ripping SAM games** (Method B on the SAM core): watch the SAA writes once the music is found, and
   export a **VGM** (a register log: `.ay` can't hold SAA music, and VGM plays in other players).

**Compatibility:** saved config and recent files naming `aymusic` open in `jukebox`; `.ay` exports
are unchanged.

**Reverb (the user, 2026-10-17; the jukebox only):** an optional reverb on the jukebox's output, off by
default, switched on and adjusted (room size, damping, wet/dry, width) from the jukebox panel. It is a
cosmetic setting of the jukebox core, applied to what is heard and exported after the chips, so it
never touches a chip, a state or a machine core's sound. A Freeverb-style algorithm (public domain),
written in fixed point or deterministic float, so exports repeat exactly. **Done 2026-10-18.**

### 7b. SID tunes (C64; built 2026-10-19)

`.sid` files (PSID and RSID, versions 1-4, as HVSC's `SID_file_format.txt` documents them;
`devices/sound/music/sid/sid_file.*`) play in the jukebox on **a C64 of its own**: the C64 core's `Machine`, so
the SID is exactly the machine's (libresidfp, the 6581 or the 8580 as the file says, PAL or NTSC).
- **ROMs:** Commodore's KERNAL, BASIC and character ROM when the firmware manager finds them, else the
  shipped Open ROMs. The jukebox core declares them as optional firmware.
- **How a song starts** (as sidplay's and VICE's vsid's drivers do): the C64 boots to READY. once a file
  (a state kept for each song after), the tune goes to its load address, and a driver goes in the
  cassette buffer or a page the tune leaves free. The KERNAL's next interrupt enters the driver. It
  stops the interrupts, sets CIA 1's timer A (the screen's rate for a VBI song, the KERNAL's 60 Hz for
  a CIA song), banks for INIT (`$01` from the address: `$35` under `$E000`, `$36` under `$A000`), and
  calls INIT with the song in A. PLAY is then called from the timer's interrupt. A tune without PLAY,
  and every RSID, keeps its own interrupt.
- **Timing:** the C64 runs whole frames against the jukebox's 50ths of a second; the SID's samples go on
  both channels.
- **Screen:** the three voices (note, waveform, gate, ADSR, pulse width, sync and ring, the frequency as
  a bar), the filter and the volume. Domains: "SID registers" and "C64 RAM".
- **Tests:** `src/cores/jukebox/tests/sid_tests.cpp` (a PSID built there: INIT's song, VBI and CIA
  rates, the songs, a state). Played by hand: Commando, Monty on the Run, Delta (Hubbard), Wizball
  (Galway, CIA-timed), Cybernoid II (Tel), R-Type (Hülsbeck), The Last Ninja (Daglish), fetched from
  HVSC into `tests/data/local/sid` (never committed).
- **Song lengths:** HVSC's `DOCUMENTS/Songlengths.md5` (`jukebox/song_lengths.*`), found in the tune's
  folder or an ancestor's (or its `DOCUMENTS`), as HVSC lays itself out; each song then ends at its
  length with a 3 s fade. A tune it doesn't list plays the default 3 minutes.
- **2SID and 3SID tunes (2026-10-30):** a PSID or RSID of version 3 names a second SID's address (byte `$7A`: `$Dxx0`
  from xx, even, in `$42-$7F` or `$E0-$FE`), version 4 a third's (`$7B`), with their chips in the flags (bits 6-7
  and 8-9; 0 the first's). The jukebox's C64 gets a SID at each (`c64::Config::extra_sid_base`), and the mix is in
  stereo as sidplayfp's: the first SID left, the second right, a third in the middle. The voice view shows each SID
  as a block of its three voices (the note, the waveform, the frequency as a bar), its address, volume and filter.
- **Ripping SID music from C64 games:** §5.7.
- **Not yet:** Compute!'s Sidplayer (MUS) files.

## 8. Open questions for the user

- ~~**Where Jukebox lives in the UI:** a launcher card (as written) or a top-level menu item in a
  running machine as well.~~ Both (the user, 2026-10-17; see "The GUI" above).
- ~~**Where exported `.ay` files go by default:** beside the game, or in a jukebox folder under
  `userdata/`.~~ `userdata/jukebox/` (the user, 2026-10-17).
- ~~**Whether a native PT3/STC player** (playing loose modules, not just game rips) is wanted soon.~~
  Yes: PT3, PT2 and STC play natively.

## Sources

- [Project AY: technical notes](https://worldofspectrum.net/projectay/tech.htm) (World of Spectrum)
- aylet 0.5 source, [main.c](https://sources.debian.org/src/aylet/0.5-2/main.c) (GPL-2.0-or-later)
- [ZXTune](https://github.com/vitamin-caig/zxtune) (LGPL-3.0): `src/formats/chiptune/aym/`
