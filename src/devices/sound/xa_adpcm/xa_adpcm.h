// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/philips/cdicdic.cpp (the decoder), Copyright (c) Ryan Holtz, Vincent Halver

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// The sound in the sectors of a CD-i or a CD-ROM XA disc: 18 groups of 128 bytes, each with 28 samples for every one
// of its units, of 4 or 8 bits, in mono or stereo, at 37.8 or 18.9 kHz (Green Book, chapter IV). See README.md.
class XaAdpcm {
public:
  static constexpr std::size_t kSectorBytes = 18 * 128;
  static constexpr int kRate = 37'800;

  using Sample = std::array<std::int16_t, 2>;

  // How a sector is coded: the fourth byte of its subheader.
  struct Coding {
    explicit Coding(std::uint8_t value) : value_(value) {}
    [[nodiscard]] bool stereo() const { return (value_ & 0x03) == 1; }
    [[nodiscard]] bool half_rate() const { return (value_ & 0x0C) == 4; }
    [[nodiscard]] bool eight_bits() const { return (value_ & 0x30) == 0x10; }
    [[nodiscard]] bool emphasis() const { return (value_ & 0x40) != 0; }
    [[nodiscard]] bool is_known() const { return (value_ & 0x2A) == 0; }
    // For how many of the disc's sectors, 75 in a second, it plays.
    [[nodiscard]] int sectors() const {
      return 2 << (eight_bits() ? 0 : 1) << (half_rate() ? 1 : 0) << (stereo() ? 0 : 1);
    }

  private:
    std::uint8_t value_;
  };

  void reset() {
    last_ = {};
    emphasis_ = {};
  }

  // Appends a sector's samples to `out`, always at 37.8 kHz.
  void decode(Coding coding, std::span<const std::uint8_t, kSectorBytes> data, std::vector<Sample>& out);

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kUnitSamples = 28;

  void decode_unit(std::size_t side, std::uint8_t parameter, std::array<std::int16_t, kUnitSamples>& samples);
  void take_emphasis_away(std::size_t side, bool half_rate, std::span<std::int16_t> samples);

  struct Emphasis {
    std::int32_t in = 0;
    std::int32_t out = 0; // in 256ths
  };

  std::array<std::array<std::int16_t, 2>, 2> last_{}; // of each side, the newest first
  std::array<Emphasis, 2> emphasis_{};
  std::array<std::vector<std::int16_t>, 2> sides_; // while a sector is decoded
};

} // namespace vitrine::devices
