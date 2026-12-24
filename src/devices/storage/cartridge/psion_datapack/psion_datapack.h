// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::devices {

// A Datapak for the Psion Organiser: an EPROM or battery-backed RAM behind counters. The machine has eight data lines
// and six control lines to it, and no address: it clocks the pack to the byte it wants. Written from Psion's
// technical reference manual, chapters 3 and 9.
class PsionDatapack {
public:
  // The control lines, as on the machine's port 6. All but the first two are active low.
  static constexpr std::uint8_t kClock = 0x01;
  static constexpr std::uint8_t kReset = 0x02;
  static constexpr std::uint8_t kProgram = 0x04;
  static constexpr std::uint8_t kOutput = 0x08;
  static constexpr std::uint8_t kSelect = 0x10;
  static constexpr std::uint8_t kPower = 0x80;

  // Reads an .opk file, or an Organiser I's .op1 file, whose packs are always counted through in one line. Throws
  // std::runtime_error for anything else.
  [[nodiscard]] static PsionDatapack from_file(std::span<const std::uint8_t> file, std::string_view name);
  // An unused one: "eprom16", "eprom32", "eprom128" or "ram32", as a setting has it.
  [[nodiscard]] static PsionDatapack from_setting(std::string_view kind);
  // The pack as an .opk file.
  [[nodiscard]] std::vector<std::uint8_t> to_file() const;

  // The lines as they now are. The data lines count only while the machine drives them.
  void set_control(std::uint8_t lines);
  void set_data(std::uint8_t value, bool driven);
  // Whether 21 volts are on the programming line.
  void set_programming(bool on);
  // What the pack puts on the data lines: 0, which is how they rest, unless it is selected and told to.
  [[nodiscard]] std::uint8_t output() const;

  [[nodiscard]] std::span<const std::uint8_t> data() const { return data_; }
  [[nodiscard]] bool changed() const { return changed_; }

  void sync_state(emu::StateArchive& archive);

private:
  PsionDatapack(std::vector<std::uint8_t> data, bool ram, bool paged);

  [[nodiscard]] bool segmented() const;
  [[nodiscard]] std::size_t address() const;
  [[nodiscard]] bool line(std::uint8_t mask) const { return (control_ & mask) != 0; }
  void update();
  void store(std::uint8_t value);

  std::vector<std::uint8_t> data_;
  bool ram_ = false;
  bool paged_ = false;
  std::uint32_t counter_ = 0;
  std::uint32_t page_ = 0;
  std::uint32_t segment_ = 0;
  std::uint8_t control_ = 0xFF;
  std::uint8_t bus_ = 0;
  bool driven_ = false;
  bool programming_ = false;
  bool changed_ = false; // since it was made or read
};

} // namespace vitrine::devices
