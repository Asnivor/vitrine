# Bally Astrocade

The Bally Professional Arcade of 1978, a console with a keypad and a BASIC, under its three names. What it does, how it was checked and what is open is in
[`docs/astrocade.md`](../../../docs/astrocade.md).

| File | Contents |
|---|---|
| `astrocade.h/.cpp` | The machine: memory, ports, waits, interrupts, settings and the factory |
| `controls.h/.cpp` | The keypad, with BASIC's overlay, and the four hand controls |
| `cartridge.h/.cpp` | The cartridges: plain, banked, and AstroBASIC's with its cassette socket |
| `expansion.h/.cpp` | The boxes of memory: Blue RAM, Viper, Lil' White RAM, R&L 64K |
| `audio_interface.h/.cpp` | The 300 baud cassette interface |
| `tests/` | `[astrocade]`; most need the firmware |

The custom chips are devices: `src/devices/video/astrocade/` and `src/devices/sound/astrocade_io/`. The wiring follows
MAME's Astrocade drivers (BSD-3-Clause; see `THIRD-PARTY-NOTICES.md`).
