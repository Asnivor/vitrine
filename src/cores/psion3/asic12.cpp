// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Nigel Barnes
// Derived from: MAME @ db241df3f0 src/devices/machine/psion_asic1.cpp and psion_asic2.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/psion3/asic12.h"

#include <algorithm>
#include <span>

namespace vitrine::cores::psion3 {
namespace {

constexpr int kFrameClocks = 12; // half of the chips' clock
constexpr int kWatchdogBeats = kBeatHz / 4;
constexpr int kSlowTickBeats = kBeatHz / 4;
constexpr int kSlowTimerBeats = kBeatHz / 4; // the system counts the quarters of a second that it was off with it
constexpr int kFastTickBeats = kBeatHz / 32;

constexpr std::uint8_t kFastTick = 0x02;
constexpr std::uint8_t kTimerAgain = 0x01;
constexpr std::uint8_t kTimerFast = 0x04;

constexpr std::uint16_t kFirstPort2 = 0x80;
constexpr std::uint8_t kNoKeyColumn = 0x0F; // all of them at once

const std::array<std::uint8_t, Pages::kSize> kNothing{};

} // namespace

Asic12::Asic12(const Surroundings& around, bool laptop, std::uint8_t size)
    : keyboard_(around.keyboard), serial_(around.bus, kFrameClocks), lcd_kind_(size) {
  pages_.read.fill(kNothing.data());
  for (std::size_t at = 0; at < around.ram.size(); at += Pages::kSize) {
    pages_.read[at / Pages::kSize] = around.ram.data() + at;
    pages_.write[at / Pages::kSize] = around.ram.data() + at;
  }
  if (laptop) {
    constexpr std::size_t kDisplayPage = 0xB; // its upper half
    display_.assign(Pages::kSize, 0);
    pages_.read[kDisplayPage] = display_.data();
    pages_.write[kDisplayPage] = display_.data();
  }
  const std::size_t rom_pages = around.rom.size() / Pages::kSize;
  for (std::size_t page = 0; page < rom_pages; ++page) {
    pages_.read[Pages::kCount - rom_pages + page] = around.rom.data() + page * Pages::kSize;
  }
}

void Asic12::reset() {
  std::fill(display_.begin(), display_.end(), std::uint8_t{0});
  serial_.reset();
  beats_ = 0;
  control_ = 0;
  latched_ = 0;
  mask_ = 0;
  timer_.reset();
  timer_out_ = false;
  watchdog_ = 0;
  watchdog_bit_ = false;
  refused_ = false;
  nmi_level_ = false;
  guard_ = {};
  index_ = 0;
  indexed_ = {};
  scan_ = 0;
  control2_ = 0;
  control3_ = 0;
  on_key_ = false;
}

void Asic12::beat() {
  if (++beats_ == kBeatHz) {
    beats_ = 0;
  }
  const bool asleep = standby();
  if (!asleep && beats_ % ((control_ & kFastTick) != 0 ? kFastTickBeats : kSlowTickBeats) == 0) {
    latched_ |= kTick;
  }
  if (((control_ & kTimerFast) != 0 || beats_ % kSlowTimerBeats == 0) && timer_.tick((control_ & kTimerAgain) != 0)) {
    latched_ |= kTimer;
    timer_out_ = !timer_out_;
  }
  if (!asleep && beats_ % kWatchdogBeats == 0) {
    watchdog_ = (watchdog_ + 1) & 3;
    if (watchdog_ == 3) {
      watchdog_bit_ = true;
    }
  }
}

// Switched off, the system waits for an interrupt with the display off and the slow timer running. The chips then stop
// all else until the timer has run out or the ON key is pressed: the first tick means to the system that it is on
// again. (Nothing documents this; it is what the ROMs count on.)
bool Asic12::standby() const {
  constexpr int kSettings = kDisplayOn | kTimerFast | kFastTick | kTimerAgain;
  return (control_ & kSettings) == kFastTick && !on_key_ && (latched_ & kTimer) == 0;
}

void Asic12::set_on_key(bool down) { on_key_ = on_key_ || down; }

bool Asic12::take_nmi() {
  constexpr std::uint8_t kDoorsMatter = 0x10;
  const bool level = watchdog_bit_ || (doors_open_ && (control3_ & kDoorsMatter) != 0);
  const bool rises = (level && !nmi_level_) || refused_;
  nmi_level_ = level;
  refused_ = false;
  return rises;
}

std::uint16_t Asic12::read(std::uint16_t port, std::uint16_t mask) {
  if (port < 0x20) {
    return read1(port & 0x1E);
  }
  if ((port & 0xFFF0) == kFirstPort2 && (mask & 0xFF) != 0) {
    return read2((port >> 1) & 7);
  }
  return 0;
}

void Asic12::write(std::uint16_t port, std::uint16_t value, std::uint16_t mask) {
  if (port < 0x20) {
    write1(port & 0x1E, value);
  } else if ((port & 0xFFF0) == kFirstPort2 && (mask & 0xFF) != 0) {
    write2((port >> 1) & 7, static_cast<std::uint8_t>(value));
  }
}

std::uint16_t Asic12::read1(int reg) {
  switch (reg) {
  case 0x02: {
    constexpr int kWatchdogNmi = 0x0100;
    constexpr int kOtherNmi = 0x0200;
    constexpr int kKindBit = 14;
    const bool doors = doors_open_ && (control3_ & 0x10) != 0;
    return static_cast<std::uint16_t>(control_ | (watchdog_bit_ ? kWatchdogNmi : 0) | (doors ? kOtherNmi : 0) |
                                      (lcd_kind_ << kKindBit));
  }
  case 0x06:
    return waiting(); // whatever is masked: the system asks for the timer's so
  case 0x08:
    return mask_;
  case 0x12:
    return timer_.count();
  case 0x14:
    guard_.on = false;
    return 0;
  default:
    return 0xFFFF;
  }
}

void Asic12::write1(int reg, std::uint16_t value) {
  switch (reg) {
  case 0x02:
    control_ = static_cast<std::uint8_t>(value);
    break;
  case 0x04:
    lcd_size_ = value;
    break;
  case 0x08:
    mask_ = static_cast<std::uint8_t>(value);
    break;
  case 0x0C:
    latched_ = static_cast<std::uint8_t>(latched_ & ~kTick);
    break;
  case 0x0E:
    latched_ = static_cast<std::uint8_t>(latched_ & ~kTimer);
    break;
  case 0x10:
    watchdog_ = 0;
    break;
  case 0x12:
    timer_.set(value);
    break;
  case 0x14:
    guard_.on = true;
    break;
  case 0x16:
    guard_.upper = value;
    break;
  case 0x18:
    guard_.lower = value;
    break;
  default:
    break; // the display's speed, and the digital sound, which these machines hardly used
  }
}

std::uint8_t Asic12::keys() const {
  const int column = scan_ & 0x0F;
  if (column == kNoKeyColumn) {
    unsigned all = 0;
    for (int each = 0; each < Keyboard::kColumns; ++each) {
      all |= keyboard_.column(each);
    }
    return static_cast<std::uint8_t>(all);
  }
  return column == 0 ? 0 : static_cast<std::uint8_t>(keyboard_.column(column - 1));
}

std::uint8_t Asic12::read2(int reg) {
  switch (reg) {
  case 0:
    return index_;
  case 1:
    return index_ == 2 ? 0 : indexed_[index_];
  case 2:
    keys_read_ = true;
    return keys();
  case 3:
    return doors_open_ ? 0x01 : 0;
  case 4: {
    constexpr int kBusy = 0x10;
    const auto value = static_cast<std::uint8_t>((on_key_ ? 0x01 : 0) | (serial_.busy() ? kBusy : 0));
    on_key_ = false;
    keys_read_ = true;
    return value;
  }
  case 5:
    return serial_.read_data();
  case 6: {
    constexpr std::uint8_t kGoodBatteries = 0x03;
    return kGoodBatteries;
  }
  default:
    return 0;
  }
}

void Asic12::write2(int reg, std::uint8_t value) {
  switch (reg) {
  case 0:
    index_ = value & 3;
    break;
  case 1:
    indexed_[index_] = value;
    break;
  case 2:
    scan_ = value;
    break;
  case 3:
    control2_ = value;
    break;
  case 4:
    control3_ = value;
    if ((value & 1) != 0) {
      serial_.send_null();
    }
    break;
  case 5:
    serial_.write_data(value);
    break;
  case 6:
    serial_.write_control(value);
    break;
  default: {
    // Four channels have a bit each, and the others a number.
    const int numbered = (value >> 4) & 7;
    unsigned channels = static_cast<unsigned>(value & 0x0F) << 1;
    if (numbered == 4) {
      channels |= 1;
    } else if (numbered > 4) {
      channels |= 1u << numbered;
    }
    serial_.select(channels);
    break;
  }
  }
}

void Asic12::sync_state(emu::StateArchive& archive) {
  archive.section("asic12", 1, [&] {
    const std::size_t display_size = display_.size();
    archive.sync_vector("display", display_);
    archive.sync("beats", beats_);
    archive.sync("control", control_);
    archive.sync("lcd_size", lcd_size_);
    archive.sync("latched", latched_);
    archive.sync("mask", mask_);
    archive.sync("timer_out", timer_out_);
    archive.sync("watchdog", watchdog_);
    archive.sync("watchdog_bit", watchdog_bit_);
    archive.sync("refused", refused_);
    archive.sync("doors_open", doors_open_);
    archive.sync("nmi_level", nmi_level_);
    archive.sync("index", index_);
    archive.sync_array("indexed", std::span(indexed_));
    archive.sync("scan", scan_);
    archive.sync("control2", control2_);
    archive.sync("control3", control3_);
    archive.sync("on_key", on_key_);
    timer_.sync_state(archive, "timer");
    guard_.sync_state(archive);
    serial_.sync_state(archive);
    if (archive.is_reading()) {
      if (display_.size() != display_size) {
        display_.resize(display_size);
        throw emu::StateError("state: the Psion's display memory has another size");
      }
      beats_ = std::clamp(beats_, 0, kBeatHz - 1);
      index_ &= 3;
    }
  });
}

} // namespace vitrine::cores::psion3
