// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 1995-2026 Bradford W. Mott, Stephen Anthony and the Stella Team (GPL-2.0-or-later)
// Derived from: Stella @ c0541eba79 src/emucore/tia/{Audio,AudioChannel}.{cxx,hxx}
// Modifications: Copyright (C) 2026 Vitrine contributors: the level given as it changes, not averaged into samples.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace vitrine::devices::tia {

// One of the two voices: a five-bit divider, then a five-bit noise counter and a four-bit pulse counter whose
// feedback AUDC picks, and a volume. Two phases clock it, each twice a line.
class Voice {
public:
  void reset() { *this = Voice{}; }

  void set_control(std::uint8_t value) { control_ = value & 0x0F; }
  void set_divider(std::uint8_t value) { divider_ = value & 0x1F; }
  void set_volume(std::uint8_t value) { volume_ = value & 0x0F; }
  [[nodiscard]] int level() const { return (pulse_ & 1) != 0 ? volume_ : 0; }

  void phase0() {
    if (clocked_) {
      noise_low_ = (noise_ & 1) != 0;
      const int select = control_ & 3;
      hold_ = select == 2 ? (noise_ & 0x1E) != 0x02 : select == 3 && !noise_low_;
      if (select == 0) {
        noise_in_ = ((pulse_ ^ noise_) & 1) != 0 || (noise_ == 0 && pulse_ == kPulseLast) || (control_ & 0x0C) == 0;
      } else {
        noise_in_ = (((noise_ >> 2) ^ noise_) & 1) != 0 || noise_ == 0;
      }
    }
    clocked_ = count_ == divider_;
    count_ = clocked_ || count_ == 0x1F ? std::uint8_t{0} : static_cast<std::uint8_t>(count_ + 1);
  }

  void phase1() {
    if (!clocked_) {
      return;
    }
    bool pulse_in = false;
    switch (control_ >> 2) {
    case 0:
      pulse_in = (((pulse_ >> 1) ^ pulse_) & 1) != 0 && pulse_ != kPulseLast && (control_ & 3) != 0;
      break;
    case 1:
      pulse_in = (pulse_ & 0x08) == 0;
      break;
    case 2:
      pulse_in = !noise_low_;
      break;
    default:
      pulse_in = (pulse_ & 0x02) == 0 && (pulse_ & 0x0E) != 0;
      break;
    }
    noise_ = static_cast<std::uint8_t>((noise_ >> 1) | (noise_in_ ? 0x10 : 0));
    if (!hold_) {
      pulse_ = static_cast<std::uint8_t>((~(pulse_ >> 1) & 0x07) | (pulse_in ? 0x08 : 0));
    }
  }

  void sync_state(emu::StateArchive& archive, std::string_view name) {
    archive.section(name, 1, [&] {
      archive.sync("control", control_);
      archive.sync("divider", divider_);
      archive.sync("volume", volume_);
      archive.sync("count", count_);
      archive.sync("pulse", pulse_);
      archive.sync("noise", noise_);
      archive.sync("clocked", clocked_);
      archive.sync("noise_in", noise_in_);
      archive.sync("noise_low", noise_low_);
      archive.sync("hold", hold_);
    });
    volume_ &= 0x0F;
  }

private:
  static constexpr std::uint8_t kPulseLast = 0x0A;

  std::uint8_t control_ = 0;
  std::uint8_t divider_ = 0;
  std::uint8_t volume_ = 0;
  std::uint8_t count_ = 0;
  std::uint8_t pulse_ = 0;
  std::uint8_t noise_ = 0;
  bool clocked_ = false;
  bool noise_in_ = false;
  bool noise_low_ = false;
  bool hold_ = false;
};

// Both voices leave the console by one resistor, which bends their sum: 0 to 32767 for 0 to 30.
constexpr int kLoudestSum = 30;
constexpr std::array<std::int32_t, kLoudestSum + 1> make_levels() {
  std::array<std::int32_t, kLoudestSum + 1> levels{};
  for (std::int32_t sum = 0; sum <= kLoudestSum; ++sum) {
    levels[static_cast<std::size_t>(sum)] = 32767 * 2 * sum / (kLoudestSum + sum);
  }
  return levels;
}
inline constexpr auto kLevels = make_levels();

} // namespace vitrine::devices::tia
