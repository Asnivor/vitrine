// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/rtc/mc146818/mc146818.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <bit>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::sprinter {

// The Dallas DS12887A: an MC146818's clock and its 50 bytes of RAM, with 64 bytes more, a crystal and a battery in one
// package. The BIOS keeps its settings in it.
class ClockRam final : public emu::SaveRam {
public:
  // BIOS 2.13's sum leaves the last of the settings out, and it puts back its own where the sum is another's. So its
  // settings are kept apart from the later versions'.
  explicit ClockRam(bool first_bios) : first_bios_(first_bios) { load_save_ram({}); }

  void set_address(std::uint8_t value) { address_ = value & 0x7F; }
  [[nodiscard]] std::uint8_t read() {
    if (address_ >= kUpper) {
      return upper_[address_ - kUpper];
    }
    clock_.set_address(address_);
    return clock_.read();
  }
  void write(std::uint8_t value) {
    if (address_ >= kUpper) {
      upper_[address_ - kUpper] = value;
      return;
    }
    clock_.set_address(address_);
    clock_.write(value);
  }
  void advance(int microseconds) { clock_.advance(microseconds); }

  // ---- emu::SaveRam ----
  [[nodiscard]] std::string save_ram_name() const override {
    return first_bios_ ? "Sprinter-2.13-cmos" : "Sprinter-cmos";
  }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override {
    const auto lower = clock_.ram();
    std::vector<std::uint8_t> out(lower.begin(), lower.end());
    out.insert(out.end(), upper_.begin(), upper_.end());
    return out;
  }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    if (data.size() != devices::Mc146818::kRamSize + upper_.size()) {
      data = {};
      clock_.set_ram(settings(first_bios_));
    } else {
      clock_.set_ram(data.first(devices::Mc146818::kRamSize));
    }
    for (std::size_t at = 0; at < upper_.size(); ++at) {
      upper_[at] = data.empty() ? std::uint8_t{0} : data[devices::Mc146818::kRamSize + at];
    }
  }

  // The same moment for every session.
  void set_start() { clock_.set_time(3, 6, 17, 3, 12, 0, 0); } // Tuesday 17 June 2003, BIOS 3.04's date

  void sync_state(emu::StateArchive& archive) {
    archive.section("clock_ram", 1, [&] {
      clock_.sync_state(archive);
      archive.sync("address", address_);
      archive.sync_array("upper", std::span(upper_));
    });
  }

private:
  static constexpr std::size_t kUpper = 0x40;

  // The settings of a machine that has been set up, in registers 0E to 3F: the BIOS's own defaults (from 2.17 on),
  // but with the first floppy drive for its second choice of a system disk, after the hard disk. The defaults say the
  // second drive.
  static constexpr std::array<std::uint8_t, devices::Mc146818::kRamSize> settings(bool first_bios) {
    std::array<std::uint8_t, devices::Mc146818::kRamSize> settings{0x68, 0x07};
    constexpr std::size_t kSystemDisks = 0x10 - 0x0E;
    const std::size_t checked = first_bios ? 17 : 18; // registers 0E to 1E or 1F
    settings[kSystemDisks] = 0x02;       // the first choice below, the second above: 0 and 1 floppies, 2 and 3 IDE
    settings[0x1B - 0x0E] = 0x07;
    settings[0x1D - 0x0E] = 0x02;
    settings[0x1F - 0x0E] = 0x77;
    std::uint8_t sum = 0xDE;
    for (std::size_t at = 0; at < checked; ++at) {
      sum = std::rotl(static_cast<std::uint8_t>(sum - settings[at]), 1);
      sum = static_cast<std::uint8_t>(sum - settings[at]);
    }
    settings.back() = sum;
    return settings;
  }

  const bool first_bios_;
  devices::Mc146818 clock_;
  std::uint8_t address_ = 0;
  std::array<std::uint8_t, 0x40> upper_{};
};

} // namespace vitrine::cores::sprinter
