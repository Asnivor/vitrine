// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/bus/keytronic/kay_kbd.cpp (BSD-3-Clause, copyright-holders Vas Crabb)

#include "cores/kaypro/keyboard.h"

#include "cores/cpm/key_caps.h"

#include <utility>

namespace vitrine::cores::kaypro {
namespace {

constexpr int kRamBytes = 128;
constexpr std::int64_t kCrystal = 6'000'000;
constexpr std::int64_t kClocksPerCycle = 15;
constexpr std::int64_t kScale = 1000;
constexpr std::int64_t kBitCycles = kCrystal / kClocksPerCycle / 300; // of 300 baud
constexpr int kDataBits = 8;
constexpr int kFrameBits = 10; // with the start and stop bits

constexpr std::uint8_t kSpeaker = 0x20; // port 2
constexpr std::uint8_t kSerialOut = 0x80;

} // namespace

SerialKeyboard::SerialKeyboard(std::vector<std::uint8_t> rom, std::int64_t cpu_hz, Listener& listener)
    : rom_(std::move(rom)), listener_(listener), cycle_length_(cpu_hz * kClocksPerCycle * kScale / kCrystal),
      cpu_(Wiring{this}, rom_, kRamBytes) {
  matrix_.fill(0xFF);
  cpu_.set_timer_read_late(true);
}

void SerialKeyboard::reset() {
  bus_ = 0;
  bits_left_ = 0;
  input_active_ = false;
  is_waiting_ = false;
  cpu_.reset();
}

void SerialKeyboard::set_keys(const std::array<std::uint8_t, kRows>& matrix, std::uint8_t modifiers) {
  matrix_ = matrix;
  modifiers_ = modifiers;
}

void SerialKeyboard::receive(std::uint8_t character) {
  if (input_active_) {
    waiting_ = character;
    is_waiting_ = true;
    return;
  }
  input_active_ = true;
  input_start_ = cycles_;
  input_shift_ = static_cast<std::uint16_t>(0xFE00 | character << 1); // the start bit is 0, the stop bit 1
}

bool SerialKeyboard::input_line() const {
  if (!input_active_) {
    return true;
  }
  const auto bit = (cycles_ - input_start_) / kBitCycles;
  return bit >= kFrameBits || (input_shift_ >> bit & 1) != 0;
}

void SerialKeyboard::run_to(std::int64_t time) {
  while (time_ < time * kScale) {
    const int cycles = cpu_.step();
    cycles_ += cycles;
    time_ += cycles * cycle_length_;
    if (bits_left_ != 0 && cycles_ >= next_sample_) {
      sample_output();
    }
    if (input_active_ && cycles_ - input_start_ >= kFrameBits * kBitCycles) {
      input_active_ = false;
      if (is_waiting_) {
        is_waiting_ = false;
        receive(waiting_);
      }
    }
  }
}

void SerialKeyboard::sample_output() {
  next_sample_ += kBitCycles;
  --bits_left_;
  const bool level = (port2_ & kSerialOut) != 0;
  if (bits_left_ != 0) {
    output_shift_ = static_cast<std::uint8_t>(output_shift_ >> 1 | (level ? 0x80 : 0));
  } else if (level) { // a stop bit, as there should be
    listener_.keyboard_sent(output_shift_);
  }
}

std::uint8_t SerialKeyboard::Wiring::port_in(int port) {
  if (port == 1) {
    const std::size_t row = keyboard->bus_ & 0x0FU;
    return row < kRows ? keyboard->matrix_[row] : 0xFF;
  }
  return static_cast<std::uint8_t>(keyboard->modifiers_ | 0xF8);
}

void SerialKeyboard::Wiring::port_out(int port, std::uint8_t value) {
  if (port != 2) {
    return;
  }
  const auto changed = static_cast<std::uint8_t>(keyboard->port2_ ^ value);
  keyboard->port2_ = value;
  if ((changed & kSpeaker) != 0) {
    keyboard->listener_.keyboard_speaker((value & kSpeaker) != 0, keyboard->time_ / kScale);
  }
  if ((changed & kSerialOut) != 0 && (value & kSerialOut) == 0 && keyboard->bits_left_ == 0) {
    keyboard->bits_left_ = kDataBits + 1; // a start bit: the first sample is in the middle of the next one
    keyboard->next_sample_ = keyboard->cycles_ + kBitCycles + kBitCycles / 2;
  }
}

void SerialKeyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    cpu_.sync_state(archive);
    archive.sync("time", time_);
    archive.sync("cycles", cycles_);
    archive.sync_array("matrix", std::span(matrix_));
    archive.sync("modifiers", modifiers_);
    archive.sync("bus", bus_);
    archive.sync("port2", port2_);
    archive.sync("next_sample", next_sample_);
    archive.sync("bits_left", bits_left_);
    archive.sync("output_shift", output_shift_);
    archive.sync("input_shift", input_shift_);
    archive.sync("input_start", input_start_);
    archive.sync("input_active", input_active_);
    archive.sync("waiting", waiting_);
    archive.sync("is_waiting", is_waiting_);
  });
}

