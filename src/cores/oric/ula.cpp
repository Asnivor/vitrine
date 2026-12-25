// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/oric/ula.h"

namespace vitrine::cores::oric {

void Ula::reset() {
  next_.fill(8);
  out_.fill(8);
  h_ = 0;
  v_ = 0;
  field_lines_ = kLines50;
  ink_ = 7;
  paper_ = 0;
  style_ = 0;
  mode_ = kMode50Hz;  // (Oricutron's power-on: 50 Hz text, which the ROM sets at once anyway)
  flash_ = 0;
}

bool Ula::cycle(const std::uint8_t* ram, std::uint16_t ram_mask) {
  out_ = next_;
  if (h_ >= 49) {
    // the end of the line: the attributes go back to their defaults (the mode stays)
    ink_ = 7;
    paper_ = 0;
    style_ = 0;
  }
  if (h_ < 40 && v_ < kPictureLines) {
    const bool hires = (mode_ & kModeHires) != 0 && v_ < 200;
    const int address = hires ? 0xA000 + v_ * 40 + h_ : 0xBB80 + (v_ >> 3) * 40 + h_;
    const std::uint8_t data = ram[address & ram_mask];
    bus = data;
    std::uint8_t pattern = 0;
    if ((data & 0x60) == 0) {
      // a serial attribute: it holds for the rest of the line (the mode for longer); its cell is paper
      const auto value = static_cast<std::uint8_t>(data & 7);
      switch ((data >> 3) & 3) {
      case 0: ink_ = value; break;
      case 1: style_ = value; break;
      case 2: paper_ = value; break;
      default: mode_ = value; break;
      }
    } else if (hires) {
      pattern = static_cast<std::uint8_t>(data & 0x3F);
    } else {
      // phase 2: the character's row of its pattern
      const int row = (style_ & kStyleDouble) != 0 ? (v_ >> 1) & 7 : v_ & 7;
      const int set = ((mode_ & kModeHires) != 0 ? 0x9800 : 0xB400) + ((style_ & kStyleAlt) != 0 ? 0x400 : 0);
      bus = ram[(set + ((data & 0x7F) << 3) + row) & ram_mask];
      pattern = static_cast<std::uint8_t>(bus & 0x3F);
    }
    if ((style_ & kStyleBlink) != 0 && (flash_ & 0x10) != 0) {
      pattern = 0;
    }
    const std::uint8_t invert = (data & 0x80) != 0 ? 7 : 0;
    const auto ink = static_cast<std::uint8_t>(ink_ ^ invert);
    const auto paper = static_cast<std::uint8_t>(paper_ ^ invert);
    for (int i = 0; i < kPixelsPerCycle; ++i) {
      next_[static_cast<std::size_t>(i)] = (pattern & (0x20 >> i)) != 0 ? ink : paper;
    }
  } else {
    next_.fill(8);
  }

  if (++h_ < kCyclesPerLine) {
    return false;
  }
  h_ = 0;
  // the field's length follows the mode's frequency bit as each line ends
  field_lines_ = (mode_ & kMode50Hz) != 0 ? kLines50 : kLines60;
  if (++v_ < field_lines_) {
    return false;
  }
  v_ = 0;
  ++flash_;
  return true;
}

void Ula::sync_state(emu::StateArchive& ar) {
  ar.section("OricUla", 1, [&] {
    ar.sync_array("next", std::span(next_));
    ar.sync_array("out", std::span(out_));
    ar.sync("h", h_);
    ar.sync("v", v_);
    ar.sync("field_lines", field_lines_);
    ar.sync("ink", ink_);
    ar.sync("paper", paper_);
    ar.sync("style", style_);
    ar.sync("mode", mode_);
    ar.sync("flash", flash_);
  });
}

} // namespace vitrine::cores::oric
