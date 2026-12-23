# NEC PC-88VA

The machine's own V3 mode. What it is, its sources, ports, guesses and open items are in
[docs/pc88va.md](../../../docs/pc88va.md).

| File | What it is |
|---|---|
| `board.*` | Memory map, ports, interrupts, and the devices on the uPD9002's chip |
| `video.*` | Text, sprites, graphics screens, palettes and priorities |
| `graphics_memory.*` | The 256 KB of graphics memory and its logic for four planes or one |
| `sgp.*` | The graphics processor |
| `keyboard.*`, `sound.*`, `disks.*` | The keyboard's matrix and codes; YM2608, beeper, joystick and mouse; the two drives |
| `firmware.*` | The ROMs |
| `pc88va.*` | The core and its factory |

Ported in part from MAME's PC-88VA driver (Angelo Salese, BSD-3-Clause): each file says from which.
