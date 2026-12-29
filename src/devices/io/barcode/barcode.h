// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace vitrine::devices {

// The barcode of a card or a package: EAN-13, UPC-A (which is one with a nought before it) or EAN-8.
class Barcode {
public:
  // 8, 12 or 13 digits as they are printed under the bars, or 7 and 12 without the last one, which is a check sum. A
  // wrong last digit is put right. nullopt for any other number of them.
  [[nodiscard]] static std::optional<Barcode> from_digits(std::string_view digits);

  [[nodiscard]] std::string_view digits() const { return {digits_.data(), count_}; }

  // The bars and gaps, each as wide as the narrowest one, from the first bar to the last.
  [[nodiscard]] int width() const;
  [[nodiscard]] bool dark(int place) const;

  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] unsigned digit(std::size_t index) const { return static_cast<unsigned>(digits_[index] - '0'); }

  std::array<char, 13> digits_{};
  std::uint8_t count_ = 0; // 8 or 13
};

// What Epoch's Barcode Battler II sends down its lead for a card: twenty letters at 1200 baud, with one start and one
// stop bit.
class BarcodeBattlerLine {
public:
  static constexpr std::size_t kLetters = 20;
  static constexpr int kBaud = 1200;

  void send(const Barcode& code, std::int64_t now);
  // Whether the line is at the level of a start bit. `bit_time` is the length of a bit in the units of `now`.
  [[nodiscard]] bool active(std::int64_t now, std::int64_t bit_time) const;
  [[nodiscard]] std::string_view letters() const { return {letters_.data(), sends_ ? kLetters : 0}; }

  void sync_state(emu::StateArchive& archive);

private:
  std::array<char, kLetters> letters_{};
  std::int64_t start_ = 0;
  bool sends_ = false;
};

} // namespace vitrine::devices
