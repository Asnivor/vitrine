# The start screen

What Vitrine opens on: every machine in one list, and beside it the one selected. The user chose it on 2026-12-22 from
three drafts (decision 56); it replaces the makers' panels of decision 25.

## What it shows

- **The list.** Every machine with the year its family first went on sale (`CoreInfo::year`), read down the
  columns, the jukebox last. By name, by maker (whose name then stands before the machine's) or by year
  (`frontend/machine_order.h`); the choice is remembered (`launcher/order`), and a search keeps it. Three columns, two in a window under 1,100 dp wide, one under 820 dp. At 1280x720 it fits
  without scrolling.
- **The search box.** It has the keyboard from the start: typing narrows the list by maker, system, year, description
  and models. A search that leaves out the selected machine selects the first it finds. Up and Down
  move the selection, Left and Right change column (while the box is empty), Enter starts, Esc clears.
- **Continue.** A card under the search box with what was played last and its machine. A click starts that machine as it was set up
  then, with the same files in. It is kept as media go in and as the machine is left (`host/shelf/last_played.h`, `launcher/continue`
  in the configuration), and it isn't shown while one of its files is missing or a search is on.
- **The machine.** Its screen with its photograph in front (`ui/models/<core>/<model>.png`, else another of the core's),
  the maker, the year, when it was last played, its description, its models and Start. Double-clicking a machine starts
  it too. Choosing a model changes the photograph and the screen; it is remembered once the machine is started.

## The picture on its screen

1. **Where it was left**: the machine's last picture, kept as it is stopped or Vitrine closes
   (`<screens>/<core>/<model>.png`).
2. **Its start-up screen**, until it has been played (`<model>.start.png`). Vitrine takes it by starting the machine in
   the background with nothing inserted and the user's own firmware, and keeps it. **None is shipped**: many are their
   makers' artwork.
3. **A note**: the model can't start (its firmware is missing), or it shows nothing until something is loaded.

`<screens>` is `userdata/screens` (`paths/screens` in the configuration). Deleting it is harmless.

The start-up screen is `host::capture_startup_screen`: the first picture with something on it that stays the same for
150 frames, a blinking cursor aside. An animated one is taken as it is after 3,000 frames, or after 15 seconds in the
window. `vitrine-cli startup-screen --core <id> <out.png>` takes one without the window. In the window it runs on a
low-priority thread (`frontend/startup_screens.h`) a third of a second after a machine is selected, and it is given up,
and its machine gone, before the user's own machine is made.

## Later

Room is left at the top right of the list for the game shelf's way in (backlog 41).