// From photographs of the machines. RETURN covers two rows, as ENTER does on the pad.
std::vector<emu::KeyboardRow> keyboard_rows(bool blue_pad) {
  using cpm::gap;
  using cpm::key;
  using cpm::shift;
  std::vector<emu::KeyboardRow> rows(6);
  rows[0].indent = 11.75f;
  rows[0].keys = {key("Key Up", cpm::kArrowUp), key("Key Down", cpm::kArrowDown), key("Key Left", cpm::kArrowLeft),
                  key("Key Right", cpm::kArrowRight)};
  rows[1].indent = 0.75f;
  rows[1].keys = {key("Key Esc", "ESC"),
                  key("Key 1", "1", "!"),
                  key("Key 2", "2", "@"),
                  key("Key 3", "3", "#"),
                  key("Key 4", "4", "$"),
                  key("Key 5", "5", "%"),
                  key("Key 6", "6", "^"),
                  key("Key 7", "7", "&"),
                  key("Key 8", "8", "*"),
                  key("Key 9", "9", "("),
                  key("Key 0", "0", ")"),
                  key("Key Minus", "-", "_"),
                  key("Key Equals", "=", "+"),
                  key("Key Grave", "`", "~"),
                  key("Key Backspace", "BACK SPACE"),
                  gap(1.5f),
                  key("Key Pad 7", "7"),
                  key("Key Pad 8", "8"),
                  key("Key Pad 9", "9"),
                  key("Key Pad Minus", "-")};
  rows[2].indent = 0.75f;
  rows[2].keys = {key("Key Tab", "TAB", "", 1.5f),
                  key("Key Q", "Q"),
                  key("Key W", "W"),
                  key("Key E", "E"),
                  key("Key R", "R"),
                  key("Key T", "T"),
                  key("Key Y", "Y"),
                  key("Key U", "U"),
                  key("Key I", "I"),
                  key("Key O", "O"),
                  key("Key P", "P"),
                  key("Key Left Bracket", "[", "{"),
                  key("Key Right Bracket", "]", "}"),
                  gap(1.0f),
                  key("Key Del", "DEL"),
                  gap(1.0f),
                  key("Key Pad 4", "4"),
                  key("Key Pad 5", "5"),
                  key("Key Pad 6", "6"),
                  key("Key Pad Comma", ",")};
  rows[3].keys = {shift("Key Ctrl", "CTRL", 1.0f),
                  key("Key Caps Lock", "CAPS LOCK", "", 1.5f),
                  key("Key A", "A"),
                  key("Key S", "S"),
                  key("Key D", "D"),
                  key("Key F", "F"),
                  key("Key G", "G"),
                  key("Key H", "H"),
                  key("Key J", "J"),
                  key("Key K", "K"),
                  key("Key L", "L"),
                  key("Key Semicolon", ";", ":"),
                  key("Key Apostrophe", "'", "\""),
                  key("Key Return", "RETURN", "", 1.75f),
                  key("Key Backslash", "\\", "|"),
                  gap(1.0f),
                  key("Key Pad 1", "1"),
                  key("Key Pad 2", "2"),
                  key("Key Pad 3", "3"),
                  key("Key Pad Enter", "ENTER")};
  rows[4].indent = 1.0f;
  rows[4].keys = {shift("Key Shift", "SHIFT", 2.0f),
                  key("Key Z", "Z"),
                  key("Key X", "X"),
                  key("Key C", "C"),
                  key("Key V", "V"),
                  key("Key B", "B"),
                  key("Key N", "N"),
                  key("Key M", "M"),
                  key("Key Comma", ",", "<"),
                  key("Key Period", ".", ">"),
                  key("Key Slash", "/", "?"),
                  shift("Key Shift", "SHIFT", 2.0f),
                  key("Key Line Feed", "LINE FEED"),
                  gap(1.25f),
                  key("Key Pad 0", "0", "", 2.0f),
                  key("Key Pad Period", ".")};
  rows[5].indent = 3.25f;
  rows[5].keys = {key("Key Space", "", "", 8.75f)};
  for (auto& row : rows) {
    for (auto& cap : row.keys) {
      cap.modifier = false; // every key is the same colour, but for the Kaypro II's pad
      cap.accent = blue_pad && cap.control.starts_with("Key Pad");
    }
  }
  return rows;
}

} // namespace vitrine::cores::kaypro
