# ZX Spectrum firmware

System ROMs for the Sinclair/Amstrad ZX Spectrum models. These files are **not** part of Vitrine's
GPL-licensed code: they are separate data files shipped alongside it, resolved by the firmware
manager like any user-supplied ROM (see `docs/implementation-plan.md` §14.1), and never compiled
into the program. A packager who cannot ship them can leave this folder out.

| File | Machine | Size | SHA-1 |
|---|---|---|---|
| `48.ROM` | 16K / 48K | 16384 | `5ea7c2b824672e914525d1d5c419d71b84a426a2` |
| `128.ROM` | 128K (editor + 48 BASIC) | 32768 | `16375d42ea109b47edded7a16028de7fdb3013a1` |
| `plus2.rom` | +2 | 32768 | `8cafb292af58617907b9e6b9093d3588a75849b8` |
| `plus2a.rom` | +2A / +3 (4 x 16K) | 65536 | `929bf1a5e5687ebd8d7245f9b513a596c0ec21a4` |

## Permission

The Spectrum ROMs are copyright Amstrad plc. Amstrad have given permission for them to be
redistributed with emulators, retaining their copyright. The statement that accompanies them in
the Fuse emulator's ROM folder reads:

> Amstrad have kindly given their permission for the redistribution of their copyrighted material
> but retain that copyright.

The files here are byte-identical to the ones BizHawk ships for the same machines (same SHA-1s).

## Not shipped

The Pentagon 128 ROM (`PentagonROM`, SHA-1 `a584272f21dc82c14b7d4f1ed440e23a976e71f0`) and the
TR-DOS ROM (`TRDOSROM`, SHA-1 `282eb7bc819aad2a12fd954e76f7838a4e1a7929`) are not Amstrad's and
have no recorded redistribution permission. Users supply them through the firmware manager.
