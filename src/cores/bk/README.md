# Elektronika BK

The Soviet home computers with a PDP-11 on a chip: BK-0010, BK-0010-01 and BK-0011M. What they do, how they were checked
and what is open is in [`docs/bk.md`](../../../docs/bk.md).

| File | Contents |
|---|---|
| `bk.h/.cpp` | The machine: memory and its pages, registers, interrupts, sound, media, settings and the factory |
| `keyboard.h/.cpp` | The two keyboards' matrix, rows, and Latin and Russian legends |
| `smk512.h/.cpp` | The SMK-512 disk controller's memory (from bk-catalog and bkemu-android, GPL-3.0) |
| `tests/` | `[bk]`; most need the firmware |

The chips are devices of their own: the 1801VM1 (`src/devices/cpu/k1801vm1/`), 1801VP1-014 (keyboard,
`src/devices/io/k1801vp014/`), -037 (video, `src/devices/video/k1801vp037/`) and -128 (floppy disks,
`src/devices/storage/floppy/controllers/k1801vp128/`). Cassettes and `.bin` files are in
`src/devices/storage/tape/formats/bk_tape/`. The two drives are `src/cores/shared/vp128_station.h`.

The wiring follows MAME's BK drivers (BSD-3-Clause, Miodrag Milanovic and Sergey Svishchev) and the chips' published
reverse engineering (github.com/1801BM1, CC-BY 3.0). No code was taken from either.
