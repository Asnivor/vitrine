# The session timeline

Backlog 39, built 2026-12-22. Everything played since the machine started is remembered. Any moment can be gone back to
and played on from, or a stretch saved as a movie or a video, without having pressed record.

## What it does

- **While paused**, a strip along the foot of the window shows pictures of the session. Click one, or drag along the bar;
  the machine goes there when the bar is let go. Resuming plays on from there.
- **Nothing is overwritten.** Playing on from an earlier moment starts a new *take*. The old one stays, as a button.
- **Start here / End here** choose a stretch. "Save as movie" and "Save as video" save it, or the whole session without
  one. The video uses the writer chosen in the Recording settings, and is made a piece at a time by a second machine, so
  the user's own stays where it is.
- **Each session of 20 seconds or more is kept as a movie** in `userdata/sessions` when its machine stops: the last 20.
- States > Timeline shows and hides the strip. Settings > Vitrine has the switch, the memory and the keeping of sessions.
- While a movie records or plays the strip is hidden: a movie has its own course.

Headless: `timeline.*` in the remote protocol (`src/automation/remote/dispatch.h`) and the `timeline` table in Lua.

## How it works

`host::Timeline` (`src/host/timeline/`) only holds data; `Session` feeds it and moves the machine.

| Kept | How | Cost |
|---|---|---|
| Input | one record for each run of frames it stayed the same | a few KB a minute |
| Media changes | as a movie keeps them | their names; the media stay in the session |
| Checkpoints | every 500 frames: a state (zstd, compressed 1 MB a frame) and a picture of up to 160 x 120 | see below |

**Going to a moment** loads the last checkpoint at or before it and runs the recorded input from there: at most 500
frames, unless states were let go. The states may take 256 MB (a setting); past it, the closest together go first. Their
pictures stay and their moments are still reached, by running on from an earlier state.

**A position is "before frame F runs, with F's media changes made".** So a medium changed while paused belongs to the
frame that follows.

**Takes.** A take runs on from its *parent* moment, or is *anchored*: it begins with a state of its own. It is anchored
when the machine didn't get there by its input: the session's start, a state from another session, a debugger's or a
script's write, a movie that zeroed the counters. A movie can only be made as far back as the last anchor. A state saved
in this session is recognised by its hash, and loading it is the same as going to its moment.

**A machine written to all the time** (a frozen RAM Watch value) can't be replayed from its input. After a few such
anchors the take is marked not exact: its checkpoints can be gone to, the frames between can't, and no movie is made.

**Rewinding** goes back along the same take. A new one starts when play goes on, and takes under 50 frames are forgotten
when left, so stepping back frame by frame doesn't leave a trail of them.

## Tests

`tests/unit/host/timeline_tests.cpp` (`[timeline]`): going to any frame gives the picture first seen there, across takes,
rewinds, media changes and thinned states; movies made from it play to the same picture and sound. The automation tests
drive it through Lua and the remote protocol.
