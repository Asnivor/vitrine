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

Beside the looks are tabs of settings, drawn from their schemas like the settings screen (`frontend/setting_rows.h`):

- **Your own**: a seventh look, with everything in `film_schema()`. It can start from any of the six, which stay as they
  are, and is kept in the configuration (`reshoot/look`).
- **Machine**: the machine's own settings that may change at runtime (Borders, colours), for these videos only.
- **File**: the Recording settings, the same ones as in Settings.

**Begin here** and **End here** choose a stretch of the movie (`MovieVideo::set_range`). A video is made as things were when
the button was pressed, whatever is changed after that.

`vitrine --core X --pause-at N --pause-screen reshoot:<movie.vtm>` opens it with that movie.

## Chapters

A movie can have chapters: places with a name (`host/movie/chapters.h`, kept in the movie as `Chapters.txt`). Mark one while
recording with Shift+F11 or **Movie > Mark a chapter**, or afterwards in Re-shoot with **Chapter here**, where they are named
and removed too; such a change is saved in the movie's file at once. Winding back while recording takes away those after that
moment.

- Every video made of the movie has those of its stretch, where ffmpeg's container can hold them (Matroska, MP4). What comes
  before the first one is called "Start".
- The list goes beside the video as `<video>.chapters.txt`, one line for each ("1:05 The cave"), to paste into a description.
- Where the machine changes the size of its picture and the video is the machine's own picture, a new file begins; it has
  the chapters from there on, and the first file's list still goes to the end.

```
vitrine-cli chapters game.vtm add 1:05 "The cave"
vitrine-cli chapters game.vtm remove 2
vitrine-cli chapters game.vtm
```

## Without the window

```
vitrine-cli play game.vtm --film monitor4k --dump game.mkv
vitrine-cli play game.vtm --film case --film-set width=2560 --film-set height=1440 --dump game.mkv
```

`run ... --dump` takes `--film` too. A build without the GUI (`VITRINE_BUILD_GUI=OFF`) hasn't got it.

Named looks can be kept in a small JSON file:

```
vitrine-cli play game.vtm --film monitor --film-save cinema=looks.json --dump game.mkv
vitrine-cli play game.vtm --film-load cinema=looks.json --dump game.mkv
vitrine-cli play game.vtm --film-load cinema=looks.json --film-set width=2560 --dump game.mkv
```

`--film-set` is applied after a saved look, so a setting given by hand wins.

## Not done yet

- Another machine's monitor.
- CRT-like motion, which needs a video of more pictures a second than the machine makes.
- Title cards.
- A CD-based movie's discs are looked for beside the movie, as in playback.
