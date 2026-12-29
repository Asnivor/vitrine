// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont, Patrick Mackinlay
// Derived from: MAME @ db241df3f0 src/devices/video/ariel.cpp, BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/video/ariel/ariel.h"

#include <span>

namespace vitrine::devices {

void Ariel::step() {
  constexpr int kParts = 3;
  if (++part_ == kParts) {
    part_ = 0;
    ++address_;
  }
}

std::uint8_t Ariel::peek(int reg) const {
  switch (reg & 3) {
  case kAddress: return address_;
  case kPalette: return static_cast<std::uint8_t>(colours_[address_] >> (16 - 8 * part_));
  case kControl: return control_;
  default: return key_colour_;
  }
}
std::uint8_t Ariel::read(int reg) {
  const std::uint8_t value = peek(reg);
  if ((reg & 3) == kAddress) {
    part_ = 0;
  } else if ((reg & 3) == kPalette) {
    step();
  }
  return value;
}

void Ariel::write(int reg, std::uint8_t value) {
  switch (reg & 3) {
  case kAddress:
    address_ = value;
    part_ = 0;
    break;
  case kPalette: {
    const int shift = 16 - 8 * part_;
    colours_[address_] = (colours_[address_] & ~(0xffu << shift)) | (std::uint32_t{value} << shift);
    step();
    break;
  }
  case kControl: control_ = value; break;
  default: key_colour_ = value; break;
  }
}

void Ariel::sync_state(emu::StateArchive& archive) {
  archive.section("Ariel", 1, [&] {
    archive.sync_array("Colours", std::span(colours_));
    archive.sync("Address", address_);
    archive.sync("Part", part_);
    archive.sync("Control", control_);
    archive.sync("KeyColour", key_colour_);
  });
}

} // namespace vitrine::devices
