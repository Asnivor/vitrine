// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) R. Belmont
// Derived from: MAME @ db241df3f0 src/mame/apple/macrtc.cpp, macrtc.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Apple's 343-0042 clock chip: a count of seconds since the start of 1904 and 256 bytes of battery-backed RAM, reached
// over a three-wire serial bus in transfers of one byte. A transaction runs while the chip is enabled: a command byte,
// for the extended RAM a second address byte, then the data byte in either direction.
class AppleRtc {
public:
  static constexpr std::size_t kRamSize = 256;

  // The enable line. Each edge ends the transaction in progress.
  void set_enabled(bool enabled);
  // Eight clocks with the data line driven by the host.
  void write_byte(std::uint8_t value);
  // Eight clocks with the chip driving the data line.
  std::uint8_t read_byte();
  // One second passes.
  void tick() { ++seconds_; }

  [[nodiscard]] std::uint32_t seconds() const { return seconds_; }
  void set_seconds(std::uint32_t seconds) { seconds_ = seconds; }
  [[nodiscard]] std::span<const std::uint8_t> ram() const { return ram_; }
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }

  void sync_state(emu::StateArchive& archive);

private:
  enum class Expect : std::uint8_t { Command, ExtendedAddress, RegisterData, ExtendedData };

  void command(std::uint8_t value);
  void write_register(std::uint8_t value);
  [[nodiscard]] std::uint8_t read_register() const;

  std::array<std::uint8_t, kRamSize> ram_{};
  std::uint32_t seconds_ = 0;
  Expect expect_ = Expect::Command;
  std::uint8_t command_ = 0;
  std::uint8_t address_ = 0; // in the extended RAM
  std::uint8_t output_ = 0;
  bool enabled_ = false;
  bool write_protected_ = false;
};

} // namespace vitrine::devices
