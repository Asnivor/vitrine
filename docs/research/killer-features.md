# Killer features Vitrine does not have yet

**Status (2026-12-22):** ideas, not decisions. A subagent researched and ranked them at the user's request; its links
weren't all checked again. Nothing here is approved for building.

**How to read this**
- I checked every idea against the code and docs. File paths are relative to the repository.
- "Opened" means I read the linked page. "Search only" means I saw a search summary of it, so treat it as weaker evidence.
- Sizes are relative judgements, not time estimates.
- The ranking is my judgement: visible appeal, fit with accurate play and longplays, and how much already exists. I found little direct evidence of what users ask for.
- **One conflict to settle:** the plan's non-goals (`docs/implementation-plan.md` section 1) rule out network play and cheats. Idea 14 would need that decision changed.

## 1. The ranked list

### 1. The session timeline: nothing you play is ever lost
- **What the user sees:** Every session is recorded quietly from the start. Pausing shows a strip of thumbnails for the whole session. Drag to any moment, watch it, carry on from there, or mark two points and save a perfect video clip.
- **Why and for whom:** "I wish I'd been recording" is a universal regret. Longplayers also stop losing a run to a forgotten Record button.
- **Who has it:**
  - openMSX is closest. Its reverse feature starts by default on desktop, jumps to any time since collection began, and saves replays ([manual, opened](https://openmsx.org/manual/commands.html)). I found no thumbnail strip or clip export described there.
  - Steam records in the background and has a timeline and clips, but as video ([Steam Support, search only](https://help.steampowered.com/faqs/view/23B7-49AD-4A28-9590)).
- **To build on:** input movies (`src/host/movie/`), rewind (`src/host/rewind/rewinder.h`), the log of media changes (`Session::media_history`), slot thumbnails and the video dumper.
- **Missing:** automatic recording, sparse saved states over a whole session, the strip and clip export. Rewind today is a fixed memory buffer (256 MB by default) that drops its oldest states, with no picture of where you are.
- **Movies:** fits naturally. The timeline is a movie, and clips are made by replaying it.
- **Size:** medium to large.
- **Main risk:** anything outside the input log breaks exact replay. That means Lua or debugger memory writes, frozen RAM Watch values, battery memory and changed large hard disks. Each needs an anchor state or a clear "timeline restarts here" mark. Amiga states are also large (about 11 MB).

### 2. Re-shoot: film the performance again, any way you like
- **What the user sees:** Open a finished recording and choose a look: clean pixels, a 1084 monitor with bezel, 4K, or vertical for phones. Preview a frame, then queue several versions and leave them to render.
- **Why and for whom:** longplayers and video makers. Play once, publish a clean archive copy and a period-monitor copy, and redo either years later.
- **Who has it:** I found no emulator that offers this as a simple finished tool. RetroArch can record with its picture effects, but its wiki warns of a heavy performance cost ([Recording video, search only; the page refused my direct visit](https://emulation.gametechwiki.com/index.php/Recording_video)).
- **To build on:** `vitrine-cli play movie.vtm --dump`, every dump format, the monitor models and bezels (`src/frontend/presenter.*`, `bezel.h`).
- **Missing:** `play --dump` writes only the machine's own picture. "Capture the display" includes the bezel, but it is live, at window size, and catches open menus (`docs/video-dump-parity.md`). Needed: off-screen drawing at a chosen size, a render queue and saved looks. Chapter marks and title cards could follow.
- **Movies:** purely downstream of emulation, so no effect.
- **Size:** medium.
- **Main risk:** the picture code lives in the front end, while the rules require every feature to work without the window. It must move or be shared cleanly.

### 3. The game shelf: pick a game, and the right machine starts
- **What the user sees:** Point Vitrine at your folders and your games appear as a wall of box art. Click one and the right machine, model, memory, joystick port and disks are set up, and it loads. "Choose a machine" stays as the other door.
- **Why and for whom:** people who love the games but not the configuration. This is the biggest barrier with dozens of machines.
- **Who has it:** eXoDOS shows the appeal. A forum poster praises it for full, correct configuration of every game ([RetroPie forum, search only](https://retropie.org.uk/forum/post/234005)), and it is presented through front ends such as LaunchBox ([overview, search only](https://coetzeestroom.github.io/the-build-log/exodos-retro-gaming-preservation)). Those depend on hand-prepared collections.
- **To build on:** machine presets and "restart as this preset" offers (`docs/machine-configuration.md`, sections 4 and 5), box art lookup (`src/host/artwork/`), media sets, and the joystick swap remembered per game.
- **Missing:**
  - any game library: the launcher lists machines only, and dropping a game there says "Start a machine first" (`handle_dropped_files` in `src/frontend/app.cpp`);
  - identifying the machine from a file;
  - per-game settings, which are noted as "later" in the configuration doc;
  - artwork beyond the Spectrum, CPC, GX4000 and C64.
- **Movies:** settings are chosen before the machine starts and stored in the movie as now.
- **Licence:** ship no games. ZXDB, the Spectrum database, is under the Open Database Licence: credit it and keep derived databases open ([ZXDB, opened](https://github.com/zxdb/ZXDB)). TOSEC's data terms need checking.
- **Size:** large, but a useful first version is medium.
- **Main risk:** wrong guesses. Ask when unsure, and remember the answer.

### 4. A picture that moves like a real tube
- **What the user sees:** On a fast monitor, scrolling becomes sharp instead of smeared, as on a real tube. On an HDR (high brightness range) screen, scanlines and phosphors glow at proper brightness.
- **Why and for whom:** owners of 120 Hz and faster screens, and anyone who judges emulators by the picture.
- **Who has it:** RetroArch was first to support Blur Busters' beam simulator ([libretro, search only](https://www.libretro.com/index.php/tag/crt/)). The simulator is MIT-licensed and is meant to improve with refresh rate ([project, opened](https://github.com/blurbusters/crt-beam-simulator)). Combining it with modelled period monitors would be Vitrine's difference.
- **To build on:** the tube effect and phosphor masks (`shaders/crt.frag.hlsl`), monitor models and the separate emulation thread.
- **Missing:** several screen refreshes per emulated frame, beam simulation and HDR output. The presenter currently uses ordinary 8-bit colour.
- **Movies:** display only, so no effect.
- **Size:** medium for the beam, medium again for HDR.
- **Main risk:** flicker, and results that vary by screen. It needs an off switch, a flicker warning, and testing on real fast 50 Hz-friendly displays.

### 5. The living map
- **What the user sees:** As you explore a flick-screen or scrolling game, a map draws itself in a side panel. Save it as one large picture.
- **Why and for whom:** explorers of Knight Lore-style games, map makers and longplayers. It is instantly understandable in a screenshot.
- **Who has it:** wideNES did this for the NES by watching the graphics chip's scroll registers ([Hackaday, opened](https://hackaday.com/2018/08/30/metroid-zelda-and-castelvania-auto-mapped-with-nes-emulation-heuristics)). Mappy is a research version ([paper, search only](https://arxiv.org/abs/1707.03908v1)). I found nothing comparable for home computers.
- **To build on:** exact frames, memory access, input logs and the floating-panel system.
- **Missing:** all of the mapping. Start with flick-screen games, using the direction of travel and picture matching. Scrolling comes later.
- **Movies:** it only watches. A map could even be made from an old recording.
- **Size:** medium for flick-screen, very large for general use.
- **Main risk:** many Spectrum games scroll in software, so there are no registers to read. Maze tricks and teleports will confuse it. Needs manual correction and an honest "works with these games" list.

### 6. Every game on a gamepad, with a controls card
- **What the user sees:** Start a keyboard-only game with a gamepad and it simply works. A small card shows what each button does, and the matching keys light up on the drawn keyboard.
- **Why and for whom:** sofa and handheld players, and newcomers who don't know that Q, A, O, P and Space were standard.
- **Who has it:** Batocera's pad2key maps pads to keys per game ([wiki, search only; it was down when I tried](https://wiki.batocera.org/remapping_controls_per_emulator)). Steam also offers per-game layouts.
- **To build on:** binding any control to a pad, joystick bindings and the on-screen keyboards.
- **Missing:** per-game layouts, the card, shareable layout files and suggested layouts. ZXDB records some control methods, such as Kempston or redefinable keys, but I found no sign that it lists each game's actual keys.
- **Movies:** they record the machine's keys, not the gamepad, so nothing changes.
- **Size:** small to medium for the feature. The data is ongoing work.
- **Main risk:** building good layouts for many games.

### 7. Versus: the same game on several machines at once
- **What the user sees:** Run the Spectrum, C64 and CPC versions of a game side by side, each on its own monitor. Move the sound between them, line up the starts and export one comparison video.
- **Why and for whom:** the playground argument, settled. Made for video makers.
- **Who has it:** written comparisons are an established format, such as Retro Gamer's "Conversion Capers" ([example, search only](https://www.pressreader.com/uk/retro-gamer/20240118/282643217397041)). I found no emulator that does this.
- **To build on:** the window-free `Session` class and movies. Record each version separately, then play them together.
- **Missing:** a multi-machine view, alignment, sound switching and combined export. The app currently holds one session.
- **Movies:** each machine keeps its own. Alignment is an editing choice.
- **Size:** medium for playing recordings together, large for live play.
- **Main risk:** different frame rates (50 and 60 Hz), processor load, and possible hidden shared data between two copies of a core. I did not audit that last point.

### 8. Playable moments
- **What the user sees:** "Share this moment" makes a small file with a picture, a title and a challenge such as "can you make this jump?". A friend opens it, Vitrine finds their own copy of the game, and they are playing from that instant.
- **Why and for whom:** friends, reviewers and forums.
- **Who has it:** Playable Quotes does it for the Game Boy, packing a saved state and only the used parts of the game into a picture ([write-up, opened](https://joel-franusic-com.pages.dev/playable_quotes_for_game_boy)). jsbeeb links can carry a BASIC program or point to a disc ([project, opened](https://github.com/mattgodbolt/jsbeeb)).
- **To build on:** states, movies that start from a state, and finding media by fingerprint.
- **Missing:** a single friendly file, a missing-game prompt and an opening screen.
- **Movies:** it is a movie with a saved starting state.
- **Licence:** a saved state contains the machine's memory, and so part of the game. Tell the user, and do not host files. Get proper advice before any public gallery.
- **Size:** small to medium.
- **Main risk:** that copyright question, and states breaking when a core changes.

### 9. See the music
- **What the user sees:** Each voice of the sound chip drawn as its own moving wave, live or as a finished music video, plus a separate sound file for each voice.
- **Why and for whom:** chip-music fans, remixers and music channels.
- **Who has it:** separate tools draw these from recordings already split by voice: [corrscope (search only)](https://github.com/corrscope/corrscope) and [SidWizPlus (opened, MIT)](https://github.com/maxim-zhao/SidWizPlus). Doing it in one step from a game's disk would be the difference.
- **To build on:** the jukebox and its note display, music ripping and dumping. `docs/jukebox.md` section 4.4 already notes that a wave view needs a per-voice tap.
- **Missing:** the taps, the wave view, steady wave alignment and split export.
- **Movies:** the tap is read-only and must never change the mix.
- **Size:** medium, chip by chip. Start with the AY and SID.
- **Main risk:** the SID's voices share a filter, so separated voices will not add up exactly to the original.

### 10. Faster than the original: instant response
- **What the user sees:** Turn on "instant response" and the game reacts sooner, because Vitrine works a frame or two ahead in the background.
- **Why and for whom:** action players who say emulators feel sluggish.
- **Who has it:** RetroArch calls it run-ahead. It needs fast, clean states and the right frame count for each game ([guide, opened](https://docs.libretro.com/guides/runahead/)). Vitrine could measure that number itself, which would be the improvement.
- **To build on:** quick states. `docs/implementation-plan.md` section 5.4 mentions a run-ahead path, but I found none in the code.
- **Missing:** the feature and the automatic measurement.
- **Movies:** record only the real frame and its input. Printing, MIDI and disk writes from the discarded frames must be suppressed.
- **Size:** medium.
- **Main risk:** heavy machines such as the Amiga may be too slow. Many players will expect this rather than show it off.

### 11. Read Japanese games as you play
- **What the user sees:** On a PC-88, X1, FM-7 or MSX, press a key and the Japanese text on screen gains an English reading beside it.
- **Why and for whom:** opens libraries that most Western players cannot use.
- **Who has it:** RetroArch sends screenshots to a translation service. Common setups use Google or Microsoft cloud accounts ([guide, opened](https://docs.libretro.com/guides/ai-service/)).
- **The new idea:** when a machine draws text in character mode, Vitrine can read the exact characters from video memory, with no guessing from pixels.
- **To build on:** the PC-88 core already exposes its text memory, and the remote API can read it.
- **Missing:** text readers per machine, a translator and the display. Games that draw text as graphics would still need picture recognition.
- **Movies:** display only.
- **Licence:** cloud translation is an online and often paid service, so it must be optional. A local model needs its own licence check.
- **Size:** large.
- **Main risk:** I did not measure how many games use character text. Survey about twenty before building.

### 12. The type-in companion
- **What the user sees:** Paste a magazine listing and watch the machine type it in. Or type it yourself while Vitrine shows the page, lights the next key and points out mistakes.
- **Why and for whom:** pure nostalgia, and a good way to teach programming.
- **Who has it:** pasting exists elsewhere, for example in BasinC and Spin ([forum, search only](https://spectrumcomputing.co.uk/forums/viewtopic.php?p=25602)) and WinAPE ([guide, search only](https://sean.co.uk/books/amstrad/export_basic_code_as_text_emulator.shtm)). I found no guided version.
- **To build on:** the on-screen keyboards with their keyword legends. Text typing exists only in test helpers and a few cores' program loaders.
- **Missing:** a general paste feature, keyword-entry rules per machine, and the guided mode.
- **Movies:** typed keys are ordinary input.
- **Licence:** never bundle magazine pages.
- **Size:** small to medium for paste, large for the full companion.
- **Main risk:** each BASIC enters keywords differently. Plain paste alone is a missing basic, not a killer feature.

### 13. Challenges with proof
- **What the user sees:** Short goals such as "clear this screen without losing a life", with medals and a ghost of your best attempt. A shared score carries a recording that anyone's Vitrine can check.
- **Why and for whom:** competitive friends and clubs.
- **Who has it:** Antstream offers hundreds of mini-challenges and tournaments through a subscription streaming service ([Xbox article, search only](https://news.xbox.com/en-us/2023/07/21/play-arcade-games-with-antstream-arcade-on-xbox/)).
- **To build on:** states, Lua, memory reading and exact replay.
- **Missing:** a challenge format, the interface, ghosts and a checker. Lua cannot draw on screen yet.
- **Movies:** exact replay is what makes the proof work. It shows the score is reachable, not that a human played it unaided.
- **Size:** medium, plus the work of making challenges.
- **Main risk:** without enough good challenges it is an empty room.

### 14. Two players, two houses *(currently ruled out by the plan)*
- **What the user sees:** Send a friend a code and play a two-player game together online.
- **Why and for whom:** most of these games were played with somebody beside you.
- **Who has it:** FS-UAE has it for the Amiga, but needs identical setups, does not support reconnecting and advises against wireless ([guide, opened](https://fs-uae.net/net-play)). Fightcade is the smooth modern model, mainly for arcade games ([overview, search only](https://en.wikipedia.com/wiki/Fightcade)).
- **To build on:** exact emulation, quick states and media fingerprints. The same groundwork would help the machine-link requests (null modem, MIDI Maze) in the backlog.
- **Missing:** everything to do with connections and correcting late input.
- **Movies:** both sides would record the same agreed input.
- **Size:** very large.
- **Main risk:** home connections, security, and probably a small server to introduce players.

### 15. Vitrine in a web page
- **What the user sees:** Click a link and a machine runs in the browser, with a recording or a freely licensed game ready.
- **Why and for whom:** the easiest way to show Vitrine to someone, and useful for museums and authors of new games.
- **Who has it:** vAmigaWeb can be embedded in any site ([about page, search only](https://vamigaweb.github.io/doc/about.html)). jsbeeb is the BBC Micro equivalent.
- **To build on:** C++ cores and a window-free host.
- **Missing:** any browser build. Older forum posts say the graphics library Vitrine uses has no browser version ([SDL forum, search only](https://discourse.libsdl.org/t/can-sdl3-gpu-functions-shader-be-compiled-to-wasm/59691)), so a small separate display would be safer.
- **Movies:** should replay identically, but that must be tested as another platform.
- **Licence:** publish only games and ROMs with permission.
- **Size:** very large in full, large for one machine.
- **Main risk:** a second product to maintain.

## 2. Build these first

1. **The session timeline (1).** It turns Vitrine's greatest technical strength, exact replay, into something anyone understands in five seconds. It also supplies the parts for clips, playable moments and challenges.
2. **Re-shoot (2).** This is the clearest reason for a longplayer to switch, and much of the machinery exists. With the timeline, the promise is: "just play, then decide what to film and how it should look."
3. **The game shelf (3).** The first two impress people already inside; this gets them inside. It also bears on the start screen now being redesigned, so leave room there for a "Games" door. Start with folders, recognition for five or six popular machines, and remembered settings per game.

**Best small extra:** the gamepad controls card (6), which fits naturally into the shelf.

## 3. Checked and dropped

**Already present**
- Savestates with thumbnails, rewind, movies and video dumping.
- Music ripping and playback, VGM and MIDI file recording.
- Period monitors, bezels, drive sounds, and box art with cassette and disk scans.
- Tape-to-disk, snapshot-to-disk, fast loading, and live tape and disk panels.
- Printer output saved as text or pictures.
- Lua, remote control, debugger, RAM Watch and RAM search.
- Light guns and mice through the host mouse.
- Machine presets, multi-disk sets, and recent files (12 per slot).

**Don't fit, or are weaker**
- TAS tools: ruled out.
- Cheat and poke library: listed as a non-goal, and common elsewhere.
- RetroAchievements: its code is MIT-licensed ([licence, opened](https://raw.githubusercontent.com/RetroAchievements/rcheevos/develop/LICENSE)), but it needs an online account and service. Its header has IDs for several of these computers ([list, opened](https://raw.githubusercontent.com/RetroAchievements/rcheevos/develop/include/rc_consoles.h)), which does not prove they are supported.
- Reading real floppies live: loved by Amiga users, and [FloppyBridge (opened)](https://github.com/RobSmithDev/FloppyDriveBridge) has usable licences (MPL 2.0 or GPL 2 or later). It needs special hardware, and the disk would have to be captured before a movie could replay.
- Loading a real cassette through the sound input: charming, but niche. Record it to a file first.
- Internet for old machines (FujiNet, bulletin boards): strong but small communities, and every incoming byte would have to be stored in movies.
- MT-32 music: already in backlog item 37.
- Source-level debugging in an editor: good for developers, but [DeZog (search only)](https://www.github.com/maziac/DeZog) already serves the Spectrum.
- Importing RetroArch picture effects: a catch-up feature with mixed licences.
- High-definition replacement graphics: works against the accuracy aim.
- A 3D bedroom or virtual reality: striking, but very large and away from the core purpose. Not researched.
- Manual viewer: useful as part of the shelf, not a reason to switch.

## 4. What I could not verify

- **Demand.** I found no solid survey or request list for home-computer emulators. "Killer" is my judgement.
- **"Nobody has it" claims** (re-shoot, living map for home computers, Versus, guided type-in) mean my searches found nothing, not that nothing exists.
- **Pages that failed to load:** Spectaculator's features page, Batocera's controls page, the emulation wiki's recording page and two ZXInfo game records. I could not confirm which game details ZXInfo returns.
- **Products I did not properly assess:** MAME, Ares, OpenEmu, VICE (including whether it has online play) and the Internet Archive. For LaunchBox I could not confirm automatic machine recognition. For Retro Virtual Machine I found only general feature summaries.
- **Current state** of browser support in Vitrine's graphics library.
- **Performance.** I did not measure state-saving speed, running two machines together or rendering faster than real time. Ideas 1, 2, 7 and 10 each need a short trial first.
- **Not run:** the Vitrine window. Findings about it come from the code, interface files and docs. I changed nothing in the repository.
