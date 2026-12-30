// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont
// Derived from: MAME @ 0e74339f6b src/mame/apple/cuda.cpp (what is on each pin), BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/io/cuda/cuda.h"

#include <algorithm>
#include <utility>

namespace vitrine::devices {

Cuda::Cuda(std::uint64_t clock, std::vector<std::uint8_t> rom, std::vector<AdbGsDevice*> devices)
    : clock_(clock), mcu_(*this, std::move(rom)), devices_(std::move(devices)) {
  mcu_.set_always_inputs(0, kPowerGoodBit);
}

void Cuda::power_on(std::uint64_t now) {
  kept_seconds_ = seconds();
  kept_parameters_ = parameter_ram();
  loaded_ = false;
  holds_reset_ = true;
  reset_high_ = false;
  host_low_ = false;
  line_low_ = false;
  i2c_clock_ = i2c_out_ = i2c_line_ = true;
  cycles_ = now * kCycleRate / clock_;
  next_second_ = cycles_ + kCycleRate;
  for (auto* device : devices_) {
    device->power_on(microseconds());
  }
  adb_event_ = AdbGsDevice::kNever;
  mcu_.power_on();
}

void Cuda::run_to(std::uint64_t now) {
  const std::uint64_t end = now * kCycleRate / clock_;
  while (cycles_ < end) {
    mcu_.step();
  }
}

// ---- the battery's ----

void Cuda::set_seconds(std::uint32_t seconds) {
  kept_seconds_ = seconds;
  if (loaded_) {
    for (std::size_t i = 0; i < 4; ++i) {
      mcu_.ram()[kSecondsPlace + i] = static_cast<std::uint8_t>(seconds >> (24 - 8 * i));
    }
  }
}
std::uint32_t Cuda::seconds() const {
  if (!loaded_) {
    return kept_seconds_;
  }
  std::uint32_t seconds = 0;
  for (std::size_t i = 0; i < 4; ++i) {
    seconds = (seconds << 8) | mcu_.ram()[kSecondsPlace + i];
  }
  return seconds;
}
std::array<std::uint8_t, Cuda::kParameterBytes> Cuda::parameter_ram() const {
  if (!loaded_) {
    return kept_parameters_;
  }
  std::array<std::uint8_t, kParameterBytes> bytes{};
  std::ranges::copy(mcu_.ram().subspan(kParameterPlace, kParameterBytes), bytes.begin());
  return bytes;
}
void Cuda::set_parameter_ram(std::span<const std::uint8_t> bytes) {
  kept_parameters_.fill(0);
  std::ranges::copy(bytes.first(std::min(bytes.size(), kParameterBytes)), kept_parameters_.begin());
  if (loaded_) {
    std::ranges::copy(kept_parameters_, mcu_.ram().subspan(kParameterPlace, kParameterBytes).begin());
  }
}
void Cuda::release() {
  if (!loaded_) {
    loaded_ = true;
    const auto parameters = kept_parameters_;
    set_parameter_ram(parameters);
    set_seconds(kept_seconds_);
  }
}

// ---- the Desktop Bus ----

void Cuda::update_line() {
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
  find_event();
}

void Cuda::find_event() {
  adb_event_ = AdbGsDevice::kNever;
  for (const auto* device : devices_) {
    adb_event_ = std::min(adb_event_, device->next_event());
  }
}

// ---- the microcontroller's side ----

void Cuda::mcu_cycles(int count) {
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

std::uint8_t Cuda::mcu_port_in(int port) {
  switch (port) {
  case 0:
    return static_cast<std::uint8_t>(kPulledUpBit | kPowerGoodBit | (line_low_ ? 0 : kAdbInBit));
  case 1:
    return static_cast<std::uint8_t>(kSupplyBit | kI2cClockBit | (byte_acknowledge_ ? kByteAcknowledgeBit : 0) |
                                     (in_progress_ ? kInProgressBit : 0) | (via_data_ ? kViaDataBit : 0) |
                                     (i2c_line_ ? kI2cDataBit : 0));
  default:
    return kSecurePowerBits | kInterruptBit;
  }
}

void Cuda::mcu_port_out(int port, std::uint8_t /*value*/, std::uint8_t /*direction*/) {
  if (port == 0) {
    const bool low = output(0, kAdbOutBit, false); // through an inverting driver
    if (low != host_low_) {
      host_low_ = low;
      update_line();
    }
    return;
  }
  if (port == 1) {
    const bool clock = i2c_clock();
    const bool data = i2c_data();
    if (clock != i2c_clock_ || data != i2c_out_) {
      i2c_clock_ = clock;
      i2c_out_ = data;
      i2c_line_ = i2c_ != nullptr ? i2c_->i2c_changed(clock, data) : data;
    }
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

void Cuda::sync_state(emu::StateArchive& archive) {
  archive.section("Cuda", 1, [&] {
    mcu_.sync_state(archive);
    archive.sync("Cycles", cycles_);
    archive.sync("NextSecond", next_second_);
    archive.sync("AdbEvent", adb_event_);
    archive.sync("HostLow", host_low_);
    archive.sync("LineLow", line_low_);
    archive.sync("ByteAcknowledge", byte_acknowledge_);
    archive.sync("InProgress", in_progress_);
    archive.sync("ViaData", via_data_);
    archive.sync("I2cClock", i2c_clock_);
    archive.sync("I2cOut", i2c_out_);
    archive.sync("I2cLine", i2c_line_);
    archive.sync("HoldsReset", holds_reset_);
    archive.sync("ResetHigh", reset_high_);
    archive.sync("Loaded", loaded_);
    archive.sync("KeptSeconds", kept_seconds_);
    archive.sync_array("KeptParameters", std::span(kept_parameters_));
  });
}

} // namespace vitrine::devices
