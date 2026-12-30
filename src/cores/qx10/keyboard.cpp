// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/devices/bus/epson_qx/keyboard/keyboard.cpp, matrix.cpp (BSD-3-Clause, copyright-holders Carl,
//               Brian Johnson)

#include "cores/qx10/keyboard.h"

#include "cores/cpm/key_caps.h"

#include <bit>
#include <string>
#include <utility>

namespace vitrine::cores::qx10 {
namespace {

constexpr int kRamBytes = 128;
// One of the 8049's machine cycles is 15 clocks at 11 MHz: 7488/1375 of the CPU's cycles at 3.9936 MHz.
constexpr std::int64_t kCycleLength = 7488;
constexpr std::int64_t kScale = 1375;

constexpr int kDataBits = 8;
constexpr int kFrameBits = kDataBits + 3; // with the start, parity and stop bits
constexpr std::uint8_t kSerialOut = 0x80; // port 1

} // namespace

HasciKeyboard::HasciKeyboard(std::vector<std::uint8_t> rom)
    : rom_(std::move(rom)), cpu_(Wiring{this}, rom_, kRamBytes) {}

void HasciKeyboard::reset() {
  port1_ = 0xFF;
  port2_ = 0;
  bits_taken_ = 0;
  input_ = true;
  bits_to_send_ = 0;
  is_waiting_ = false;
  cpu_.reset();
}

void HasciKeyboard::receive(std::uint8_t character) {
  if (bits_to_send_ != 0) {
    waiting_ = character;
    is_waiting_ = true;
    return;
  }
  const unsigned parity = static_cast<unsigned>(std::popcount(character)) & 1U;
  // The start bit is 0; the stop bit is 1.
  input_shift_ = static_cast<std::uint16_t>(static_cast<unsigned>(character) << 1 | parity << (kDataBits + 1) |
                                            1U << (kDataBits + 2));
  bits_to_send_ = kFrameBits;
}

std::optional<std::uint8_t> HasciKeyboard::set_clock(bool level, std::int64_t time) {
  run_to(time);
  if (level == clock_) {
    return std::nullopt;
  }
  clock_ = level;
  // The computer's SIO changes its line as the clock falls, and samples the keyboard's as it rises.
  if (level) {
    return take_bit((port1_ & kSerialOut) != 0);
  }
  send_bit();
  return std::nullopt;
}

void HasciKeyboard::send_bit() {
  if (bits_to_send_ == 0) {
    input_ = true;
    return;
  }
  input_ = (input_shift_ & 1) != 0;
  input_shift_ = static_cast<std::uint16_t>(input_shift_ >> 1);
  --bits_to_send_;
  if (bits_to_send_ == 0 && is_waiting_) {
    is_waiting_ = false;
    receive(waiting_);
  }
}

std::optional<std::uint8_t> HasciKeyboard::take_bit(bool level) {
  if (bits_taken_ == 0) {
    if (!level) { // a start bit
      bits_taken_ = 1;
      output_shift_ = 0;
    }
    return std::nullopt;
  }
  if (bits_taken_ < kFrameBits - 1) {
    output_shift_ = static_cast<std::uint16_t>(output_shift_ | (level ? 1U : 0U) << (bits_taken_ - 1));
    ++bits_taken_;
    return std::nullopt;
  }
  bits_taken_ = 0;
  if (!level) { // no stop bit: noise
    return std::nullopt;
  }
  return static_cast<std::uint8_t>(output_shift_);
}

void HasciKeyboard::run_to(std::int64_t time) {
  while (time_ < time * kScale) {
    time_ += cpu_.step() * kCycleLength;
  }
}

void HasciKeyboard::Wiring::port_out(int port, std::uint8_t value) {
  // Port 1: bits 0 to 3 choose the row of keys, 7 is the line to the computer. Port 2 has the lights.
  (port == 1 ? keyboard->port1_ : keyboard->port2_) = value;
}

void HasciKeyboard::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard", 1, [&] {
    cpu_.sync_state(archive);
    archive.sync_array("matrix", std::span(matrix_));
    archive.sync("time", time_);
    archive.sync("port1", port1_);
    archive.sync("port2", port2_);
    archive.sync("clock", clock_);
    archive.sync("bits_taken", bits_taken_);
    archive.sync("output_shift", output_shift_);
    archive.sync("input", input_);
    archive.sync("input_shift", input_shift_);
    archive.sync("bits_to_send", bits_to_send_);
    archive.sync("waiting", waiting_);
    archive.sync("is_waiting", is_waiting_);
  });
}

