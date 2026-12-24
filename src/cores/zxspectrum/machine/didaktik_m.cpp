// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/zxspectrum/machine/didaktik_m.h"

namespace vitrine::cores::zx {

namespace {

// The gate array's /SSRD: the Kempston socket answers a read with A7 low and A0 high.
constexpr std::uint16_t kJoystickMask = 0x0081;
constexpr std::uint16_t kJoystickPort = 0x0001;

// The Kompakt's 8255: the low byte is &1F, &3F, &5F or &7F.
constexpr std::uint16_t kPpiMask = 0x009F;
constexpr std::uint16_t kPpiPort = 0x001F;
constexpr int kPpiControl = 3;

constexpr bool is_ppi_port(std::uint16_t port) { return (port & kPpiMask) == kPpiPort; }
constexpr int ppi_register(std::uint16_t port) { return (port >> 5) & 3; }

} // namespace

std::uint8_t DidaktikM::read_port(std::uint16_t port) {
  if ((port & kJoystickMask) == kJoystickPort) {
    if (const auto* joystick = kempston()) {
      input_read_ = true;
      return static_cast<std::uint8_t>(joystick->line());
    }
  }
  return Clone48::read_port(port);
}

void DidaktikKompakt::reset_line() {
  SpectrumBase::reset_line();
  ppi_.reset();
}

void DidaktikKompakt::hard_reset() {
  ppi_.reset();
  DidaktikM::hard_reset();
}

void DidaktikKompakt::soft_reset() {
  ppi_.reset();
  DidaktikM::soft_reset();
}

// The joystick is on port A as well, as a Gama's is.
int DidaktikKompakt::ppi_port_a_input() {
  input_read_ = true;
  const auto* joystick = kempston();
  return joystick == nullptr ? 0 : joystick->line();
}

std::uint8_t DidaktikKompakt::read_port(std::uint16_t port) {
  if (is_ppi_port(port)) {
    const int chosen = ppi_register(port);
    return chosen == kPpiControl ? std::uint8_t{0xFF} : static_cast<std::uint8_t>(ppi_.read(chosen));
  }
  return DidaktikM::read_port(port);
}

void DidaktikKompakt::write_port(std::uint16_t port, std::uint8_t value) {
  if (is_ppi_port(port)) {
    ppi_.write(ppi_register(port), value);
    return;
  }
  DidaktikM::write_port(port, value);
}

void DidaktikKompakt::sync_model_state(emu::StateArchive& ar) {
  ar.section("didaktik_kompakt", 1, [&] { ppi_.sync_state(ar); });
}

} // namespace vitrine::cores::zx
