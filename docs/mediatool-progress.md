# The media tool's build-out: progress

Working notes for backlog item 49, on branch `cl/mediatool`. Removed when it is done.

## Stages

1. **Several media open at once**: written; waiting for its first build.
   - `media/edit/edit.*`: steps, undo, redo, trials, `replace`, `write`. `media/edit/carry.*`: the one table of types and
     addresses. `media/edit/transfer.*`: copying, as a trial or for real. `media/edit/tape_edit.*`: a tape's blocks.
   - `host/media/desk/`: `OpenMedium` (one file, its changes) and `MediaDesk` (the tool without its window).
   - `src/mediaui`: the window and the file dialogs, for Vitrine and the program to come.
   - `cli/media_edit_command.*`: `media copy`, `blocks` and the block actions.
   - Tests: `edit_steps_tests`, `transfer_tests`, `tape_edit_tests`, `media_desk_tests`.
2. The program `vitrine-media`.
3. A closer look: maps, bytes, search, comparison.
4. Tapes: a recording's waveform, a block's sound.
5. Previews.
6. Checking and repair.
7. Bigger jobs.
