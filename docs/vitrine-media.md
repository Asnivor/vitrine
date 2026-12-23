# vitrine-media

The media tool as a program of its own, without the emulator: disks, tapes, hard disks and CDs of home computers, looked
into, changed, copied between and converted. What it does is in [media-library.md](media-library.md); this is what the
program adds. It comes in Vitrine's package and runs without Vitrine.

## Use

```
vitrine-media [files]...
vitrine-media --new [files]...      a second window, though one is open
```

- **One window.** Started again, with a file or by a double click on one, it opens the file in the window that is there.
- **Run in Vitrine** starts the image on the machine it is for, if Vitrine is beside it. It runs `vitrine --game <file>`,
  which starts a game as the game shelf does. The other way, Vitrine's media tool has **Open in its own window**.
- **Settings**: whether the images of last time are opened again, and which files open with the program.
- Its settings are in `userdata/media.json`, beside Vitrine's `config.json`; per user where that folder can't be written.

## File associations

They are off until they are switched on, each extension by itself. They are for the current user only and need no
administrator. Switching one off puts back what was there. **All that no other program has** leaves the others alone, and
extensions that belong to everyone (`.zip`, `.img`, `.iso`, `.wav`, `.txt` and the like) aren't offered.

- **Windows**: under `HKCU\Software\Classes`, with what was there before under `HKCU\Software\Vitrine\Media\Before`. If the
  user has already picked a program for an extension with "Open with", Windows lets nobody else change that, and the tool
  says so.
- **Linux**: a kind of file for each extension in `~/.local/share/mime/packages/vitrine-media.xml`, and
  `~/.local/share/applications/vitrine-media.desktop`.

## For screenshots and tests

`--do "row:3,convert,format:1"` clicks through it (the steps are in [media-library.md](media-library.md)).
`--capture <file.png> [--capture-size 3840x2160@2]` draws the window at any size and display scaling, off the screen, saves
the picture and ends. `VITRINE_CONFIG=<dir>/x.json` makes its settings `<dir>/x-media.json`.

## How it is built

| Part | What it is |
|---|---|
| `src/media` | the library |
| `src/host/media/desk` | `MediaDesk`: what is open and picked, and everything that can be done, without a window |
| `src/host/program` | one running copy, file associations |
| `src/window` | the window over the desk, the file dialogs, the title bar, finding the programs' files; Vitrine's too |
| `src/mediaapp` | the program: its window and its loop |

None of it links `vitrine_cores`.
