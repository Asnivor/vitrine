# Agon Light firmware

| File | What | Size | SHA-1 |
|---|---|---|---|
| `MOS.bin` | Agon MOS 3.0.2, the operating system in the eZ80's flash | 108490 | `8d8d1feab2b8dec6c5e253555fc140ca0802f5fd` |
| `bbcbasic.bin` | BBC BASIC for Agon 1.06, which goes on the card with a BASIC program | 16201 | `124d9b3f146cd66d1018cdd38e8849a521fbb0ca` |

**Where from:** the releases of [AgonPlatform/agon-mos](https://github.com/AgonPlatform/agon-mos) and
[breakintoprogram/agon-bbc-basic](https://github.com/breakintoprogram/agon-bbc-basic), unmodified.

**Licences:** MOS is MIT, Copyright (c) 2022 Dean Belfield, with umm_malloc (MIT, Ralph Hempel) and FatFs (its own licence of
one clause, ChaN): `licenses/agon-mos-MIT.txt`. BBC BASIC (Z80) is Copyright (c) 1984-2000 R.T. Russell, under the zlib licence, as its
`COPYING` says, in Dean Belfield's version for the Agon: `licenses/agon-bbc-basic-zlib.txt`.

Like all firmware here, the files are data shipped beside the program, never compiled into it.
