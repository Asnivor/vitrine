// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// From Atari's "Technical Reference Manual: Tom & Jerry"; which address clocks the EEPROM and which selects it, from
// MAME's list of the console's addresses.

#include "cores/jaguar/jerry.h"

#include "cores/jaguar/board.h"

#include <algorithm>
#include <limits>

namespace vitrine::cores::jaguar {
namespace {

constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();
constexpr unsigned kRisingStrobe = 0x08;
constexpr unsigned kStrobeInterrupts = 0x38; // at either edge of the word strobe, or with every word
constexpr std::uint32_t kEepromClock = 0x4800;
constexpr std::uint32_t kEepromSelect = 0x5000;

} // namespace

void Jerry::reset(std::int64_t time) {
  timers_ = {};
  next_pair_ = time;
  left_ = right_ = 0;
  left_in_ = right_in_ = right_before_ = 0;
  sticks_ = 0;
  serial_clock_ = serial_mode_ = 0;
  enabled_ = pending_ = 0;
}

std::uint16_t Jerry::read(std::uint32_t offset, std::int64_t time) {
  switch (offset & 0x7FFE) {
  case 0x20:
    return pending_;
  case 0x32:
    return 0x100; // the asynchronous port: nothing waits to be sent
  case 0x36:
  case 0x38:
  case 0x3A:
  case 0x3C: {
    const Timer& timer = timers_[(offset - 0x36) >> 2 & 1];
    if (!timer.runs)
      return (offset & 2) != 0 ? timer.prescaler : timer.divider;
    const std::int64_t left = std::max<std::int64_t>(timer.ends - time, 0);
    const std::int64_t period = timer.prescaler + std::int64_t{1};
    return static_cast<std::uint16_t>(((offset & 2) != 0 ? left % period : left / period) & 0xFFFF);
  }
  case 0x4000:
    return read_sticks();
  case 0x4002:
    return read_buttons();
  default:
    break;
  }
  if ((offset & 0x7800) == kEepromClock) {
    eeprom_clock(false);
  } else if ((offset & 0x7000) == kEepromSelect) {
    eeprom_.set_lines(false, false, false);
    eeprom_.set_lines(true, false, false);
  }
  return 0xFFFF;
}

void Jerry::write(std::uint32_t offset, std::uint16_t value, std::int64_t time) {
  switch (offset & 0x7FFE) {
  case 0x00:
  case 0x02:
  case 0x04:
  case 0x06:
    write_timer(timers_[offset >> 2 & 1], (offset & 2) != 0, value, time);
    return;
  case 0x20:
    enabled_ = static_cast<std::uint8_t>(value & 0x3F);
    pending_ = static_cast<std::uint8_t>(pending_ & ~(value >> 8));
    return;
  case 0x4000:
    sticks_ = value;
    return;
  default:
    break;
  }
  if ((offset & 0x7800) == kEepromClock) {
    eeprom_clock((value & 1) != 0);
  } else if ((offset & 0x7000) == kEepromSelect) {
    eeprom_.set_lines(false, false, false);
    eeprom_.set_lines(true, false, false);
  }
}

void Jerry::eeprom_clock(bool data) {
  eeprom_.set_lines(true, false, data);
  eeprom_.set_lines(true, true, data);
  eeprom_.set_lines(true, false, data);
}

void Jerry::raise(unsigned which) {
  const unsigned bit = 1U << which;
  if ((enabled_ & bit) == 0)
    return;
  pending_ = static_cast<std::uint8_t>(pending_ | bit);
  board_.tom().raise(Tom::Interrupt::Jerry);
  board_.gpu().interrupt(1);
}

// ---- the timers and the sound ----

void Jerry::write_timer(Timer& timer, bool divider, std::uint16_t value, std::int64_t time) {
  (divider ? timer.divider : timer.prescaler) = value;
  if (timer.prescaler == 0) {
    timer.runs = false;
  } else if (!timer.runs) { // it ends at once, and goes on from there
    timer.runs = true;
    timer.ends = time;
  }
}

std::int64_t Jerry::next_event() const {
  std::int64_t next = serial_on() ? next_pair_ : kNever;
  for (const Timer& timer : timers_)
    if (timer.runs)
      next = std::min(next, timer.ends);
  return next;
}

void Jerry::run_to(std::int64_t time) {
  while (next_event() <= time) {
    const std::int64_t now = next_event();
    for (unsigned index = 0; index < 2; ++index) {
      Timer& timer = timers_[index];
      if (timer.runs && timer.ends == now) {
        timer.ends += (timer.prescaler + std::int64_t{1}) * (timer.divider + std::int64_t{1});
        board_.dsp().interrupt(2 + index);
        raise(2 + index);
      }
    }
    if (serial_on() && next_pair_ == now) {
      next_pair_ += word_pair_ticks();
      send_pair(now);
    }
  }
}

void Jerry::send_pair(std::int64_t time) {
  const bool sounds = (sticks_ & 0x100) != 0;
  board_.play(time, sounds ? static_cast<std::int16_t>(left_) : 0, sounds ? static_cast<std::int16_t>(right_) : 0);
  if ((serial_mode_ & kStrobeInterrupts) != 0) {
    board_.dsp().interrupt(1);
    raise(5);
  }
}

// The left sample comes first. At the edge between the two the right one is still the last pair's, and the Jaguar CD's
// discs have their long words so.
void Jerry::receive(std::uint16_t left, std::uint16_t right, std::int64_t time) {
  if (serial_on())
    return;
  left_in_ = left;
  right_in_ = (serial_mode_ & kRisingStrobe) != 0 ? right : right_before_;
  right_before_ = right;
  send_pair(time);
}

std::uint32_t Jerry::read_serial(std::uint32_t offset, std::int64_t time) const {
  if ((offset & 0x1C) == 0x08)
    return left_in_;
  if ((offset & 0x1C) == 0x0C)
    return right_in_;
  if ((offset & 0x1C) != 0x10)
    return 0;
  const std::int64_t left = serial_on() ? next_pair_ - time : 0;
  return left > word_pair_ticks() / 2 ? 1 : 0; // which of the two words is on its way
}

void Jerry::write_serial(std::uint32_t offset, std::uint32_t value, std::int64_t time) {
  switch (offset & 0x1C) {
  case 0x08:
    right_ = static_cast<std::uint16_t>(value & 0xFFFF);
    break;
  case 0x0C:
    left_ = static_cast<std::uint16_t>(value & 0xFFFF);
    break;
  case 0x10:
    serial_clock_ = static_cast<std::uint8_t>(value & 0xFF);
    break;
  case 0x14:
    serial_mode_ = static_cast<std::uint8_t>(value & 0x3F);
    next_pair_ = time + word_pair_ticks();
    break;
  default:
    break;
  }
}

// ---- the controllers ----

// A low line puts its row on the six that come back; several at once give all that is pressed in any of them. The
// second port has its lines the other way round.
unsigned Jerry::pad_lines(int pad) const {
  if ((sticks_ & 0x8000) == 0)
    return 0;
  unsigned result = 0;
  for (int row = 0; row < 4; ++row) {
    const int line = pad == 0 ? row : 7 - row;
    if ((sticks_ >> line & 1) == 0)
      result |= pads_[static_cast<std::size_t>(pad)] >> kRowBits * row & 0x3F;
  }
  return result;
}

std::uint16_t Jerry::read_sticks() {
  polled_ = true;
  const unsigned pressed = (pad_lines(0) >> 1 & 15) << 8 | (pad_lines(1) >> 1 & 15) << 12;
  const unsigned rows = (sticks_ & 0x8000) != 0 ? sticks_ & 0xFEU : 0xFEU;
  return static_cast<std::uint16_t>((0xFF00U & ~pressed) | rows | (eeprom_.output() ? 1U : 0U));
}

std::uint16_t Jerry::read_buttons() {
  polled_ = true;
  const auto pair = [](unsigned lines) { return (lines & 1) << 1 | (lines >> 5 & 1); };
  const unsigned pressed = pair(pad_lines(0)) | pair(pad_lines(1)) << 2;
  return static_cast<std::uint16_t>((0xFF6FU & ~pressed & ~0x10U) | (ntsc_ ? 0x10U : 0U));
}

void Jerry::sync_state(emu::StateArchive& archive) {
  archive.section("jaguar_jerry", 1, [&] {
    for (Timer& timer : timers_) {
      archive.sync("prescaler", timer.prescaler);
      archive.sync("divider", timer.divider);
      archive.sync("ends", timer.ends);
      archive.sync("runs", timer.runs);
    }
    archive.sync("next_pair", next_pair_);
    eeprom_.sync_state(archive);
    archive.sync("left", left_);
    archive.sync("right", right_);
    archive.sync("left_in", left_in_);
    archive.sync("right_in", right_in_);
    archive.sync("right_before", right_before_);
    archive.sync("sticks", sticks_);
    archive.sync("serial_clock", serial_clock_);
    archive.sync("serial_mode", serial_mode_);
    archive.sync("enabled", enabled_);
    archive.sync("pending", pending_);
    archive.sync("polled", polled_);
  });
}

} // namespace vitrine::cores::jaguar
