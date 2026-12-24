// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/heathkit/h8_panel.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>

namespace vitrine::cores::heathkit {
namespace {

// The keys are on two lines of eight; each line gives the number of the key held on it.
constexpr std::size_t kLowLine = 0;
constexpr std::size_t kHighLine = 1;
constexpr int kZeroBit = 0x01;
constexpr int kAlterBit = 0x20;
constexpr int kMemoryBit = 0x40;

MatrixKey key(const char* control, const char* label, const char* second, int line, int bit) {
  return {control, label, second, "", line, bit, "", 1.0f, MatrixKey::kAccent};
}

// As on the panel; the second legends are what the keys do by themselves.
std::vector<MatrixRow> rows() {
  return {
      {{key("Panel 7", "7", "SI", 0, 7), key("Panel 8", "8", "LOAD", 1, 0), key("Panel 9", "9", "DUMP", 1, 1),
        key("Panel +", "+", "", 1, 2)}},
      {{key("Panel 4", "4", "GO", 0, 4), key("Panel 5", "5", "IN", 0, 5), key("Panel 6", "6", "OUT", 0, 6),
        key("Panel -", "-", "", 1, 3)}},
      {{key("Panel 1", "1", "SP", 0, 1), key("Panel 2", "2", "AF", 0, 2), key("Panel 3", "3", "BC", 0, 3),
        key("Panel Cancel", "*", "CANCEL", 1, 4)}},
      {{key("Panel 0", "0", "", 0, 0), key("Panel Register", ".", "REG", 1, 7), key("Panel Memory", "#", "MEM", 1, 6),
        key("Panel Alter", "/", "ALTER", 1, 5)}},
  };
}

constexpr int kDigitWidth = 22;
constexpr int kDigitHeight = 28;
constexpr int kDotSegment = 7;

float width_of(const emu::KeyboardRow& row) {
  float width = row.indent;
  for (const emu::KeyCap& cap : row.keys) {
    width += cap.width;
  }
  return width;
}

} // namespace

H8Panel::H8Panel(emu::ControllerDefinition& controller, int clock_hz, std::vector<std::uint8_t> font)
    : keys_(controller, rows()), strip_(std::move(font)), tick_clocks_(clock_hz / 500),
      half_wave_clocks_(clock_hz / 2000), afterglow_(clock_hz / 25), next_tick_(tick_clocks_) {}

void H8Panel::reset() {
  digits_ = {};
  digit_ = 0;
  segments_ = 0;
  monitor_lamp_ = false;
  beeping_ = false;
  clock_on_ = true;
  clock_interrupt_ = false;
  stepping_ = false;
  was_disabled_ = true;
  step_interrupt_ = false;
}

void H8Panel::sample(const emu::InputFrame& input) {
  keys_.sample(input);
  const bool zero = (keys_.line(kLowLine) & kZeroBit) != 0;
  reset_pressed_ = zero && (keys_.line(kHighLine) & kAlterBit) != 0;
  call_pressed_ = zero && !reset_pressed_ && (keys_.line(kHighLine) & kMemoryBit) != 0;
}

std::uint8_t H8Panel::read_keys() const {
  int value = 0xFF;
  const std::uint32_t low = keys_.line(kLowLine);
  const std::uint32_t high = keys_.line(kHighLine);
  for (int number = 0; number < 8; ++number) {
    if (((low >> number) & 1) != 0) {
      value &= ~(number << 1 | 0x01);
    }
    if (((high >> number) & 1) != 0) {
      value &= ~(number << 5 | 0x10);
    }
  }
  return static_cast<std::uint8_t>(value);
}

void H8Panel::write_control(std::uint8_t value, std::int64_t clock) {
  constexpr int kDigit = 0x0F;
  constexpr int kNoStepping = 0x10;
  constexpr int kNoMonitorLamp = 0x20;
  constexpr int kClockOn = 0x40;
  constexpr int kNoBeep = 0x80;
  clock_interrupt_ = false;
  digit_ = value & kDigit;
  light_digit(clock);
  monitor_lamp_ = (value & kNoMonitorLamp) == 0;
  beeping_ = (value & kNoBeep) == 0;
  clock_on_ = (value & kClockOn) != 0;
  stepping_ = (value & kNoStepping) == 0;
  if (!stepping_) {
    was_disabled_ = true;
    step_interrupt_ = false;
  }
}

void H8Panel::write_segments(std::uint8_t value, std::int64_t clock) {
  segments_ = static_cast<std::uint8_t>(~value);
  light_digit(clock);
}

// Each digit is lit for one turn of the clock in nine, and the eye keeps it until the next.
void H8Panel::light_digit(std::int64_t clock) {
  if (digit_ >= 1 && digit_ <= kDigits) {
    digits_[static_cast<std::size_t>(digit_ - 1)] = {segments_, clock + afterglow_};
  }
}

void H8Panel::draw_digit(int left, int segments, std::span<std::uint32_t> out) const {
  constexpr int kTop = 8;
  constexpr int kThick = 3; // dots are half as wide as high
  constexpr int kAcross = 6;
  constexpr int kHalf = kDigitHeight / 2;
  struct Bar {
    int left, top, width, height;
  };
  // from bit 0: g, a, b, c, d, e, f, and the point
  constexpr std::array<Bar, 8> kBars = {{{kAcross, kHalf - 1, kDigitWidth - 2 * kAcross, kThick},
                                         {kAcross, 0, kDigitWidth - 2 * kAcross, kThick},
                                         {kDigitWidth - kAcross, 1, kAcross - 1, kHalf - 2},
                                         {kDigitWidth - kAcross, kHalf + 2, kAcross - 1, kHalf - 2},
                                         {kAcross, kDigitHeight - 1, kDigitWidth - 2 * kAcross, kThick},
                                         {1, kHalf + 2, kAcross - 1, kHalf - 2},
                                         {1, 1, kAcross - 1, kHalf - 2},
                                         {kDigitWidth + 1, kDigitHeight - 1, kAcross - 1, kThick}}};
  static_assert(kBars.size() == kDotSegment + 1);
  for (std::size_t bar = 0; bar < kBars.size(); ++bar) {
    const Bar& at = kBars[bar];
    const double level = ((segments >> bar) & 1) != 0 ? 1.0 : 0.0;
    PanelStrip::fill(left + at.left, kTop + at.top, at.width, at.height, PanelStrip::lamp_colour(level), out);
  }
}

void H8Panel::draw(std::int64_t clock, bool interrupts_enabled, std::span<std::uint32_t> out) {
  constexpr int kFirstDigit = 40;
  constexpr int kDigitStep = 32;
  constexpr int kGroupGap = 20; // the digits are in threes, for a byte each
  PanelStrip::clear(out);
  for (int digit = 0; digit < kDigits; ++digit) {
    const Digit& shown = digits_[static_cast<std::size_t>(digit)];
    const int left = kFirstDigit + digit * kDigitStep + digit / 3 * kGroupGap;
    draw_digit(left, clock < shown.lit_until ? shown.segments : 0, out);
  }
  struct Lamp {
    std::string_view legend;
    bool on;
  };
  const std::array<Lamp, 4> lamps = {
      {{"PWR", true}, {"MON", monitor_lamp_}, {"RUN", instruction_seen_}, {"ION", interrupts_enabled}}};
  constexpr int kFirstLamp = 460;
  constexpr int kLampStep = 60;
  constexpr int kLampTop = 20;
  for (std::size_t index = 0; index < lamps.size(); ++index) {
    strip_.lamp(kFirstLamp + static_cast<int>(index) * kLampStep, kLampTop, lamps[index].legend,
                lamps[index].on ? 1.0 : 0.0, out);
  }
  instruction_seen_ = false;
}

std::vector<emu::KeyboardRow> H8Panel::layout_beside(std::vector<emu::KeyboardRow> rows) const {
  constexpr float kGap = 1.0f;
  float widest = 0;
  for (const emu::KeyboardRow& row : rows) {
    widest = std::max(widest, width_of(row));
  }
  const std::vector<emu::KeyboardRow> keys = keys_.layout();
  for (std::size_t row = 0; row < keys.size() && row + 1 < rows.size(); ++row) {
    emu::KeyboardRow& beside = rows[row + 1]; // below the row of function keys
    emu::KeyCap gap;
    gap.width = widest + kGap - width_of(beside);
    beside.keys.push_back(gap);
    beside.keys.insert(beside.keys.end(), keys[row].keys.begin(), keys[row].keys.end());
  }
  return rows;
}

void H8Panel::sync_state(emu::StateArchive& archive) {
  archive.section("h8_panel", 1, [&] {
    for (std::size_t index = 0; index < digits_.size(); ++index) {
      archive.section("digit" + std::to_string(index), 1, [&] {
        archive.sync("segments", digits_[index].segments);
        archive.sync("lit_until", digits_[index].lit_until);
      });
    }
    archive.sync("reset_pressed", reset_pressed_);
    archive.sync("call_pressed", call_pressed_);
    archive.sync("digit", digit_);
    archive.sync("segments", segments_);
    archive.sync("monitor_lamp", monitor_lamp_);
    archive.sync("beeping", beeping_);
    archive.sync("clock_on", clock_on_);
    archive.sync("clock_interrupt", clock_interrupt_);
    archive.sync("stepping", stepping_);
    archive.sync("was_disabled", was_disabled_);
    archive.sync("step_interrupt", step_interrupt_);
    archive.sync("instruction_seen", instruction_seen_);
    archive.sync("next_tick", next_tick_);
  });
}

} // namespace vitrine::cores::heathkit
