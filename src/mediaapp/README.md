<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# vitrine-media

The media tool as a program of its own: one window that opens, shows and changes disks, tapes, hard disks and CDs without a
machine.

| File | What it is |
|---|---|
| `main.cpp` | the command line, and handing files to a copy that is running |
| `media_app.*` | the window |

The tool's window is [`src/window`](../window)`/media_tool`, what it does is `src/host/media/desk`, and the formats are in
[`src/media`](../media). It is described in [`docs/media-library.md`](../../docs/media-library.md).
