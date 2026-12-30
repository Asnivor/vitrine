// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#pragma once

#include "devices/storage/optical/cd_image/cd_image.h"

#include <array>
#include <cstddef>
#include <cstdlib>

namespace vitrine::cores::psx {

// Notices a game that looks for LibCrypt's altered positions on a disc image that hasn't got them. The protection
// goes to sixteen fixed places in the disc's fourth minute (psx-spx, CDROM Protection - LibCrypt) and asks the drive
// for its position a few times at each, and nowhere between them. A game that streams through there asks between them
// too. This only leads to a message for the user: it never changes the machine, and isn't in its state.
class LibcryptWatch {
public:
  static constexpr std::array<int, 16> kSectors{13955, 14081, 14335, 14429, 14499, 14749, 14906, 14980,
                                                15092, 15162, 15228, 15478, 15769, 15881, 15951, 16017};

  void reset() { *this = {}; }
  void asked(const devices::optical::CdImage& disc, int sector) {
    if (sector < kSectors.front() - kNear || sector > kSectors.back() + kNear) {
      return;
    }
    for (std::size_t i = 0; i < kSectors.size(); ++i) {
      if (std::abs(sector - kSectors[i]) <= kNear) {
        visited_ |= 1u << i;
        altered_ |= !disc.position_valid(kSectors[i]);
        return;
      }
    }
    visited_ = 0; // streaming
  }
  [[nodiscard]] bool data_missing() const { return visited_ == 0xffff && !altered_; }

private:
  static constexpr int kNear = 12; // around the sector and its copy five sectors on
  unsigned visited_ = 0;
  bool altered_ = false;
};

} // namespace vitrine::cores::psx
