<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Mattel Aquarius

The Aquarius core covers the NTSC Aquarius, PAL Aquarius and Aquarius II, with RAM, Mini Expander and Quick
Disk options. See [`docs/aquarius.md`](../../../docs/aquarius.md) for the machines, hardware, settings, media,
firmware, tests and open items.

## Where it comes from

`aquarius.cpp` and `keyboard.cpp/.h` derive their MAME behaviour from MAME's Aquarius and TEA1002 sources;
`caq.cpp` derives `.caq` modulation from MAME's format code. These BSD-3-Clause sources carry the
modifications' GPL headers, and MAME's Aquarius, TEA1002, bus and format rows are in
`THIRD-PARTY-NOTICES.md`. The remaining Aquarius files are Vitrine's own.

| File | What it holds |
|---|---|
| `aquarius.cpp/.h` | Core and machine implementation: CPU/bus state, ports, media and savestates. |
| `caq.cpp/.h` | CAQ tape-image parser and waveform handling. |
| `keyboard.cpp/.h` | Aquarius keyboard matrix, key names and on-screen keyboard. |
| `tests/` | Catch2 boot, media, firmware and determinism tests. |

The shared devices used are Z80, AY-3-8910, Quick Disk, tape deck/formats, TEA1002, TvDecoder and the band-limited
synth from `src/devices/`.
