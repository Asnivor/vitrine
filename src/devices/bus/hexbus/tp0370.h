// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Michael Zapf
// Derived from: MAME @ db241df3f0 src/devices/bus/hexbus/tp0370.cpp (the registers and what they do)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/bus/hexbus/hexbus.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>

namespace vitrine::devices {

// TI's Intelligent Peripheral Bus Controller, the 1052911 and later TP0370: the Hexbus chip of the devices. It latches
// a half byte as the handshake line falls, holds that line, and asks for an interrupt until the processor answers.
class Tp0370 final : public Hexbus::Listener {
public:
  Tp0370(Hexbus& bus, std::size_t device) : bus_(bus), device_(device) { bus.connect(device, *this); }

  void reset();
  // Half bytes, in the upper four bits: 0 data, 1 status (read) and control (written).
  std::uint8_t read(int reg);
  void write(int reg, std::uint8_t value);
  [[nodiscard]] bool interrupt() const { return interrupt_; }

  void hexbus_changed(const Hexbus::Lines& lines) override;

  void sync_state(emu::StateArchive& archive);

private:
  void drive();
  void let_go_of_data();

  Hexbus& bus_;
  std::size_t device_;
  Hexbus::Lines own_;
  std::uint8_t data_ = 0;
  std::uint8_t transmit_ = 0xF0;
  bool available_ = false; // the lines as they were
  bool handshake_ = false;
  bool ignores_messages_ = true; // even new ones
  bool ignores_ = true;          // until a new message
  bool answering_ = false;       // it has pulled the handshake line itself in this message
  bool interrupt_ = false;
  bool expects_message_ = false;
  bool message_began_ = false;
};

} // namespace vitrine::devices
