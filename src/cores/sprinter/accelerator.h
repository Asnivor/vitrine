// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Andrei I. Holub
// Derived from: MAME @ db241df3f0 src/mame/sinclair/sprinter.cpp (the accelerator)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::cores::sprinter {

// The Sprinter's accelerator. It watches the instructions that the processor fetches: LD r,r with the same register on
// both sides, which does nothing on a Z80, says what the next accesses to memory do. One of them then stands for up to
// 256, a byte in each six clocks, through a buffer of 256 bytes.
//
//   LD B,B  off                         LD H,H  each write goes to two bytes
//   LD D,D  the next byte is the size   LD L,L  copy a line       LD A,A  copy a column of the picture
//                                       LD C,C  fill a line       LD E,E  fill a column
//
// AND, XOR or OR (HL) after a copy's opcode has what is read joined so with what is in the buffer.
//
// The machine tells it of each opcode, asks what() of each access, and does the accesses.
class Accelerator {
public:
  static constexpr std::uint8_t kColumn = 0x10;  // the picture's line goes on, not the address
  static constexpr std::uint8_t kDouble = 0x40;
  static constexpr std::uint8_t kSize = 0x08;
  static constexpr std::uint8_t kBlock = 0x04;
  static constexpr std::uint8_t kThroughBuffer = 0x02;

  void reset() {
    what_ = 0;
    prefixed_ = false;
    stepped_ = false;
  }

  void fetched(std::uint8_t opcode, bool enabled) {
    const bool prefix = opcode == 0xCB || opcode == 0xDD || opcode == 0xED || opcode == 0xFD;
    if (enabled && !prefix && !prefixed_) {
      if (opcode >= 0x40 && opcode < 0x80 && (opcode >> 3 & 7) == (opcode & 7)) {
        static constexpr std::array<std::uint8_t, 8> kWhat{0x00, 0x25, 0x09, 0x15, 0x41, 0x27, 0x00, 0x17};
        what_ = kWhat[opcode & 7];
        join_ = Join::kStore;
      } else if (opcode == 0xA6) {
        join_ = Join::kAnd;
      } else if (opcode == 0xAE) {
        join_ = Join::kXor;
      } else if (opcode == 0xB6) {
        join_ = Join::kOr;
      }
    }
    prefixed_ = prefix;
  }
  // The opcode just fetched came after a prefix, or is one.
  [[nodiscard]] bool prefixed() const { return prefixed_; }

  [[nodiscard]] std::uint8_t what() const { return what_; }
  void set_size(std::uint8_t size) { size_ = size; } // 0 is 256
  [[nodiscard]] std::uint8_t size() const { return size_; }

  // Reading the buffer in steps other than one, for sprites that are scaled: the address's upper bits and the step.
  void set_steps(std::uint16_t port, std::uint8_t value) {
    stepped_ = true;
    step_ = static_cast<std::uint16_t>((port & 0x300) | value);
    position_ = static_cast<std::uint16_t>((port >> 10) << 8);
  }

  [[nodiscard]] std::uint8_t load(std::uint8_t index) { return buffer_[place(index)]; }
  void store(std::uint8_t index, std::uint8_t value) {
    std::uint8_t& at = buffer_[place(index)];
    switch (join_) {
    case Join::kStore:
      at = value;
      break;
    case Join::kAnd:
      at &= value;
      break;
    case Join::kXor:
      at ^= value;
      break;
    case Join::kOr:
      at |= value;
      break;
    }
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("accelerator", 1, [&] {
      archive.sync("what", what_);
      archive.sync("join", join_);
      archive.sync("prefixed", prefixed_);
      archive.sync("size", size_);
      archive.sync("stepped", stepped_);
      archive.sync("step", step_);
      archive.sync("position", position_);
      archive.sync_array("buffer", std::span(buffer_));
    });
  }

private:
  enum class Join : std::uint8_t { kStore, kAnd, kXor, kOr };

  std::uint8_t place(std::uint8_t index) {
    if (!stepped_) {
      return index;
    }
    const auto at = static_cast<std::uint8_t>(position_ >> 8);
    position_ = static_cast<std::uint16_t>(position_ + step_);
    return at;
  }

  std::uint8_t what_ = 0;
  Join join_ = Join::kStore;
  bool prefixed_ = false;
  std::uint8_t size_ = 0;
  bool stepped_ = false;
  std::uint16_t step_ = 0;
  std::uint16_t position_ = 0; // eight bits of fraction
  std::array<std::uint8_t, 256> buffer_{};
};

} // namespace vitrine::cores::sprinter