// From a photograph of the keyboard. The groups at the right are 1.2 keys away from the letters in the photograph.
std::vector<emu::KeyboardRow> keyboard_rows() {
  using cpm::gap;
  using cpm::grey;
  using cpm::key;
  using cpm::shift;
  std::vector<emu::KeyboardRow> rows(6);
  auto stop = grey("Key Stop", "STOP");
  stop.accent = true; // the red key
  rows[0].indent = 1.5f;
  rows[0].keys = {stop,
                  grey("Key Help", "HELP"),
                  grey("Key Copy Disk", "COPY DISK"),
                  grey("Key Undo", "UNDO"),
                  gap(1.0f),
                  grey("Key Store", "STORE"),
                  grey("Key Retrieve", "RE- TRIEVE"),
                  grey("Key Print", "PRINT"),
                  grey("Key Index", "INDEX"),
                  grey("Key Mail", "MAIL"),
                  gap(1.0f),
                  grey("Key Menu", "MENU"),
                  grey("Key Calc", "CALC"),
                  grey("Key Sched", "SCHED"),
                  grey("Key Draw", "DRAW"),
                  gap(2.0f),
                  grey("Key Bold", "BOLD"),
                  grey("Key Italic", "ITALIC"),
                  grey("Key Size", "SIZE"),
                  grey("Key Style", "STYLE")};
  rows[1].keys = {grey("Key Mar Sel", "MAR SEL"),
                  gap(0.5f),
                  key("Key Caret", "\xC2\xB1", "^"),
                  key("Key 1", "1", "!"),
                  key("Key 2", "2", "@"),
                  key("Key 3", "3", "#"),
                  key("Key 4", "4", "$"),
                  key("Key 5", "5", "%"),
                  key("Key 6", "6", "\xC2\xA2"),
                  key("Key 7", "7", "&"),
                  key("Key 8", "8", "*"),
                  key("Key 9", "9", "("),
                  key("Key 0", "0", ")"),
                  key("Key Minus", "-", "_"),
                  key("Key Equals", "=", "+"),
                  key("Key Backslash", "\\", "\xC2\xB0"),
                  grey("Key Backspace", "\xE2\x8C\xAB"),
                  gap(0.5f),
                  grey("Key Delete", "\xE2\x8C\xA6"),
                  grey("Key Line", "LINE"),
                  gap(1.0f),
                  grey("Key Dec Tab", "DEC. TAB"),
                  grey("Key Pad Divide", "\xC3\xB7"),
                  grey("Key Pad Multiply", "\xC3\x97"),
                  grey("Key Pad Equals", "=")};
  rows[2].indent = 1.5f;
  rows[2].keys = {grey("Key Tab", "TAB", 1.5f),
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
                  key("Key Half", "\xC2\xBD", "\xC2\xBC"),
                  key("Key Less Than", "<", "["),
                  key("Key Greater Than", ">", "]"),
                  gap(1.0f),
                  grey("Key Insert", "INSERT"),
                  grey("Key Word", "WORD"),
                  gap(1.0f),
                  key("Key Pad 7", "7"),
                  key("Key Pad 8", "8"),
                  key("Key Pad 9", "9"),
                  grey("Key Pad Minus", "-")};
  rows[3].keys = {grey("Key Tab Rel", "TAB REL"),
                  gap(0.65f),
                  grey("Key Shift Lock", "SHIFT LOCK", 1.5f),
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
                  grey("Key Return", "RETURN", 1.5f),
                  gap(1.35f),
                  grey("Key Up", cpm::kArrowUp, 2.0f),
                  gap(1.0f),
                  key("Key Pad 4", "4"),
                  key("Key Pad 5", "5"),
                  key("Key Pad 6", "6"),
                  grey("Key Pad Plus", "+")};
  rows[4].keys = {grey("Key Tab Set", "TAB SET"),
                  gap(0.65f),
                  shift("Key Left Shift", "SHIFT", 2.0f),
                  key("Key Z", "Z"),
                  key("Key X", "X"),
                  key("Key C", "C"),
                  key("Key V", "V"),
                  key("Key B", "B"),
                  key("Key N", "N"),
                  key("Key M", "M"),
                  key("Key Comma", ","),
                  key("Key Period", "."),
                  key("Key Slash", "/", "?"),
                  shift("Key Right Shift", "SHIFT", 2.0f),
                  gap(1.35f),
                  grey("Key Left", cpm::kArrowLeft),
                  grey("Key Right", cpm::kArrowRight),
                  gap(1.0f),
                  key("Key Pad 1", "1"),
                  key("Key Pad 2", "2"),
                  key("Key Pad 3", "3"),
                  grey("Key Pad Enter", "ENTER")};
  rows[5].indent = 2.65f;
  rows[5].keys = {shift("Key Left Ctrl", "CTRL", 1.0f),
                  gap(1.0f),
                  key("Key Space", "", "", 8.0f),
                  shift("Key Grph Shift", "GRPH SHIFT", 1.0f),
                  shift("Key Right Ctrl", "CTRL", 1.0f),
                  gap(2.35f),
                  grey("Key Down", cpm::kArrowDown, 2.0f),
                  gap(1.0f),
                  key("Key Pad 0", "0", "", 2.0f),
                  key("Key Pad Period", ".")};
  return rows;
}

} // namespace vitrine::cores::qx10
