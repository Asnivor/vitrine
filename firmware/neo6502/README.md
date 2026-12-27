# Neo6502 firmware

| File | What | Size | SHA-1 |
|---|---|---|---|
| `kernel.bin` | the kernel, for FC00-FFFF of the 65C02's memory, from firmware 1.3.0 | 1024 | `3626411a1ab28a59f51bdf8b5f5a6a3c4cc144a5` |
| `basic.bin` | NeoBASIC, for 0800, from firmware 1.3.0 | 16790 | `29479f35595d0995a7ec29435a5a1572b64f5bf1` |

**Where from:** [paulscottrobson/neo6502-firmware](https://github.com/paulscottrobson/neo6502-firmware), release 1.3.0. `basic.bin` is
the release's file; the kernel is the array of that name in the release's `firmware.elf`. Both are unmodified.

**Licence:** MIT, Copyright (c) 2023 Paul Scott Robson: `licenses/neo6502-firmware-MIT.txt`.

Like all firmware here, the files are data shipped beside the program, never compiled into it.
