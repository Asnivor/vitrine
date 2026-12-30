// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) R. Belmont
// Derived from: MAME @ 0e74339f6b src/mame/apple/awacs_macrisc.cpp (the registers and the volume)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::devices {

// The sound converter of Apple's Power Macintoshes ("AWACS") with the three registers that their input and output chip
// has for it: 16-bit stereo at eight rates, from a DMA channel (README.md). Nothing is connected to its inputs.
class Awacs {
public:
  static constexpr std::uint32_t kClock = 22'579'200; // half the 45.1584 MHz crystal

  void reset() { *this = {}; }

  [[nodiscard]] std::uint32_t read(std::uint32_t offset) const {
    switch (offset) {
    case kControl:
      return control_;
    case kStatus:
      return kReady | kMaker | kRevision;
    default:
      return 0;
    }
  }
  void write(std::uint32_t offset, std::uint32_t value) {
    if (offset == kControl) {
      control_ = value;
    } else if (offset == kCodec) {
      registers_[(value >> 12) & 7] = static_cast<std::uint16_t>(value & 0xfff);
    }
  }

  // How many of kClock a sample takes.
  [[nodiscard]] int divider() const {
    constexpr std::array<int, 8> kDividers{512, 768, 1024, 1280, 1536, 2048, 2560, 3072};
    return kDividers[(control_ >> 8) & 7];
  }
  // A pair of samples as they come out, from the four bytes at their address (left first, high bytes first).
  [[nodiscard]] std::array<int, 2> play(std::uint32_t bytes) const {
    if ((registers_[1] & kMute) != 0) {
      return {0, 0};
    }
    constexpr int kFull = 15;
    const auto word = [bytes](int shift) {
      const auto pair = static_cast<std::uint16_t>(bytes >> shift);
      return static_cast<int>(static_cast<std::int16_t>(static_cast<std::uint16_t>(pair << 8 | pair >> 8)));
    };
    const int left = kFull - ((registers_[2] >> 6) & kFull);
    const int right = kFull - (registers_[2] & kFull);
    return {word(0) * left / kFull, word(16) * right / kFull};
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("AWACS", 1, [&] {
      archive.sync("Control", control_);
      archive.sync_array("Registers", std::span(registers_));
    });
  }

private:
  static constexpr std::uint32_t kControl = 0x00;
  static constexpr std::uint32_t kCodec = 0x10;
  static constexpr std::uint32_t kStatus = 0x20;
  static constexpr std::uint32_t kReady = 0x0040'0000;
  static constexpr std::uint32_t kMaker = 0x0100;    // Crystal
  static constexpr std::uint32_t kRevision = 0x2000; // 2
  static constexpr std::uint16_t kMute = 0x100;

  std::uint32_t control_ = 0;
  std::array<std::uint16_t, 8> registers_{0, kMute};
};

} // namespace vitrine::devices
