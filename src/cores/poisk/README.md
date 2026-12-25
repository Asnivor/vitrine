# Poisk and Elektronika MS 1502

Two Soviet home computers of about 1990 that run a PC's programs but aren't IBM's machine: there is no DMA, the disks
have a Western Digital controller, and the keyboard is a matrix the processor reads. The Poisk hasn't even a text mode.
What they do, how they were checked and what is open is in [`docs/poisk.md`](../../../docs/poisk.md).

| File | Contents |
|---|---|
| `poisk.h/.cpp` | The settings, the firmware and the factory |
| `machines.h` | The two machines' makers |
| `soviet_pc.h` | What they share: the timer, interrupts, disks, tape, loudspeaker and frames |
| `poisk1.cpp` | The Poisk: its picture, and the trap that lets its ROM act a CGA |
| `ms1502.cpp` | The MS 1502, with a CGA's chips and 32K behind them |
| `keyboard.h/.cpp` | Both keyboards |
| `tests/` | `[poisk]`; they need the firmware and local disks |

The processor is `cores/shared/i8086_unit.h` and the MS 1502's picture `cores/ibmpc/cga.h`. Ported from MAME's drivers
by Sergey Svishchev (BSD-3-Clause).
