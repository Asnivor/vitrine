# Re-shoot: a recording filmed again

Backlog 40. A movie (`.vtm`) replays exactly, so the video needn't be decided while playing: record the play once, then make
as many videos of it as wanted, each in its own look, now or years later.

## Looks

`host::FilmLook` (`src/host/video/film_look.h`) is a look: whether it is filmed at all, the video's size, the monitor round the
picture (the machine's own, or none), how much of it is in the frame, the picture's style, the phosphor mask and
whole-number scaling. Those that come with Vitrine:

| Look | What |
|---|---|
| `clean` | the machine's own picture, pixel for pixel, exactly as a video dump writes it |
| `monitor` | 1920 x 1080, the picture filling the frame inside the machine's monitor, CRT |
| `monitor4k` | the same at 3840 x 2160 |
| `case` | 1920 x 1080 with the whole monitor in the frame |
| `sharp4k` | 3840 x 2160, sharp pixels, no monitor |
| `vertical` | 1080 x 1920 with the whole monitor in the frame |

## How it is drawn

`frontend::FilmedPicture` draws with the window's own shaders, monitors and lettering into a texture of the look's size, and
reads it back. It needs a graphics card but no window. It is in the library `vitrine_picture`, with `Presenter`, the bezels
(`bezel.h`) and the choice of a machine's monitor (`monitors.h`), which both `vitrine` and `vitrine-cli` link. The
lettering is laid out by RmlUi with `ui/bezel.rcss`, the same rules as the window's.

Inside a monitor, the picture is cropped as in the window, where the machine's own Borders setting asks for it. Without a
monitor nothing is cropped: the video has everything that the machine sends.

Nothing of it reaches the emulation: a filmed video and a plain one come from the same frames, and the sound is the same.

## In Vitrine

**Movie > Re-shoot a movie.** Choose a movie; every look is shown on a frame of it, at a moment that the buttons under the
picture move. Tick the looks wanted and press **Make the videos**. They go into the videos folder as `<movie> - <look>`, one
after another, in the format of the Recording settings. They are made on machines of their own, so the user's machine can
be played meanwhile; paused, they go faster.

`vitrine --core X --pause-at N --pause-screen reshoot:<movie.vtm>` opens it with that movie.

## Without the window

```
vitrine-cli play game.vtm --film monitor4k --dump game.mkv
vitrine-cli play game.vtm --film case --film-set width=2560 --film-set height=1440 --dump game.mkv
```

`run ... --dump` takes `--film` too. A build without the GUI (`VITRINE_BUILD_GUI=OFF`) hasn't got it.

## Not done yet

- Looks of the user's own, saved.
- Title cards and chapter marks.
- A CD-based movie's discs are looked for beside the movie, as in playback.
