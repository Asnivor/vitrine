// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont
// Derived from: MAME @ db241df3f0 src/mame/apple/egret.cpp, BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/io/egret/egret.h"

#include <algorithm>
#include <utility>

namespace vitrine::devices {

Egret::Egret(std::uint64_t clock, std::vector<std::uint8_t> rom, Dfac& dfac)
    : clock_(clock), dfac_(dfac), mcu_(*this, std::move(rom)) {}

void Egret::power_on(std::uint64_t now) {
  kept_seconds_ = seconds();
  kept_parameters_ = parameter_ram();
  loaded_ = false;
  holds_reset_ = true;
  reset_high_ = false;
  host_low_ = false;
  line_low_ = false;
  cycles_ = now * kCycleRate / clock_;
  next_second_ = cycles_ + kCycleRate;
  for (auto* device : devices_) {
    device->power_on(microseconds());
  }
  adb_event_ = AdbGsDevice::kNever;
  mcu_.power_on();
}

void Egret::run_to(std::uint64_t now) {
  const std::uint64_t end = now * kCycleRate / clock_;
  while (cycles_ < end) {
    mcu_.step();
  }
}

// ---- the battery's ----

void Egret::set_seconds(std::uint32_t seconds) {
  kept_seconds_ = seconds;
  if (loaded_) {
    for (std::size_t i = 0; i < 4; ++i) {
      mcu_.ram()[kSecondsPlace + i] = static_cast<std::uint8_t>(seconds >> (24 - 8 * i));
    }
  }
}
std::uint32_t Egret::seconds() const {
  if (!loaded_) {
    return kept_seconds_;
  }
  std::uint32_t seconds = 0;
  for (std::size_t i = 0; i < 4; ++i) {
    seconds = (seconds << 8) | mcu_.ram()[kSecondsPlace + i];
  }
  return seconds;
}
std::array<std::uint8_t, Egret::kParameterBytes> Egret::parameter_ram() const {
  if (!loaded_) {
    return kept_parameters_;
  }
  std::array<std::uint8_t, kParameterBytes> bytes{};
  std::ranges::copy(mcu_.ram().subspan(kParameterPlace, kParameterBytes), bytes.begin());
  return bytes;
}
void Egret::set_parameter_ram(std::span<const std::uint8_t> bytes) {
  kept_parameters_.fill(0);
  std::ranges::copy(bytes.first(std::min(bytes.size(), kParameterBytes)), kept_parameters_.begin());
  if (loaded_) {
    std::ranges::copy(kept_parameters_, mcu_.ram().subspan(kParameterPlace, kParameterBytes).begin());
  }
}
void Egret::release() {
  if (!loaded_) {
    loaded_ = true;
    const auto parameters = kept_parameters_;
    set_parameter_ram(parameters);
    set_seconds(kept_seconds_);
  }
}

// ---- the Desktop Bus ----

void Egret::update_line() {
  // A device that sees an edge may let go of the line itself, so this repeats until it settles.
  for (;;) {
    const bool low =
        host_low_ || std::ranges::any_of(devices_, [](const auto* device) { return device->drives_low(); });
    if (low == line_low_) {
      break;
    }
    line_low_ = low;
    for (auto* device : devices_) {
      device->line_changed(!low, microseconds());
    }
  }
  adb_event_ = std::min(keyboard_.next_event(), mouse_.next_event());
}

// ---- the microcontroller's side ----

void Egret::mcu_cycles(int count) {
  cycles_ += static_cast<std::uint64_t>(count);
  if (cycles_ >= next_second_) {
    next_second_ += kCycleRate;
    mcu_.tick_second();
  }
  if (adb_event_ != AdbGsDevice::kNever && microseconds() >= adb_event_) {
    for (auto* device : devices_) {
      device->run_to(microseconds());
    }
    update_line();
  }
}

std::uint8_t Egret::mcu_port_in(int port) {
  switch (port) {
  case 0: return line_low_ ? std::uint8_t{0} : static_cast<std::uint8_t>(kAdbInBit);
  case 1:
    return static_cast<std::uint8_t>(kPowerGoodBit | kDfacDataBit | (via_full_ ? kViaFullBit : 0) |
                                     (system_session_ ? kSystemSessionBit : 0) | (via_data_ ? kViaDataBit : 0));
  default: return 0;
  }
}

void Egret::mcu_port_out(int port, std::uint8_t /*value*/, std::uint8_t /*direction*/) {
  if (port == 0) {
    const bool low = output(0, kAdbOutBit, false); // through an inverting driver
    if (low != host_low_) {
      host_low_ = low;
      update_line();
    }
  }
  if (port != 2) {
    dfac_.set_lines(output(1, kDfacClockBit, false), output(1, kDfacDataBit, true), output(0, kDfacLatchBit, false));
    return;
  }
  const bool high = output(2, kResetBit, false);
  if (high != reset_high_) {
    reset_high_ = high;
    holds_reset_ = high;
    if (!high) {
      release();
    }
  }
}

void Egret::sync_state(emu::StateArchive& archive) {
  archive.section("Egret", 1, [&] {
    mcu_.sync_state(archive);
    keyboard_.sync_state(archive);
    mouse_.sync_state(archive);
    archive.sync("Cycles", cycles_);
    archive.sync("NextSecond", next_second_);
    archive.sync("AdbEvent", adb_event_);
    archive.sync("HostLow", host_low_);
    archive.sync("LineLow", line_low_);
    archive.sync("ViaFull", via_full_);
    archive.sync("SystemSession", system_session_);
    archive.sync("ViaData", via_data_);
    archive.sync("HoldsReset", holds_reset_);
    archive.sync("ResetHigh", reset_high_);
    archive.sync("Loaded", loaded_);
    archive.sync("KeptSeconds", kept_seconds_);
    archive.sync_array("KeptParameters", std::span(kept_parameters_));
  });
}

} // namespace vitrine::devices
