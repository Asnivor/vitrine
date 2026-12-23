# The media tool's build-out: progress

Working notes for backlog item 49, on branch `cl/mediatool`. Removed when it is done.

## Stages

1. **Several media open at once**: written; waiting for its first build.
   - `media/edit/edit.*`: steps, undo, redo, trials, `replace`, `write`. `media/edit/carry.*`: the one table of types and
     addresses. `media/edit/transfer.*`: copying, as a trial or for real. `media/edit/tape_edit.*`: a tape's blocks.
   - `host/media/desk/`: `OpenMedium` (one file, its changes) and `MediaDesk` (the tool without its window).
   - `src/window`: the window and the file dialogs, for Vitrine and the program to come.
   - `cli/media_edit_command.*`: `media copy`, `blocks` and the block actions.
   - Tests: `edit_steps_tests`, `transfer_tests`, `tape_edit_tests`, `media_desk_tests`.
2. **The program `vitrine-media`**: written; waiting for its first build.
   - `src/mediaapp`: its window and loop. `src/window` has what it shares with Vitrine. `host/program/`: one running copy,
     and file associations. `vitrine --game <file>` starts a game from outside.
   - Tests: `program_tests`, and the desk's. Its own page: [vitrine-media.md](vitrine-media.md).
3. **A closer look**: written; not yet built.
   - `media/look/*`, `media/medium/recorded.h`; the desk's `byte_page.*` and `media_desk_look.cpp`; `cli/media_look_command.*`.
   - Tests: `look_tests`, and the desk's.
4. **Tapes**: written; not yet built. `media/sound/tape_sound.*`, `media_desk_sound.cpp`, `window/sound_player.*`,
   `media sound`. Tests: `tape_sound_tests`, and the desk's.
5. **Previews**: written; not yet built. `media/preview/*`, `media/sound/sample.*`, `host/media/desk/file_view.*`,
   `media_desk_show.cpp`, `media view`. Tests: `preview_tests`.
6. **Checking and repair**: written; not yet built. `media/check/*`, `FilingSystem::check`, `cli/media_job_command.*`,
   `media_desk_jobs.cpp` (pages Report and Folder). Tests: `check_tests`, and the desk's.
7. **Bigger jobs**: written; not yet built. `host/media/folder_job.*`, `host/media/sparse_file.*`,
   `media/create/hard_disk.*`, `ImageEdit::format_volume`. Tests: `hard_disk_tests`, `folder_job_tests`.
   Also stricter *certain* tests in the registry (DMK, CMD, MZF, Colour Genie, Super-80).
