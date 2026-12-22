# Instant response

Backlog 43. Settings > Speed > **Instant response**: off, 1 frame or 2 frames. Off by default.

A game reads its controls, works out the next picture and draws it, which takes it a frame or two; the emulator and the
display add their own. Instant response takes the game's part away: after each frame Vitrine keeps the machine's state,
runs it one or two frames further with the controls as they are, shows that picture, and puts the state back.

- `host::Session::look_ahead(input, frames)` does it. The frames run ahead are never seen by anything else: movies, the
  timeline, video dumps, sound, printers and MIDI get the real frames, before looking ahead begins.
- A screenshot or a saved state's thumbnail shows the picture that was on the screen, which is the one from ahead.
- It stands aside while a movie or an RZX plays, while the debugger is attached, and while running faster than normal.
- When you change what you press, the picture that was shown a frame early was wrong for that frame. With a game that answers
  in fewer frames than chosen, things then jump: choose 1.
- It costs a state saved and restored, and one or two more frames, every frame. When that takes more than 60 % of the time
  there is for a frame, Vitrine turns it off for the session and says so.
- `vitrine-cli run --look-ahead N` looks ahead after every frame, to check that the run's digest stays the same.

## Checked

Every core, 240 frames of random input from power-on, with and without `--look-ahead 2` (2026-12-22): 61 of 64 give the
same digest. The other three differ in the picture alone, for a moment, and in neither sound nor state, because what is
only for show isn't in a machine's state:

| Core | Frames that differ | Why |
|---|---|---|
| c16 | 1 and 2 | Its monitor is still finding the sync after power-on, and sees the frames run ahead as well. |
| pcw | 1 to 4 | The same. |
| einstein | 16 | The last instruction of a frame can take the TMS9918 a few dots into the next picture. Those dots are not drawn again. |

So a video dump made with instant response on can differ in such frames from one made without. For an exact one, record a
movie and dump that: nothing looks ahead while a movie plays.

It has been tested headlessly. **Nobody has played with it on yet.**
