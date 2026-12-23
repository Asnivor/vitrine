// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/riscpc/super_io.h"

#include <span>

namespace vitrine::cores::riscpc {
namespace {

constexpr int kConfigurationIndex = 0x3F0;
constexpr int kConfigurationData = 0x3F1;
constexpr std::uint8_t kEnterKey = 0x55; // twice
constexpr std::uint8_t kExitKey = 0xAA;
constexpr std::size_t kIdentity = 0x0D;
constexpr std::size_t kRevision = 0x0E;

constexpr std::array<int, 2> kSerialPorts = {0x3F8, 0x2F8};
constexpr std::array<int, 3> kParallelPorts = {0x378, 0x278, 0x3BC};

} // namespace

void SuperIo::reset() {
  // Their values with the board's pins as they are: everything on, at the usual addresses.
  configuration_ = {0x3B, 0x9F, 0xDC, 0x78, 0x00, 0x00, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x65, 0x82, 0x00};
  keys_ = 0;
  index_ = 0;
  parallel_data_ = 0;
  parallel_control_ = 0;
  for (devices::Ins8250& port : serial_) {
    port.reset();
  }
}

int SuperIo::serial_port(int port) const {
  for (std::size_t i = 0; i < kSerialPorts.size(); ++i) {
    if ((port & ~7) == kSerialPorts[i]) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

void SuperIo::run_to(std::int64_t time) {
  const std::int64_t total = (time - time_) * kSerialClock + remainder_;
  remainder_ = total % kTicksPerSecond;
  time_ = time;
  for (devices::Ins8250& port : serial_) {
    port.clock(total / kTicksPerSecond);
    std::uint8_t sent = 0;
    (void)port.take_sent(sent); // nothing is plugged in
  }
}

bool SuperIo::read(int port, std::int64_t time, std::uint8_t& value) {
  if (configuring() && (port == kConfigurationIndex || port == kConfigurationData)) {
    value = port == kConfigurationIndex ? index_ : configuration_[index_ & 15];
    return true;
  }
  if (const int serial = serial_port(port); serial >= 0) {
    run_to(time);
    value = serial_[static_cast<std::size_t>(serial)].read(port & 7);
    return true;
  }
  for (const int base : kParallelPorts) {
    switch (port - base) {
    case 0:
      value = parallel_data_;
      return true;
    case 1:
      value = 0x7F; // no printer: busy, out of paper
      return true;
    case 2:
      value = static_cast<std::uint8_t>(parallel_control_ | 0xE0);
      return true;
    default:
      break;
    }
  }
  return false;
}

bool SuperIo::write(int port, std::uint8_t value, std::int64_t time) {
  if (port == kConfigurationIndex) {
    if (configuring()) {
      if (value == kExitKey) {
        keys_ = 0;
      } else {
        index_ = value;
      }
    } else {
      keys_ = value == kEnterKey ? keys_ + 1 : 0;
    }
    return true;
  }
  if (port == kConfigurationData) {
    if (configuring() && (index_ & 15) != kIdentity && (index_ & 15) != kRevision) {
      configuration_[index_ & 15] = value;
    }
    return true;
  }
  if (const int serial = serial_port(port); serial >= 0) {
    run_to(time);
    serial_[static_cast<std::size_t>(serial)].write(port & 7, value);
    return true;
  }
  for (const int base : kParallelPorts) {
    if (port == base) {
      parallel_data_ = value;
      return true;
    }
    if (port == base + 2) {
      parallel_control_ = value & 0x1F;
      return true;
    }
  }
  return false;
}

void SuperIo::sync_state(emu::StateArchive& archive) {
  archive.section("SuperIO", 1, [&] {
    for (devices::Ins8250& port : serial_) {
      port.sync_state(archive);
    }
    archive.sync_array("Configuration", std::span(configuration_));
    archive.sync("Keys", keys_);
    archive.sync("Index", index_);
    archive.sync("ParallelData", parallel_data_);
    archive.sync("ParallelControl", parallel_control_);
    archive.sync("Time", time_);
    archive.sync("Remainder", remainder_);
  });
}

} // namespace vitrine::cores::riscpc
