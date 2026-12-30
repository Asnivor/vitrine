<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Agon Light

Status, loading and what is open: [`docs/agon.md`](../../../docs/agon.md).

| File | What it is |
|---|---|
| `agon.cpp` | the machine: memory map, ports, the line between the processors, the models |
| `keys.cpp` | the keyboard, on the screen and as PS/2 codes |
| `media.cpp`, `programs.cpp` | the card's slot, and cards made for single programs |
| `ez80_debug.h` | the debugger's view of the eZ80 |
| `vdp.cpp` | the ESP32's program: its streams, VDU codes and system commands |
| `vdp_text.cpp`, `vdp_plot.cpp`, `vdp_context.cpp` | text, windows and the cursor; plotting; what a context keeps |
| `vdp_canvas.cpp`, `vdp_shapes.cpp` | the drawing itself; the built-in letters and pointers |
| `vdp_sprites.cpp`, `vdp_buffers.cpp`, `vdp_matrix.cpp` | bitmaps and sprites; the buffers' commands; their matrices |
| `vdp_audio.cpp`, `vdp_sound.cpp` | the channels and envelopes; the commands for them |
| `vdp_keyboard.cpp`, `vdp_layouts.cpp` | from scan codes to keys, and the countries' layouts |
| `vdp_teletext.cpp`, `vdp_variables.cpp` | mode 7; the variables |

The eZ80 is in `devices/cpu/ez80`, what is on its chip in `devices/io/ez80f92`, the SD card in `devices/storage/sd_card`.

The `vdp_*` files are derived from agon-vdp (MIT) and vdp-gl, its fork of FabGL (GPL-3.0-or-later); each file says so.
