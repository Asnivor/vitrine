// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/microcraft/dim68k_kbd.cpp (BSD-3-Clause, AJR), for the processor's wiring and for which
// key is where in the matrix
// Modifications: written anew as a part of Vitrine's

#include "cores/dim68k/keyboard.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

namespace vitrine::cores::dim68k {

namespace {

constexpr auto kPlain = MatrixKey::kPlain;
constexpr auto kModifier = MatrixKey::kModifier;
constexpr auto kShift = MatrixKey::kShift;

} // namespace

// The keys as they lie: the ten function keys in two columns at the left, the typing keys with the backslash left of
// the shift and a wide RETRN, and the pad with its ENTER. The function keys are on Alt and a digit on the PC's
// keyboard, whose own function keys are Vitrine's.
const std::vector<MatrixRow>& Keyboard::rows() {
  static const std::vector<MatrixRow> kRows = {
      {{{"Key F1", "F1", "", "", 10, 0, "Alt+1", 1.0f, kModifier},
        {"Key F2", "F2", "", "", 9, 5, "Alt+2", 1.0f, kModifier},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key Esc", "ESC", "", "", 9, 0, "Escape", 1.0f, kModifier},
        {"Key 1", "1", "!", "", 8, 5, "1", 1.0f, kPlain},
        {"Key 2", "2", "@", "", 8, 0, "2", 1.0f, kPlain},
        {"Key 3", "3", "#", "", 7, 5, "3", 1.0f, kPlain},
        {"Key 4", "4", "$", "", 7, 0, "4", 1.0f, kPlain},
        {"Key 5", "5", "%", "", 10, 5, "5", 1.0f, kPlain},
        {"Key 6", "6", "^", "", 6, 0, "6", 1.0f, kPlain},
        {"Key 7", "7", "&", "", 6, 5, "7", 1.0f, kPlain},
        {"Key 8", "8", "*", "", 5, 0, "8", 1.0f, kPlain},
        {"Key 9", "9", "(", "", 5, 5, "9", 1.0f, kPlain},
        {"Key 0", "0", ")", "", 4, 0, "0", 1.0f, kPlain},
        {"Key -", "-", "_", "", 4, 5, "-", 1.0f, kPlain},
        {"Key =", "=", "+", "", 3, 0, "=", 1.0f, kPlain},
        {"Key Backspace", "BACK SPACE", "", "", 2, 0, "Backspace", 2.0f, kModifier},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key Num Lock", "NUM LOCK", "", "", 0, 0, "Home", 2.0f, kModifier},
        {"Key Break", "SCROLL LOCK", "BREAK", "", 1, 0, "End", 2.0f, kModifier}}},
      {{{"Key F3", "F3", "", "", 10, 1, "Alt+3", 1.0f, kModifier},
        {"Key F4", "F4", "", "", 9, 7, "Alt+4", 1.0f, kModifier},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key Tab", "TAB", "", "", 9, 1, "Tab", 1.5f, kModifier},
        {"Key Q", "Q", "", "", 8, 7, "Q", 1.0f, kPlain},
        {"Key W", "W", "", "", 8, 1, "W", 1.0f, kPlain},
        {"Key E", "E", "", "", 10, 7, "E", 1.0f, kPlain},
        {"Key R", "R", "", "", 7, 1, "R", 1.0f, kPlain},
        {"Key T", "T", "", "", 7, 7, "T", 1.0f, kPlain},
        {"Key Y", "Y", "", "", 6, 1, "Y", 1.0f, kPlain},
        {"Key U", "U", "", "", 6, 7, "U", 1.0f, kPlain},
        {"Key I", "I", "", "", 5, 1, "I", 1.0f, kPlain},
        {"Key O", "O", "", "", 5, 7, "O", 1.0f, kPlain},
        {"Key P", "P", "", "", 4, 1, "P", 1.0f, kPlain},
        {"Key [", "[", "{", "", 4, 7, "[", 1.0f, kPlain},
        {"Key ]", "]", "}", "", 3, 1, "]", 1.0f, kPlain},
        {"", "", "", "", -1, 0, "", 1.5f},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Pad 7", "7", "HOME", "", 2, 1, "Keypad 7", 1.0f, kPlain},
        {"Pad 8", "8", "↑", "", 2, 7, "Up, Keypad 8", 1.0f, kPlain},
        {"Pad 9", "9", "PG UP", "", 1, 1, "Keypad 9", 1.0f, kPlain},
        {"Pad -", "-", "", "", 1, 7, "Keypad -", 1.0f, kPlain}}},
      {{{"Key F5", "F5", "", "", 10, 3, "Alt+5", 1.0f, kModifier},
        {"Key F6", "F6", "", "", 10, 2, "Alt+6", 1.0f, kModifier},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key Ctrl", "CTRL", "", "", 0, 3, "Left Ctrl, Right Ctrl", 1.75f, kShift},
        {"Key A", "A", "", "", 9, 2, "A", 1.0f, kPlain},
        {"Key S", "S", "", "", 8, 3, "S", 1.0f, kPlain},
        {"Key D", "D", "", "", 8, 2, "D", 1.0f, kPlain},
        {"Key F", "F", "", "", 7, 3, "F", 1.0f, kPlain},
        {"Key G", "G", "", "", 7, 2, "G", 1.0f, kPlain},
        {"Key H", "H", "", "", 6, 3, "H", 1.0f, kPlain},
        {"Key J", "J", "", "", 6, 2, "J", 1.0f, kPlain},
        {"Key K", "K", "", "", 5, 3, "K", 1.0f, kPlain},
        {"Key L", "L", "", "", 5, 2, "L", 1.0f, kPlain},
        {"Key ;", ";", ":", "", 4, 3, ";", 1.0f, kPlain},
        {"Key '", "'", "\"", "", 4, 2, "'", 1.0f, kPlain},
        {"Key `", "`", "~", "", 3, 7, "`", 1.0f, kPlain},
        {"Key Return", "RETRN", "", "", 3, 2, "Return", 2.25f, kModifier},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Pad 4", "4", "←", "", 2, 3, "Left, Keypad 4", 1.0f, kPlain},
        {"Pad 5", "5", "", "", 2, 2, "Keypad 5", 1.0f, kPlain},
        {"Pad 6", "6", "→", "", 1, 3, "Right, Keypad 6", 1.0f, kPlain},
        {"Pad +", "+", "", "", 1, 2, "Keypad +", 1.0f, kPlain}}},
      {{{"Key F7", "F7", "", "", 9, 6, "Alt+7", 1.0f, kModifier},
        {"Key F8", "F8", "", "", 9, 3, "Alt+8", 1.0f, kModifier},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key \\", "\\", "|", "", 9, 4, "\\", 1.0f, kPlain},
        {"Key Left Shift", "SHIFT", "", "", 0, 6, "Left Shift", 1.25f, kShift},
        {"Key Z", "Z", "", "", 8, 6, "Z", 1.0f, kPlain},
        {"Key X", "X", "", "", 8, 4, "X", 1.0f, kPlain},
        {"Key C", "C", "", "", 7, 6, "C", 1.0f, kPlain},
        {"Key V", "V", "", "", 7, 4, "V", 1.0f, kPlain},
        {"Key B", "B", "", "", 10, 6, "B", 1.0f, kPlain},
        {"Key N", "N", "", "", 6, 4, "N", 1.0f, kPlain},
        {"Key M", "M", "", "", 5, 6, "M", 1.0f, kPlain},
        {"Key ,", ",", "<", "", 5, 4, ",", 1.0f, kPlain},
        {"Key .", ".", ">", "", 4, 6, ".", 1.0f, kPlain},
        {"Key /", "/", "?", "", 10, 4, "/", 1.0f, kPlain},
        {"Key Right Shift", "SHIFT", "", "", 0, 1, "Right Shift", 1.75f, kShift},
        {"Key *", "*", "PRTSC", "", 3, 4, "Keypad *", 1.0f, kPlain},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Pad 1", "1", "END", "", 2, 6, "Keypad 1", 1.0f, kPlain},
        {"Pad 2", "2", "↓", "", 2, 4, "Down, Keypad 2", 1.0f, kPlain},
        {"Pad 3", "3", "PG DN", "", 1, 6, "Keypad 3", 1.0f, kPlain},
        {"Pad Enter", "ENTER", "", "", 1, 4, "Keypad Enter", 1.0f, kPlain}}},
      {{{"Key F9", "F9", "", "", 6, 6, "Alt+9", 1.0f, kModifier},
        {"Key F10", "F10", "", "", 3, 6, "Alt+0", 1.0f, kModifier},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Key Alt", "ALT", "", "", 0, 2, "PageUp", 2.0f, kModifier},
        {"Key Space", "", "", "", 4, 4, "Space", 9.0f, kPlain},
        {"Key Caps Lock", "CAPS LOCK", "", "", 0, 4, "CapsLock", 2.0f, kModifier},
        {"", "", "", "", -1, 0, "", 1.0f},
        {"", "", "", "", -1, 0, "", 0.5f},
        {"Pad 0", "0", "INS", "", 2, 5, "Keypad 0", 2.0f, kPlain},
        {"Pad .", ".", "DEL", "", 1, 5, "Delete, Keypad .", 2.0f, kPlain}}},
  };
  return kRows;
}

Keyboard::Keyboard(emu::ControllerDefinition& controller, std::vector<std::uint8_t> program,
                   std::vector<std::uint8_t> table, std::int64_t machine_hz)
    : keys_(controller, rows()), program_(std::move(program)), table_(std::move(table)), machine_hz_(machine_hz),
      cpu_(Link{this}, program_) {}

void Keyboard::reset(std::int64_t clock) {
  origin_ = clock;
  cycles_ = 0;
  keys_in_ = 0xFF;
  receiving_ = false;
  quiet_until_ = 0;
  first_ = 0;
  queued_ = 0;
  cpu_.reset();
}

// The EPROM's address is what the program has put on port 1, and port 2's lowest bit; it is there twice over in each
// 1K.
std::uint8_t Keyboard::table_byte() const {
  constexpr std::size_t kTableMask = 0x1FF;
  const std::size_t address = (static_cast<std::size_t>(port2_ & 1) << 8) | port1_;
  return table_[address & kTableMask];
}

void Keyboard::latch_row() {
  const std::size_t row = port1_ & 0x0F;
  keys_in_ = row < kRows ? static_cast<std::uint8_t>(~keys_.line(row) & 0xFF) : std::uint8_t{0xFF};
}

void Keyboard::run_to(std::int64_t clock) {
  const std::int64_t target = (clock - origin_) * kCyclesHz / machine_hz_;
  while (cycles_ < target) {
    cycles_ += cpu_.step();
    watch_line();
  }
}

// The line rests high. A start bit, then eight bits from the lowest, each looked at in its middle; what follows them
// (a parity bit and the stop) is let pass.
void Keyboard::watch_line() {
  const bool high = (port2_ & kLine) != 0;
  if (!receiving_) {
    if (!high && cycles_ >= quiet_until_) {
      receiving_ = true;
      start_ = cycles_;
      bit_ = 0;
      shift_ = 0;
    }
    return;
  }
  constexpr int kDataBits = 8;
  if (cycles_ < start_ + kBitCycles * (2 * bit_ + 3) / 2) {
    return;
  }
  if (high) {
    shift_ = static_cast<std::uint8_t>(shift_ | (1 << bit_));
  }
  if (++bit_ < kDataBits) {
    return;
  }
  receiving_ = false;
  quiet_until_ = start_ + kBitCycles * 41 / 4; // a quarter into the stop bit
  if (queued_ < kQueueSize) {
    queue_[(first_ + queued_) % kQueueSize] = shift_;
    ++queued_;
  }
}

std::optional<std::uint8_t> Keyboard::take() {
  if (queued_ == 0) {
    return std::nullopt;
  }
  const std::uint8_t value = queue_[first_];
  first_ = (first_ + 1) % kQueueSize;
  --queued_;
  return value;
}

void Keyboard::sync_state(emu::StateArchive& archive) {
  archive.section("dim68k_keyboard", 1, [&] {
    cpu_.sync_state(archive);
    archive.sync("origin", origin_);
    archive.sync("cycles", cycles_);
    archive.sync("port1", port1_);
    archive.sync("port2", port2_);
    archive.sync("keys_in", keys_in_);
    archive.sync("receiving", receiving_);
    archive.sync("start", start_);
    archive.sync("quiet_until", quiet_until_);
    archive.sync("bit", bit_);
    archive.sync("shift", shift_);
    archive.sync_array("queue", std::span(queue_));
    archive.sync("first", first_);
    archive.sync("queued", queued_);
  });
}

} // namespace vitrine::cores::dim68k
