<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Vitrine's window

The `vitrine` program: SDL3 and SDL_GPU`, `with an RmlUi shell whose documents are in `ui/``, `and Dear ImGui for the debugger.
No emulation is here`, `and every feature can be reached without a window through `host::Session`.

| Files | What it is |
|---|---|
| `app.*` | the program: the window, the frame, the menu's actions; `app_*.cpp` are its parts for the shelf, the jukebox, the media tool, the timeline and Re-shoot |
| `emulation_thread.*`, `speed_meter.h` | the thread that the machine runs on, and how many frames a second it makes |
| `ui.*`, `machine_order.h` | the RmlUi shell: the start screen with the orders of its list, the menus, the overlay |
| `presenter.*`, `filmed_picture.*`, `fit.*` | the picture through the shaders onto the window, or into a video, and its place |
| `monitors.*`, `bezel.*` | which monitor a machine is seen on, and the drawings of their cases |
| `audio_output.*`, `drive_sounds.*` | the sound card, and the noises of disk drives |
| `host_input_sdl.*`, `hotkeys.*`, `key_presser.*` | the keyboard, mouse and gamepads, the hotkeys, and the keys of the on-screen keyboard |
| `settings_screen.*`, `states_screen.*`, `media_screen.*` | the settings, made from the schemas; the slots of states; the media slots |
| `tape_panel.*`, `cassette.*`, `disk_panel.*`, `cartridge_panel.*`, `tape_disk_tool.*` | the panels for tapes, disks and cartridges, and the tool that makes disks from tapes |
| `music_browser.*`, `now_playing.*` | the jukebox's windows |
| `pack_cards.cpp` | a small program of its own: writes the start screen's pictures as WebP when a package is made |
| `picture_viewer.*`, `viewer_frame.*` | box art and other pictures, enlarged |
| `reshoot_tool.*`, `timeline_strip.*`, `startup_screens.*`, `window_layout.*` | the Re-shoot window, the timeline, the start screen's pictures, where the floating windows go |
| `debug/` | the debugger, memory and trace windows |

What it shares with the media tool's own program is in [`src/window`](../window).
