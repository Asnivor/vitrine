# Amstrad CPC firmware

The CPC 464, 664 and 6128's system ROMs and AMSDOS. As with the other systems' ROMs, these files are
**not** part of Vitrine's GPL-licensed code:
- they are separate data files shipped alongside the program;
- the firmware manager resolves them like any user-supplied ROM (`docs/implementation-plan.md` §14.1);
- they are never compiled into the program.

A packager who cannot ship them can leave this folder out.

| File | ROM | Size | SHA-1 |
|---|---|---|---|
| `os464.rom` | CPC 464 OS | 16384 | `475c8080065a7aa9984daca0415a3d70a5305be2` |
| `basic10.rom` | Locomotive BASIC 1.0 (464) | 16384 | `0e414c79f7d4458c68ddc0fc2fec96b0045fda88` |
| `os664.rom` | CPC 664 OS | 16384 | `285cfd583b69b4a50cd1bf2d0ce2a2eb2e5863ec` |
| `basic664.rom` | Locomotive BASIC 1.1 (the 664's build) | 16384 | `471b8068f29e6e9c43723864e220c0b0387f5cbe` |
| `os6128.rom` | CPC 6128 OS | 16384 | `732ac62865052d7526a0a1a93f5beb66fa18f67d` |
| `basic11.rom` | Locomotive BASIC 1.1 (6128) | 16384 | `d7d03755099d0aff501fa5fffc9c0b14c0825448` |
| `amsdos05.rom` | AMSDOS 0.5 (the 664's and 6128's disc ROM) | 16384 | `39102c8e9cb55fcc0b9b62098780ed4a3cb6a4bb` |

These are the same images BizHawk ships with its CPC core.

The Plus range and the GX4000 have no ROM of their own: the cartridge carries it. With no cartridge, a
464 Plus or 6128 Plus is given a system cartridge built from these files (the 464's OS and BASIC 1.0;
the 6128's OS, BASIC 1.1 and AMSDOS), as Amstrad's own bundled cartridge was, less the game.

## Permission

Amstrad gave permission for its CPC ROMs to be distributed with emulators, provided the copyright
messages in them are left unaltered and no charge is made for the ROMs. Cliff Lawson gave this for
Amstrad on comp.sys.amstrad.8bit in 1999. CPC emulators have shipped the ROMs on that basis ever
since, among them WinAPE, Caprice32, Arnold, MAME and BizHawk.

The files here are unmodified.

## Not shipped

These stay local (`tests/data/local/firmware/amstradcpc/`, gitignored). Users supply them through the
firmware manager.
- The M4 Board's ROM (`M4ROM.BIN`, SHA-1 `05f9447d307ab17eae9e2100f91c36b0c9560d4b`). It has no
  stated licence.
- The SP0256-AL2 speech ROM (`sp0256-al2.bin`, 2048 bytes, SHA-1
  `e60fcb5fa16ff3f3b69d36c7a6e955744d3feafc`). It is Microchip's.
