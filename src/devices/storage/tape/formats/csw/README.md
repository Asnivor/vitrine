<!-- SPDX-License-Identifier: MIT AND GPL-3.0-or-later -->

# CSW tape

Reads Compressed Square Wave tape recordings (versions 1 and 2) into the shared tape pulse model.
The Spectrum, CPC, SAM Coupé, BBC Micro, Electron and other cassette cores can load it; the shared
writer emits CSW recordings too.

Derived from: BizHawk @ b30494f03b
               `src/BizHawk.Emulation.Cores/Computers/SinclairSpectrum/Media/Tape/CSW/CswConverter.cs`.

Tests are in `src/devices/storage/tape/tests/csw_tests.cpp`.
