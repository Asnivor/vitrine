<!-- SPDX-License-Identifier: MIT AND GPL-3.0-or-later -->

# TZX and CDT tape

Reads TZX archive blocks and the CPC's equivalent `.cdt` format, resolving jump, loop, call and
select control flow into the tape deck's pulse list. Used by the ZX Spectrum, Amstrad CPC and
ZX81-compatible tape loaders.

Derived from: BizHawk @ b30494f03b
               `src/BizHawk.Emulation.Cores/Computers/SinclairSpectrum/Media/Tape/TZX/TzxConverter.cs`.

Its in-memory synthetic block tests are in `storage/tape/tests/tzx_tests.cpp`.
