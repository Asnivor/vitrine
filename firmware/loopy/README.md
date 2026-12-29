<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Loopy firmware

Casio's own two ROMs are copyright and **not** shipped. What ships are Gloopy's replacements for them, which the core uses when it doesn't find Casio's.

| File | What | Size | SHA-1 |
|---|---|---|---|
| `gloopy_bios.bin` | the ROM inside the processor | 32768 | `6c4f7a3d5e1ca5f5d6bd41076c0de87dca4d4b7a` |
| `gloopy_soundbank.bin` | the sound chip's ROM | 524288 | `eb6d9f0fb14ec01ef2ec2f8b9a4bd5ad58911c37` |

**Where from:** [seriamaugenlicher/gloopy](https://github.com/seriamaugenlicher/gloopy) at commit `a87f853d219d96f2b19374a8793df5c0d9e03af3`, `bios/` and
`soundbank/`. Both are unmodified, as their author asks.

**Licence:** CC0 1.0 (`licenses/Gloopy-firmware-CC0-1.0.txt`). Their README says: "They were made for Gloopy and contain no code or samples from Casio's
files", and "any emulator may include them, with no conditions". Some of the drums are made from Big Rusty Drums by Karoryfer Samples, also CC0 1.0. The
programs that make the two files are under the GPL-3.0 and aren't here.

Like all firmware here, the files are data shipped beside the program, never compiled into it.
