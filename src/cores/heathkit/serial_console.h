// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/io/ins8250/ins8250.h"
#include "devices/terminal/h19/h19.h"
#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::cores::heathkit {

// The 8250 a computer talks to its H19 through: the H89's own, and the first of the H8-4 card's in the H8. Times are
// the terminal's crystal's.
class SerialConsole {
public:
  explicit SerialConsole(devices::H19Terminal& terminal) : terminal_(terminal) {}

  void reset();
  void run_to(std::int64_t clock);
  [[nodiscard]] std::uint8_t read(int address, std::int64_t clock);
  void write(int address, std::uint8_t value, std::int64_t clock);
  [[nodiscard]] bool interrupt() const { return chip_.interrupt(); }
  void sync_state(emu::StateArchive& archive);

private:
  void exchange();

  devices::H19Terminal& terminal_;
  devices::Ins8250 chip_{devices::Ins8250::Model::k8250};
  std::int64_t chip_clock_ = 0; // in its own clocks
  bool break_seen_ = false;
};

} // namespace vitrine::cores::heathkit
