# Aquarius+ firmware

| File | ROM | Size | SHA-1 |
|---|---|---|---|
| `aquariusplus.fpgarom` | the boot ROM inside the Aquarius+'s FPGA, which loads `esp:boot.bin` | 256 | `826b996068eece36d70373d14d12e15a6d30c26d` |

**Where from:** the bytes of `System/fpga_cores/aqplus/src/rom.v` in
[fvdhoef/aquarius-plus](https://github.com/fvdhoef/aquarius-plus) (the last 67 are zeros), unmodified.

**Licence:** MIT, Copyright (c) 2024 Frank van den Hoef, as the repository states (`licenses/aquarius-plus-MIT.txt`).

The machine's other file, `romfs.bin` (`System/rom_src/romfs.bin` there), is **not** shipped: the BASIC in it is built on
Microsoft's of 1982. Put it in the firmware folder yourself.
