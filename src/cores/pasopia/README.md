# Toshiba Pasopia and Pasopia 7

The design, settings and what is checked are in [docs/pasopia.md](../../../docs/pasopia.md).

| File | What it holds |
|---|---|
| `pasopia.cpp` | The machines: memory, ports, interrupts, sound, the cut-short waits for the tape, and the factory |
| `display.*` | The 6845 and the monitor, which both share |
| `video.*` | The first Pasopia's picture: 16K of nine-bit words behind an 8255 |
| `video7.*` | The Pasopia 7's: three planes, attributes and the palette |
| `keyboard.*` | The keys. The rows are from a small photograph of a Pasopia 7; which keys are left out of doubt and which are guesses is said at its head |
| `pac.*` | The PAC cartridges: RAM with a battery, and the kanji ROM |
| `disk_unit.*` | The PA7200 disk unit: a uPD765 and two drives |

The Pasopia 7 is written from its circuit diagrams and ROMs, the first Pasopia from MAME's documentation and its ROM.
