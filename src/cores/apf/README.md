# APF M-1000 and Imagination Machine

The games console of 1978, and the computer of 1979 that it plugs into. What it does, how it was checked and what is open is in
[`docs/apf.md`](../../../docs/apf.md).

| File | Contents |
|---|---|
| `apf.h/.cpp` | The machine: memory, the PIAs' wiring, tape, sound, settings and the factory |
| `controls.h/.cpp` | The two hand controllers and the keyboard |
| `cartridge.h/.cpp` | Games, one with RAM of its own, and BASIC |
| `disks.h/.cpp` | The disk controller and its drives |
| `video.h/.cpp` | The 6847, with its mode changed as the picture is drawn |
| `tests/` | `[apf]`; most need the firmware |

The wiring follows MAME's APF driver (BSD-3-Clause, Robbbert, Fabio Priuli; see `THIRD-PARTY-NOTICES.md`). The disk's
registers were read out of the BASIC ROM.
