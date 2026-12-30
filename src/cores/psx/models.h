// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#pragma once

#include <string_view>

namespace vitrine::cores::psx {

// A chip soldered to the board that sends the licence mark in the disc's place. It does nothing about a disc's own
// protection (LibCrypt), and games of 1999 and later that look for a mark outside the lead-in refuse a permanent one.
enum class Modchip {
  None,
  Permanent, // the first ones: the mark all the time
  Stealth,   // the mark at power-on and after the lid was opened
};

struct Model {
  const char* id;
  const char* label;
  const char* firmware;
  char region;
  unsigned controller;
  bool early_gpu;
  bool dualshock;

  // The letter that ends the mark which the console's own discs carry: SCEI, SCEA or SCEE.
  char home() const {
    return region == 'I' || region == 'A' || region == 'E' ? region : pal() ? 'E' : std::string_view(firmware).back() == 'j' ? 'I' : 'A';
  }
  bool pal() const { return std::string_view(firmware).back() == 'e'; }
  bool accepts(unsigned mark) const {
    return region == 'D' || (mark != 0 && (region == 'Y' || region == 'W' || mark == static_cast<unsigned>(region)));
  }
};

// Firmware and HC05 dates from psx-spx Kernel BIOS and CDROM Drive.
// The drive region can differ from the ROM suffix, notably in Asia.
inline constexpr Model kModels[] = {
    {"scph5501", "SCPH-5501 (America, 3.0)", "psx.30a", 'A', 0x970110c2, false, false},
    {"scph1000", "SCPH-1000 (Japan, 1.0)", "psx.10j", 'I', 0x940919c0, true, false},
    {"scph1000b", "SCPH-1000 (Japan, 1.0, Nov 1994)", "psx.10j", 'I', 0x941118c0, true, false},
    {"scph3000", "SCPH-3000 (Japan, 1.1)", "psx.11j", 'I', 0x941118c0, true, false},
    {"scph3500", "SCPH-3500 (Japan, 2.1)", "psx.21j", 'I', 0x950516c1, false, false},
    {"scph5000", "SCPH-5000 (Japan, 2.2)", "psx.22j", 'I', 0x950724c1, false, false},
    {"scph5500", "SCPH-5500 (Japan, 3.0)", "psx.30j", 'I', 0x960912c2, false, false},
    {"scph7000", "SCPH-7000 (Japan, 4.0)", "psx.40j", 'I', 0x970814c2, false, true},
    {"scph7500", "SCPH-7500 (Japan, 4.0)", "psx.40j", 'I', 0x980610c3, false, true},
    {"scph9000", "SCPH-9000 (Japan, 4.0)", "psx.40j", 'I', 0x990201c3, false, true},
    {"scph100", "PS one SCPH-100 (Japan, 4.3)", "psx.43j", 'I', 0x990201c3, false, true},
    {"scph1001", "SCPH-1001 (America, 2.1)", "psx.21a", 'A', 0x950516c1, false, false},
    {"scph1001b", "SCPH-1001 (America, 2.2)", "psx.22a", 'A', 0x950724c1, false, false},
    {"scph7001", "SCPH-7001 (America, 4.1)", "psx.41a", 'A', 0x970814c2, false, true},
    {"scph7501", "SCPH-7501 (America, 4.1)", "psx.41a", 'A', 0x980610c3, false, true},
    {"scph9001", "SCPH-9001 (America, 4.1)", "psx.41a", 'A', 0x990201c3, false, true},
    {"scph101", "PS one SCPH-101 (America, 4.5)", "psx.45a", 'A', 0x990201c3, false, true},
    {"scph1002", "SCPH-1002 (Europe, 2.0)", "psx.20e", 'E', 0x950516c1, false, false},
    {"scph1002b", "SCPH-1002 (Europe, 2.1)", "psx.21e", 'E', 0x950724c1, false, false},
    {"scph1002c", "SCPH-1002 (Europe, 2.2)", "psx.22e", 'E', 0x950724c1, false, false},
    {"scph5502", "SCPH-5502 (Europe, 3.0)", "psx.30e", 'E', 0x970110c2, false, false},
    {"scph7002", "SCPH-7002 (Europe, 4.1)", "psx.41e", 'E', 0x970814c2, false, true},
    {"scph7502", "SCPH-7502 (Europe, 4.1)", "psx.41e", 'E', 0x980610c3, false, true},
    {"scph9002", "SCPH-9002 (Europe, 4.1)", "psx.41e", 'E', 0x990201c3, false, true},
    {"scph102", "PS one SCPH-102 (Europe, 4.5)", "psx.45e", 'E', 0x990201c3, false, true},
    {"scph102a", "PS one SCPH-102 (Europe, 4.4)", "psx.44e", 'E', 0x990201c3, false, true},
    {"scph5003", "SCPH-5003 (Asia, 2.2)", "psx.22a", 'I', 0x950724c1, false, false},
    {"scph7003", "SCPH-7003 (Asia, 3.0)", "psx.30a", 'I', 0x970814c2, false, true},
    {"scph7503", "SCPH-7503 (Asia, 4.1)", "psx.41a", 'I', 0x980610c3, false, true},
    {"scph9003", "SCPH-9003 (Asia, 4.1)", "psx.41a", 'I', 0x990201c3, false, true},
    {"scph103", "PS one SCPH-103 (Asia, 4.5)", "psx.45a", 'I', 0x990201c3, false, true},
    {"scph7000w", "SCPH-7000W (World, 4.1)", "psx.41w", 'W', 0x970814c2, false, true},
    {"dtlh3000", "Net Yaroze DTL-H3000 (Japan, 2.2)", "psx.22j", 'Y', 0x960818c1, false, false},
    {"dtlh3001", "Net Yaroze DTL-H3001 (America, 2.2)", "psx.22a", 'Y', 0x960818c1, false, false},
    {"dtlh3002", "Net Yaroze DTL-H3002 (Europe, 2.2)", "psx.22e", 'Y', 0x960818c1, false, false},
    {"dtlh1000", "Debugging Station DTL-H1000 (Japan, 1.0)", "psx.10j", 'D', 0x94112801, true, false},
    {"dtlh1000h", "Debugging Station DTL-H1000H (Japan, 1.1)", "psx.11j", 'D', 0x94112801, true, false},
    {"dtlh1001", "Debugging Station DTL-H1001 (America, 2.0)", "psx.20a", 'D', 0x950724d1, false, false},
    {"dtlh1002", "Debugging Station DTL-H1002 (Europe, 2.0)", "psx.20e", 'D', 0x950724d1, false, false},
    {"dtlh1100", "Debugging Station DTL-H1100 (Japan, 2.2)", "psx.22d", 'D', 0x950724d1, false, false},
    {"dtlh1101", "Debugging Station DTL-H1101 (America, 2.1)", "psx.21a", 'D', 0x950724d1, false, false},
    {"dtlh1102", "Debugging Station DTL-H1102 (Europe, 2.1)", "psx.21e", 'D', 0x950724d1, false, false},
    {"dtlh1200", "Debugging Station DTL-H1200 (Japan, 2.2)", "psx.22j", 'D', 0x950724d1, false, false},
    {"dtlh1201", "Debugging Station DTL-H1201 (America, 2.2)", "psx.22a", 'D', 0x950724d1, false, false},
    {"dtlh1202", "Debugging Station DTL-H1202 (Europe, 2.2)", "psx.22e", 'D', 0x950724d1, false, false},
};

} // namespace vitrine::cores::psx
