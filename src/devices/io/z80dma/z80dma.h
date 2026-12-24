// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <array>

namespace vitrine::devices {

// Zilog Z80 DMA as used in the X1 turbo. The host presents RDY on each
// T-state. A granted transfer holds the CPU for the two port cycles.
class Z80Dma {
public:
  void reset();
  void write(std::uint8_t value);
  std::uint8_t read();
  bool enabled() const { return enabled_; }
  bool ready(bool pin) const;
  // Interrupt on RDY (WR4's interrupt control byte, bit 6), for a host that programs it: call it with the pin as it
  // stands. The request is raised as the pin becomes active, whether or not transfers are enabled.
  void watch_ready(bool pin);
  bool source_io() const;
  bool destination_io() const;
  std::uint16_t source() const;
  std::uint16_t destination() const;
  bool transfers() const;
  int complete(std::uint8_t data);
  bool interrupt() const { return pending_; }
  std::uint8_t acknowledge();
  void sync_state(emu::StateArchive& archive);

private:
  void follow(int index, int mask, int bits);
  void load();
  void reset_modes();
  std::array<std::uint8_t, 24> registers_{};
  std::array<int, 4> next_{};
  int count_ = 0, index_ = 0, read_index_ = 0;
  std::uint16_t address_a_ = 0, address_b_ = 0, transferred_ = 0;
  bool enabled_ = false, forced_ = false, pending_ = false;
  bool ready_seen_ = false;
  std::uint8_t status_ = 0x38;
};

} // namespace vitrine::devices
