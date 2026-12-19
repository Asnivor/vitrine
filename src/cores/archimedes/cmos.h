// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::cores::archimedes {

// PCF8583 CMOS RAM on IOC C0 (SDA) and C1 (SCL). Open drain, acknowledge
// on the ninth clock. The address counter survives a repeated START.
class Cmos {
public:
  std::array<std::uint8_t, 256> bytes_{};
  void initialise_calendar();
  void advance(unsigned clocks);
  void drive(unsigned pins);
  bool released() const { return released_; }
  void sync_state(emu::StateArchive& archive);

private:
  enum Register : unsigned { Control, Hundredths, Seconds, Minutes, Hours, Date, Month };
  unsigned fraction_ = 0;
  void tick();
  enum Phase : unsigned { Idle, Address, Pointer, Write, Read };
  unsigned phase_ = Idle;
  unsigned next_ = Idle;
  unsigned bits_ = 0;
  std::uint8_t data_ = 0;
  std::uint8_t index_ = 0;
  bool released_ = true;
  bool clock_ = true;
  bool line_ = true;
};

} // namespace vitrine::cores::archimedes
