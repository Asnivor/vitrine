// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0 src/devices/sound/pcd3311.cpp (which tone each code gives, and the frequencies)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Philips's PCD3311, a tone generator for telephones: the dialling tones, in pairs or alone, a modem's, and two octaves
// of music. A byte chooses what sounds until the next one. Each of its two generators makes a sine wave of steps.
class Pcd3311 {
public:
  static constexpr int kPeak = 127; // of one tone

  // `clock_hz`: how often tick() is called.
  explicit Pcd3311(std::uint32_t clock_hz) : clock_hz_(clock_hz) {}

  void reset() { write(0); }

  void write(std::uint8_t code) {
    const auto [first, second] = tones(code);
    phases_ = {};
    steps_ = {step(first), step(second)};
  }

  void tick() {
    phases_[0] += steps_[0];
    phases_[1] += steps_[1];
  }
  [[nodiscard]] bool sounding() const { return steps_[0] != 0; }
  // From -2 to 2 times the peak.
  [[nodiscard]] int level() const { return wave(0) + wave(1); }

  void sync_state(emu::StateArchive& archive) {
    archive.section("pcd3311", 1, [&] {
      archive.sync_array("phases", std::span(phases_));
      archive.sync_array("steps", std::span(steps_));
    });
  }

private:
  // In hundredths of a hertz.
  struct Tones {
    std::uint32_t first = 0;
    std::uint32_t second = 0;
  };

  [[nodiscard]] static Tones tones(std::uint8_t code) {
    static constexpr std::array<std::uint32_t, 4> kRows = {69790, 77046, 85045, 94323};
    static constexpr std::array<std::uint32_t, 4> kColumns = {120645, 134166, 148221, 163824};
    static constexpr std::array<std::uint32_t, 16> kSingle = {
        0,        0,        0,        0,        187510,      197000,      235810,      247040,
        kRows[0], kRows[1], kRows[2], kRows[3], kColumns[0], kColumns[1], kColumns[2], kColumns[3]};
    static constexpr std::array<std::uint32_t, 16> kModem = {
        0, 0, 0, 0, 129694, 210314, 119717, 219201, 97882, 117903, 107333, 126530, 165566, 185277, 202120, 222332};
    static constexpr std::array<std::uint32_t, 16> kMusic = {62250,  65950,  69790,  74110,  78210,  83230,
                                                             87930,  93190,  98500,  104450, 111170, 124510,
                                                             131890, 140210, 157200, 176850};
    // The telephone's keys 0 to 9, A to D, * and #: a row and a column.
    static constexpr std::array<std::uint8_t, 16> kKeys = {0x31, 0x00, 0x01, 0x02, 0x10, 0x11, 0x12, 0x20,
                                                           0x21, 0x22, 0x03, 0x13, 0x23, 0x33, 0x30, 0x32};
    const std::size_t which = code & 0x0F;
    switch ((code >> 4) & 3) {
    case 0:
      return {kSingle[which], 0};
    case 1:
      return {kRows[kKeys[which] >> 4], kColumns[kKeys[which] & 3]};
    case 2:
      return {kModem[which], 0};
    default:
      return {kMusic[which], 0};
    }
  }

  [[nodiscard]] std::uint32_t step(std::uint32_t hundredths) const {
    return static_cast<std::uint32_t>((static_cast<std::uint64_t>(hundredths) << 32) /
                                      (std::uint64_t{100} * clock_hz_));
  }

  [[nodiscard]] int wave(std::size_t tone) const {
    if (steps_[tone] == 0) {
      return 0;
    }
    // A quarter of the sine in eight steps.
    static constexpr std::array<std::int8_t, 8> kQuarter = {12, 37, 60, 81, 98, 112, 122, kPeak};
    const std::uint32_t at = phases_[tone] >> 27;
    const std::uint32_t in_quarter = (at & 8) != 0 ? 7 - (at & 7) : at & 7;
    const int value = kQuarter[in_quarter];
    return (at & 16) != 0 ? -value : value;
  }

  std::uint32_t clock_hz_;
  std::array<std::uint32_t, 2> phases_{};
  std::array<std::uint32_t, 2> steps_{};
};

} // namespace vitrine::devices
