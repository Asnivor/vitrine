// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>

namespace vitrine::devices {

// What one party puts on an HP-IB (IEEE-488) cable. The lines are open-collector and low when asserted, so `true` is
// a line let go and `false` one pulled low, and a data byte is on DIO inverted. What the cable carries is every
// party's lines ANDed together.
struct HpibLines {
  std::uint8_t dio = 0xFF;
  bool atn = true;  // attention: the bytes are commands
  bool eoi = true;  // end: with a byte its message's last, with ATN a parallel poll
  bool dav = true;  // data valid
  bool nrfd = true; // not ready for data
  bool ndac = true; // not data accepted
  bool ifc = true;  // interface clear
  bool ren = true;
  bool srq = true;

  friend bool operator==(const HpibLines&, const HpibLines&) = default;
};

} // namespace vitrine::devices
