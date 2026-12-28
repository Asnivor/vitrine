// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0 src/devices/video/upd7227.cpp and upd7227.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/video/upd7227/upd7227.h"

#include <span>

namespace vitrine::devices {
namespace {

// The commands.
constexpr std::uint8_t kDisplayOff = 0x08;
constexpr std::uint8_t kDisplayOn = 0x09;
constexpr std::uint8_t kResetBit = 0x20; // and the bit's number
constexpr std::uint8_t kSetBit = 0x40;
constexpr std::uint8_t kBitCommand = 0xF8;
constexpr std::uint8_t kReadMode = 0x60;
constexpr std::uint8_t kWriteMode = 0x64;
constexpr std::uint8_t kOrMode = 0x68;
constexpr std::uint8_t kAndMode = 0x6C;
constexpr std::uint8_t kComplementMode = 0x72;
constexpr std::uint8_t kLoadPointer = 0x80; // and the address
constexpr std::uint8_t kPointerMask = 0x7F;

constexpr int kBits = 8;

} // namespace

void Upd7227::reset() {
  memory_.fill(0);
  selected_ = false;
  command_ = true;
  output_ = true;
  display_on_ = false;
  shift_ = 0;
  bits_ = 0;
  pointer_ = 0;
  mode_ = kWriteMode;
}

void Upd7227::set_selected(bool selected) {
  if (selected != selected_) {
    bits_ = 0;
  }
  selected_ = selected;
  if (!selected) {
    output_ = true;
  }
}

void Upd7227::set_command(bool command) {
  command_ = command;
  if (command) {
    output_ = true;
  }
}

void Upd7227::clock(bool data) {
  if (!selected_) {
    return;
  }
  if (!command_ && mode_ == kReadMode) {
    output_ = ((at_pointer() >> (kBits - 1 - bits_)) & 1) != 0;
  }
  shift_ = static_cast<std::uint8_t>((shift_ >> 1) | (data ? 0x80 : 0));
  ++bits_;
  if (bits_ == kBits) {
    bits_ = 0;
    receive(shift_);
  }
}

void Upd7227::receive(std::uint8_t value) {
  if (command_) {
    execute(value);
    return;
  }
  switch (mode_) {
  case kWriteMode: store(value); break;
  case kOrMode: store(static_cast<std::uint8_t>(at_pointer() | value)); break;
  case kAndMode: store(static_cast<std::uint8_t>(at_pointer() & value)); break;
  case kComplementMode: store(static_cast<std::uint8_t>(at_pointer() ^ value)); break;
  default: break;
  }
  pointer_ = (pointer_ + 1) & kPointerMask;
}

void Upd7227::execute(std::uint8_t command) {
  if ((command & kLoadPointer) != 0) {
    pointer_ = command & kPointerMask;
    return;
  }
  const auto bit = static_cast<std::uint8_t>(1 << (command & 7));
  if ((command & kBitCommand) == kSetBit) {
    store(static_cast<std::uint8_t>(at_pointer() | bit));
    return;
  }
  if ((command & kBitCommand) == kResetBit) {
    store(static_cast<std::uint8_t>(at_pointer() & ~bit));
    return;
  }
  switch (command) {
  case kDisplayOn: display_on_ = true; break;
  case kDisplayOff: display_on_ = false; break;
  case kReadMode:
  case kWriteMode:
  case kOrMode:
  case kAndMode:
  case kComplementMode: mode_ = command; break;
  default: break; // the multiplexing and the frame's rate, which are the panel's
  }
}

void Upd7227::store(std::uint8_t value) {
  if ((pointer_ & (kBankSize - 1)) < kColumns) {
    at_pointer() = value;
  }
}

bool Upd7227::lit(int column, int row) const {
  constexpr int kRowsInByte = 8;
  const int address = (row / kRowsInByte) * kBankSize + column;
  return display_on_ && ((memory_[static_cast<std::size_t>(address)] >> (row % kRowsInByte)) & 1) != 0;
}

void Upd7227::sync_state(emu::StateArchive& archive) {
  archive.section("upd7227", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync("selected", selected_);
    archive.sync("command", command_);
    archive.sync("output", output_);
    archive.sync("display_on", display_on_);
    archive.sync("shift", shift_);
    archive.sync("bits", bits_);
    archive.sync("pointer", pointer_);
    archive.sync("mode", mode_);
  });
}

} // namespace vitrine::devices
