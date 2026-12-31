<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# States, rewind and movies

Press `F5` to save the state of the whole machine and `F7` to go back to it. There are several slots, and `F6` moves to the next one. The **States** menu shows what is in each slot with a small picture.

A saved state only loads into the same machine with the same settings. A newer version of Vitrine may not be able to load old states or play old movies exactly. [Versions, saved states and movies](../download.html#versions-saved-states-and-movies) says what to expect and how to keep the ones that matter.

A saved state also holds the machine's battery memory and memory cards, so loading an old state brings the old saved games back too. The newer ones aren't lost: Vitrine first puts a copy into `userdata/saveram/older`, with the date in its name, and does the same when you rewind past a save. It keeps the last 20 copies for each machine. To get one back, close the machine, copy the file over the one in `userdata/saveram` and give it that file's name. The saves of your other games on that console stay as they are, unless they are on the same memory card.

## Rewind

Hold `F4` to run the machine backwards, and let go where you want to carry on. If you need to go further back, **States > Timeline** shows the session so far as a row of pictures to choose from.

## Movies

A movie file (`.vtm`) records every key press and joystick movement along with its exact timing. Playing it back runs the machine again with the same input, so you get the same session, down to the frame.

Start one with **Movie > Record from power-on**, or with **Record from here** if the machine is already running. To play a movie back you need the same tapes, disks and firmware that you recorded it with.
