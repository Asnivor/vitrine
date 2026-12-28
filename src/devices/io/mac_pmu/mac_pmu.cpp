// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont
// Derived from: MAME @ db241df3f0 src/mame/apple/macprtb.cpp (the wiring of the power manager), BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/io/mac_pmu/mac_pmu.h"

#include <algorithm>
#include <utility>

namespace vitrine::devices {

MacPmu::MacPmu(std::uint64_t clock, std::vector<std::uint8_t> rom) : clock_(clock), rom_(std::move(rom)), mcu_(*this) {
  mcu_.set_rom(rom_);
  mcu_.set_pull_ups(kData, 0xff);
  mcu_.set_pull_ups(kBus, 0x0f);
}

void MacPmu::power_on(std::uint64_t now) {
  cycles_ = now * kCycleRate / clock_;
  host_low_ = false;
  line_low_ = false;
  for (auto* device : devices_) {
    device->power_on(microseconds());
  }
  adb_event_ = AdbGsDevice::kNever;
  power_ = kSystemPowerBit;
  status_ = kStopBit;
  stopped_ = false;
  control_ = 0;
  mcu_.reset();
}

void MacPmu::run_to(std::uint64_t now) {
  const std::uint64_t end = now * kCycleRate / clock_;
  while (!stopped_ && cycles_ < end) {
    mcu_.execute();
  }
  if (stopped_ && cycles_ < end) {
    cycles_ = end;
    serve_devices();
  }
}

void MacPmu::tick() {
  mcu_.request_int1();
  stopped_ = false;
}

void MacPmu::set_key(std::uint8_t code, bool down) {
  keyboard_.set_key(code, down);
  std::uint8_t& group = keys_[(code >> 3) & 15];
  const int bit = 1 << (code & 7);
  group = static_cast<std::uint8_t>(down ? group | bit : group & ~bit);
}

std::uint32_t MacPmu::seconds() const {
  std::uint32_t seconds = 0;
  for (std::size_t i = 0; i < 4; ++i) {
    seconds = (seconds << 8) | mcu_.ram()[kSecondsPlace + i];
  }
  return seconds;
}

// ---- the Desktop Bus ----

void MacPmu::update_line() {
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

void MacPmu::mcu_cycle() {
  ++cycles_;
  serve_devices();
}

void MacPmu::serve_devices() {
  if (adb_event_ != AdbGsDevice::kNever && microseconds() >= adb_event_) {
    for (auto* device : devices_) {
      device->run_to(microseconds());
    }
    update_line();
  }
}

std::uint8_t MacPmu::mcu_port_in(int port) {
  switch (port) {
  case kStatus: {
    const bool any_key = std::ranges::any_of(keys_, [](std::uint8_t group) { return group != 0; });
    return static_cast<std::uint8_t>(kChargerBit | (any_key ? kAnyKeyBit : 0));
  }
  case kData:
    return via_data_;
  case kControl:
    return static_cast<std::uint8_t>(request_ ? kRequestBit : 0);
  case kBus:
    return static_cast<std::uint8_t>(line_low_ ? 0 : kBusInBit);
  default:
    return 0;
  }
}

void MacPmu::mcu_port_out(int port, std::uint8_t pins, std::uint8_t direction) {
  switch (port) {
  case kPower:
    // (the first time, and after the program has cleared its memory)
    if ((direction & ~pins & kSystemPowerBit) != 0 && set_clock_) {
      set_clock_ = false;
      for (std::size_t i = 0; i < 4; ++i) {
        mcu_.ram()[kSecondsPlace + i] = static_cast<std::uint8_t>(start_seconds_ >> (24 - 8 * i));
      }
    }
    power_ = pins;
    break;
  case kStatus:
    // The program pulses this line in its loop for sleep, which counts a tick at every pass without waiting for one:
    // so the pulse must stop its clock until the next.
    if ((direction & pins & ~status_ & kStopBit) != 0) {
      stopped_ = true;
    }
    status_ = pins;
    break;
  case kData:
    data_ = pins;
    break;
  case kControl:
    control_ = pins;
    break;
  case kBus: {
    bus_ = pins;
    const bool low = (pins & kBusOutBit) != 0; // through an inverting driver
    if (low != host_low_) {
      host_low_ = low;
      update_line();
    }
    break;
  }
  default:
    break;
  }
}

void MacPmu::sync_state(emu::StateArchive& archive) {
  archive.section("MacPmu", 1, [&] {
    mcu_.sync_state(archive);
    keyboard_.sync_state(archive);
    mouse_.sync_state(archive);
    archive.sync("Cycles", cycles_);
    archive.sync("AdbEvent", adb_event_);
    archive.sync_array("Keys", std::span(keys_));
    archive.sync("HostLow", host_low_);
    archive.sync("LineLow", line_low_);
    archive.sync("ViaData", via_data_);
    archive.sync("Request", request_);
    archive.sync("Power", power_);
    archive.sync("Data", data_);
    archive.sync("Control", control_);
    archive.sync("Bus", bus_);
    archive.sync("Status", status_);
    archive.sync("Stopped", stopped_);
    archive.sync("SetClock", set_clock_);
    archive.sync("StartSeconds", start_seconds_);
  });
}

} // namespace vitrine::devices
