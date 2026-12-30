// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/tangerine/microtan.cpp (the ROM blocks of mt65, micron and spinveti) and
//   src/devices/bus/tanbus/tanex.cpp (the TANEX and extension ROMs); copyright-holders Juergen
//   Buchmueller and Nigel Barnes. The firmware is declared here, never compiled in.

#include "cores/microtan/firmware.h"

namespace vitrine::cores::microtan {

using emu::FirmwareRequirement;
using emu::KnownDump;
using S = KnownDump::Status;

std::span<const FirmwareRequirement> firmware_requirements() {
  static const std::vector<FirmwareRequirement> kFirmware = {
      // TANBUG and the character generator.
      {"microtan.tanbug23",
       "TANBUG V2.3 (MT0016 Iss 1)",
       true,
       {{"de277e942eefa11a9a6defe3d7d03071d5100b68", 2048, "mt65_tanbug23.k3", S::Ideal}}},
      {"microtan.tanbug23p.f800",
       "TANBUG V2.3 patched, first half",
       false,
       {{"c8fb3d33ce2beaf624dc75ec57d34c216b086274", 1024, "mt65_tanbug_2.rom", S::Ideal}}},
      {"microtan.tanbug23p.fc00",
       "TANBUG V2.3 patched, second half",
       false,
       {{"c7fe4c174523aaaab30be7a8c9baf2bc08b33968", 1024, "mt65_tanbug.rom", S::Ideal}}},
      {"microtan.tanbug31",
       "TANBUG V3.1 (TANDOS)",
       false,
       {{"55fe645363cd5f2015a537be6f7a00de33d1bea5", 2048, "mt65_tanbug31.k3", S::Ideal}}},
      {"microtan.tanbug3b",
       "TANBUG V3B (MPVDU)",
       false,
       {{"b37cddf97b6324ab0647479b5b013a9b3d47ddda", 2048, "mt65_tanbug3b.k3", S::Ideal}}},
      {"microtan.tugbug11",
       "TUGBUG V1.1 (VID8082)",
       false,
       {{"9e56fbd6c07b1dc5c10e7b574a5ea26405781a3d", 2048, "mt65_tugbug11.k3", S::Ideal}}},
      {"microtan.micron.tanbug1.g2",
       "Micron TANBUG V1, low nibbles",
       false,
       {{"c1a020d86830ee475ee75c847e98f7a02d467659", 1024, "micron_tanbug1.g2", S::Ideal}}},
      {"microtan.micron.tanbug1.h2",
       "Micron TANBUG V1, high nibbles",
       false,
       {{"49784749599255458ba5513d8c2fc58c4df39515", 1024, "micron_tanbug1.h2", S::Ideal}}},
      {"microtan.charset",
       "Character generator (DM8678)",
       true,
       {{"a3a2f74149107f8b8f35b15069c71f3aa843d12f", 2048, "mt65_charset.rom", S::Ideal},
        {"a3a2f74149107f8b8f35b15069c71f3aa843d12f", 2048, "spinveti_charset.rom", S::Ideal}}},
      {"microtan.mt009.rom",
       "MT009 ASCII keyboard monitor ROM",
       false,
       {{"89dcc0712745ed9ba876a78eefd55e9a54fc4fad", 2048, "microtan_kbd_mt009_ascii_v1.bin", S::Ideal}}},
      // TANEX board: Microsoft BASIC, the Toolkit and XBUG (also its C000-F7FF ROM image).
      {"microtan.tanex.basl",
       "TANEX Microsoft BASIC, C000-CFFF",
       true,
       {{"15a98941a672ff16242cc73f1dcf1d81fccd8910", 4096, "tanbus_tanex_basl.j2", S::Ideal}}},
      {"microtan.tanex.basm",
       "TANEX Microsoft BASIC, D000-DFFF",
       true,
       {{"c6fea4d65b7c52f43aa1589cace9467349a0f290", 4096, "tanbus_tanex_basm.h2", S::Ideal}}},
      {"microtan.tanex.bash",
       "TANEX Microsoft BASIC, E000-E7FF",
       true,
       {{"7e1bca84bab79d94a4ab8554d23e2bc28ccd0384", 2048, "tanbus_tanex_bash.d3", S::Ideal}}},
      {"microtan.tanex.toolkit",
       "TANEX Toolkit, E800-EFFF",
       true,
       {{"f41895df4a733dddfaf1c89ecff5040addcab804", 2048, "tanbus_tanex_toolkit.e2", S::Ideal}}},
      {"microtan.tanex.xbug",
       "XBUG monitor, F000-F7FF",
       true,
       {{"9f2626e09e7604ae6e8aa55c4f3a8ace3667348b", 2048, "tanbus_tanex_xbug.g2", S::Ideal}}},
      // The H2 and E2 extension boards' alternative ROMs.
      {"microtan.tanex.fforth.j2",
       "Microtanic FORTH, C000-CFFF",
       false,
       {{"3201c90d8183e49b8ca683dcc383278b31683297", 4096, "tanbus_tanex_fforth.j2", S::Ideal}}},
      {"microtan.tanex.fforth.h2",
       "Microtanic FORTH, D000-DFFF",
       false,
       {{"b82900f40de52beb5a4ea12abb8eaaf55665cf01", 4096, "tanbus_tanex_fforth.h2", S::Ideal}}},
      {"microtan.tanex.assem12",
       "2-Pass Assembler, C000-CFFF",
       false,
       {{"8832964eb647b5bf3fe954e52218ed27cf885667", 4096, "tanbus_tanex_assem12.j2", S::Ideal}}},
      {"microtan.tanex.hrgtkt",
       "HRG Toolkit (TANHRG), E800-EFFF",
       false,
       {{"544c2a3d58f07dfaa90f022f059129d6b8b659d6", 2048, "tanbus_tanex_hrgtkt.e2", S::Ideal}}},
      {"microtan.tanex.vdutkt",
       "Video 80/82 Toolkit (VID8082), E800-EFFF",
       false,
       {{"38d99c23966b69440c8498c342a1486741f4d817", 2048, "tanbus_tanex_vdutkt.e2", S::Ideal}}},
      {"microtan.tanex.pgmtkt",
       "PGM Toolkit (TUGPGM), E800-EFFF",
       false,
       {{"93d205ffb07a339f801b9aa9469e069de321c41c", 2048, "tanbus_tanex_pgmtkt.e2", S::Ideal}}},
      // The ETI Space Invasion board's ROM (optional model).
      {"microtan.spinv.ic20",
       "Space Invasion (ETI) ROM",
       false,
       {{"464be4082bd60d825c0c1e7ae033d7ab095c8e70", 2048, "spinveti_spaceinv.ic20", S::Ideal}}},
  };
  return kFirmware;
}

} // namespace vitrine::cores::microtan
