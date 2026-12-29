// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont
// Derived from: MAME @ db241df3f0 src/mame/apple/macrtc.cpp, BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <string_view>

namespace vitrine::devices {

// Apple's clock and parameter RAM chip: the 343-0040 of the first Macintoshes (20 bytes of parameter RAM) and the
// 343-0042 that followed it (256). It counts the seconds since midnight on 1 January 1904, and talks over three wires:
// an enable, a clock and a data line that goes both ways. See README.md.
//
// It never reads the host's clock: it starts from a date it is given and counts the seconds it is told of.
class MacRtc {
public:
  enum class Model : std::uint8_t { k3430040, k3430042 };

  explicit MacRtc(Model model) : model_(model) {}

  // "YYYY-MM-DD HH:MM:SS", from 1904 to 2039; false (and unchanged) if it is not such a date.
  bool start(std::string_view date_time);
  [[nodiscard]] static bool valid_date(std::string_view date_time);
  void set_seconds(std::uint32_t seconds) { seconds_ = seconds; }
  [[nodiscard]] std::uint32_t seconds() const { return seconds_; }
  void tick_second() { ++seconds_; }

  // The lines, as the computer drives them: /CE, CK and (as an output) DATA.
  void set_lines(bool enable_high, bool clock_high, bool data_high);
  // What the chip puts on DATA while it answers.
  [[nodiscard]] bool data_out() const { return data_out_; }
  [[nodiscard]] bool sending() const { return sending_; }

  // The battery-backed parameter RAM: 20 or 256 bytes.
  [[nodiscard]] std::span<std::uint8_t> parameter_ram();
  [[nodiscard]] std::span<const std::uint8_t> parameter_ram() const;

  void sync_state(emu::StateArchive& archive);

private:
  enum class Phase : std::uint8_t { kCommand, kData, kExtendedAddress, kExtendedData };

  static constexpr std::size_t kSmallBytes = 20;
  static constexpr std::size_t kLargeBytes = 256;

  void end_transfer();
  void shift(bool data);
  void byte_received(std::uint8_t value);
  void send(std::uint8_t value);
  void expect(Phase phase);
  [[nodiscard]] int parameter_address(int reg) const;
  [[nodiscard]] std::uint8_t read_register(int reg) const;
  void write_register(int reg, std::uint8_t value);

  Model model_;
  std::uint32_t seconds_ = 0;
  std::array<std::uint8_t, kLargeBytes> ram_{};
  bool enable_high_ = true;
  bool clock_high_ = false;
  bool write_protected_ = false;
  bool sending_ = false;
  bool data_out_ = false;
  Phase phase_ = Phase::kCommand;
  std::uint8_t command_ = 0;
  std::uint8_t extended_address_ = 0;
  std::uint8_t shifter_ = 0;
  std::uint8_t bits_ = 0;
};

} // namespace vitrine::devices
