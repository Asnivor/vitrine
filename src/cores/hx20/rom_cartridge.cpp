// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0 src/devices/bus/hx20/romcart.cpp and romcart.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/hx20/rom_cartridge.h"

#include <cstddef>

namespace vitrine::cores::hx20 {

void RomCartridge::power_on() {
  counter_ = 0;
  shift_ = 0;
  count_clock_ = false;
  shift_clock_ = false;
  counter_clear_ = false;
  shift_enable_ = false;
  power_ = false;
}

void RomCartridge::set_count_clock(bool level) {
  constexpr int kAddresses = 0x7FFF;
  if (power_ && !counter_clear_ && count_clock_ && !level) {
    counter_ = static_cast<std::uint16_t>((counter_ + 1) & kAddresses);
  }
  count_clock_ = level;
}

void RomCartridge::set_shift_clock(bool level) {
  if (power_ && shift_enable_ && !shift_clock_ && level) {
    if (count_clock_) {
      shift_ = static_cast<std::uint8_t>(shift_ << 1);
    } else {
      shift_ = rom_.empty() ? 0xFF : rom_[static_cast<std::size_t>(counter_) & (rom_.size() - 1)];
    }
  }
  shift_clock_ = level;
}

void RomCartridge::set_counter_clear(bool on) {
  counter_clear_ = on;
  if (on) {
    counter_ = 0;
  }
}

void RomCartridge::set_shift_enable(bool on) {
  shift_enable_ = on;
  if (!on) {
    shift_ = 0;
  }
}

void RomCartridge::sync_state(emu::StateArchive& archive) {
  archive.section("rom_cartridge", 1, [&] {
    archive.sync("counter", counter_);
    archive.sync("shift", shift_);
    archive.sync("count_clock", count_clock_);
    archive.sync("shift_clock", shift_clock_);
    archive.sync("counter_clear", counter_clear_);
    archive.sync("shift_enable", shift_enable_);
    archive.sync("power", power_);
  });
}

} // namespace vitrine::cores::hx20
