# Casio FP-1100

Casio's home computer of 1982, a Z80 with a uPD7801 beside it. What it does, how it was checked and what is open is in
[`docs/fp1100.md`](../../../docs/fp1100.md).

| File | Contents |
|---|---|
| `fp1100.h/.cpp` | The Z80's side: memory, interrupts, the disk pack, settings and the factory |
| `second_processor.h/.cpp` | The uPD7801's side: its memory and ports, the keyboard, tape and printer |
| `tape_interface.h/.cpp` | What tells the tape's tones apart, and tapes recorded upside down |
| `video.h/.cpp` | The CRTC and the three planes |
| `keyboard.h/.cpp` | The matrix and its rows |
| `tests/` | `[fp1100]`; those marked "(local)" need the firmware |

The maps follow MAME's FP-1100 driver (BSD-3-Clause). No code was taken. The processor is `src/devices/cpu/upd7801/`.
