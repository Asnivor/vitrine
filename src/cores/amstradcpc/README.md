# Amstrad CPC

The CPC 464, 472, 664 and 6128, the 464 Plus and 6128 Plus, the GX4000, the GDR's KC compact, and the Russian Aleste 520EX. See `docs/amstradcpc.md` for the
models, settings, media, firmware, tests and open items.

## Where it comes from

Ported from CPCHawk (BizHawk's `src/BizHawk.Emulation.Cores/Computers/AmstradCPC`), which is all the
user's own work: every file here carries Vitrine's plain GPL header, with no BizHawk notice. The shared
chips it uses went into `src/devices/` (the 6845, the CRT monitor, the 8255, the PAL16L8, the SP0256 and
the CP/M volume); what is the CPC's own is here:
- `machine.{h,cpp}`: memory and paging, ports, the frame loop, the tape, the drives, reset, `.sna`;
- `gate_array.cpp` (GateArray.cs);
- `asic.cpp` (Asic.cs);
- `m4_board.{h,cpp}` (M4Board.cs);
- `media.{h,cpp}` (CprConverter.cs, AmsdosFile.cs, ExpansionRom.cs);
- `keyboard.{h,cpp}` (the on-screen keyboard);
- `kc_compact.h` (new: the KC compact's interrupt logic round its CIO, from its circuit diagram);
- `aleste.{h,cpp}` (new: the Aleste 520EX's extend port, mapper, colours, timer and clock, from its makers' documents);
- `amstrad_cpc.cpp` (the core: AmstradCPC.cs, its controller definition, settings and media).

Technical facts are from "The Amstrad CPC CRTC Compendium" v1.11 by Longshot / Logon System (CC
BY-NC-ND), cited by section; none of its text is reproduced. The tests are in `tests/`, ported from
CPCHawk's.
