// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/zxspectrum/machine/leningrad.h"

namespace vitrine::cores::zx {

std::uint8_t Leningrad::read_port(std::uint16_t port) {
  if ((port & 0x0001) == 0) {
    return Clone48::read_port(port);
  }
  // The joystick's five lines have pull-ups and the bus's other three nothing. (A stick for the Leningrad opens a
  // contact where others close one, so that it reads 0 at rest.)
  constexpr std::uint8_t kNothingThere = 0xE0;
  constexpr std::uint8_t kNoJoystick = 0xFF;
  input_read_ = true;
  const auto* joystick = kempston();
  return joystick == nullptr ? kNoJoystick : static_cast<std::uint8_t>(kNothingThere | joystick->line());
}

void Leningrad::write_port(std::uint16_t /*port*/, std::uint8_t value) { Clone48::write_port(0x00FE, value); }

} // namespace vitrine::cores::zx
