// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/riscpc/time.h"
#include "devices/io/ins8250/ins8250.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::cores::riscpc {

// SMC's FDC37C665GT, but for its floppy controller and the IDE cable, which are the storage's: the configuration
// registers, the two serial ports and the parallel port, at a PC's port numbers. Written from SMC's data sheet.
class SuperIo {
public:
  SuperIo() { reset(); }

  void reset();
  void run_to(std::int64_t time);

  // True, with the port's value, if the port is one of these.
  bool read(int port, std::int64_t time, std::uint8_t& value);
  bool write(int port, std::uint8_t value, std::int64_t time);

  [[nodiscard]] bool serial_interrupt() const { return serial_[0].interrupt() && serial_[0].out2(); }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::int64_t kSerialClock = 1'846'154; // 24 MHz / 13

  [[nodiscard]] bool configuring() const { return keys_ >= 2; }
  [[nodiscard]] int serial_port(int port) const;

  std::array<devices::Ins8250, 2> serial_{devices::Ins8250(devices::Ins8250::Model::k16550A),
                                          devices::Ins8250(devices::Ins8250::Model::k16550A)};
  std::array<std::uint8_t, 16> configuration_{};
  int keys_ = 0;
  std::uint8_t index_ = 0;
  std::uint8_t parallel_data_ = 0;
  std::uint8_t parallel_control_ = 0;
  std::int64_t time_ = 0;
  std::int64_t remainder_ = 0;
};

} // namespace vitrine::cores::riscpc
