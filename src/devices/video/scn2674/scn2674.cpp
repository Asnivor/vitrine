// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Carl
// Derived from: MAME @ db241df3f0 src/devices/video/scn2674.cpp (the registers and the vertical timing)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/video/scn2674/scn2674.h"

#include <algorithm>
#include <span>

namespace vitrine::devices {

void Scn2674::reset() {
  const bool external = external_frame_;
  *this = Scn2674{};
  external_frame_ = external;
  status_ = kReadyFlag;
}

std::uint8_t Scn2674::read(int reg) const {
  switch (reg & 7) {
  case 0:
    return interrupts_;
  case 1:
    return status_;
  case 2:
    return static_cast<std::uint8_t>(start1_);
  case 3:
    return static_cast<std::uint8_t>(start1_ >> 8 & 0x3F);
  case 4:
    return static_cast<std::uint8_t>(cursor_);
  case 5:
    return static_cast<std::uint8_t>(cursor_ >> 8);
  case 6:
    return static_cast<std::uint8_t>(start2_);
  default:
    return static_cast<std::uint8_t>(start2_ >> 8 & 0x3F);
  }
}

void Scn2674::write_register(std::uint8_t value) {
  constexpr std::uint8_t kRowLength = 5;
  if (register_ < kRegisters) {
    ir_[register_] = value;
    set_up_ = set_up_ || register_ == kRowLength;
    size_ = register_ == 14 && (ir_[0] & 0x80) != 0 ? value >> 6 : size_;
  }
  register_ = static_cast<std::uint8_t>(std::min(register_ + 1, kRegisters - 1));
}

void Scn2674::raise(std::uint8_t condition) {
  status_ |= condition;
  interrupts_ |= condition & mask_;
}

std::uint16_t Scn2674::next_address(std::uint16_t address) const {
  const auto last = static_cast<std::uint16_t>((ir_[9] >> 4) << 10 | 0x3FF);
  return address == last ? static_cast<std::uint16_t>((ir_[9] & 15) << 8 | ir_[8])
                         : static_cast<std::uint16_t>((address + 1) & kAddressMask);
}

int Scn2674::total_lines() const {
  constexpr std::array<int, 4> kSync = {3, 1, 5, 7};
  const int front_porch = (ir_[3] >> 5) * 4 + 4;
  const int back_porch = (ir_[3] & 0x1F) * 2 + 4;
  return active_lines() + front_porch + kSync[ir_[7] >> 6] + back_porch;
}

bool Scn2674::last_scan() const { return display_ && line() >= 0 && scan_ >= row_end(); }

void Scn2674::sync_state(emu::StateArchive& archive) {
  archive.section("scn2674", 2, [&] {
    archive.sync_array("registers", std::span(ir_));
    archive.sync("register", register_);
    archive.sync("interrupts", interrupts_);
    archive.sync("status", status_);
    archive.sync("mask", mask_);
    archive.sync("latch", latch_);
    archive.sync("start1", start1_);
    archive.sync("start2", start2_);
    archive.sync("cursor", cursor_);
    archive.sync("row", row_);
    archive.sync("next", next_);
    archive.sync("table", table_);
    archive.sync("size", size_);
    archive.sync("start1_changed", start1_changed_);
    archive.sync("set_up", set_up_);
    archive.sync("graphics", graphics_);
    archive.sync("cursor_on", cursor_on_);
    archive.sync("display", display_);
    archive.sync("display_next_line", display_next_line_);
    archive.sync("display_next_field", display_next_field_);
    archive.sync("in_blank", in_blank_);
    archive.sync("frame_asked", frame_asked_);
    archive.sync("delayed", delayed_);
    archive.sync("line", line_);
    archive.sync("fields", fields_);
    if (archive.section_version() >= 2) {
      archive.sync("row_number", row_number_);
      archive.sync("scan", scan_);
      archive.sync("partial", partial_);
    } else {
      row_number_ = line_ / scans_per_row();
      scan_ = line_ % scans_per_row();
      partial_ = 0;
    }
  });
}

} // namespace vitrine::devices
