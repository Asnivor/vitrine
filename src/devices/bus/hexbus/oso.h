// SPDX-License-Identifier: LGPL-2.1-or-later AND GPL-3.0-or-later
// copyright-holders:Michael Zapf
// Derived from: MAME @ db241df3f0
//               src/devices/bus/ti99/internal/998board.cpp (the chip's registers, and its states from TI's
//   schematics)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/bus/hexbus/hexbus.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>

namespace vitrine::devices {

// "Oso", the TI-99/8's Hexbus chip. Given a byte it sends both halves by itself, and it puts a byte together from the
// two halves that come. It holds the handshake line after a byte until the processor has read it.
class HexbusOso {
public:
  HexbusOso(Hexbus& bus, std::size_t device) : bus_(bus), device_(device) {}

  void reset();
  // A cycle of the processor's clock.
  void tick();

  // The registers: 0 data (read) and transmit (written), 1 status (read) and control (written), 2 control, 3 transmit.
  std::uint8_t read(int reg);
  [[nodiscard]] std::uint8_t peek(int reg) const;
  void write(int reg, std::uint8_t value);

  [[nodiscard]] bool interrupt() const { return (status_ & control_ & kEvents) != 0; }

  void sync_state(emu::StateArchive& archive);

private:
  enum Status : std::uint8_t {
    kSent = 0x80,
    kReceived = 0x40,
    kAvailableFell = 0x20,
    kAvailableRose = 0x10,
    kAvailable = 0x08,
    kSending = 0x04,
    kReceiving = 0x02,
    kHandshake = 0x01
  };
  static constexpr std::uint8_t kEvents = kSent | kReceived | kAvailableFell | kAvailableRose;
  enum Control : std::uint8_t { kPullAvailable = 0x08, kSend = 0x04, kReceive = 0x02 };

  void set_status(std::uint8_t bit, bool on) {
    status_ = static_cast<std::uint8_t>(on ? status_ | bit : status_ & ~bit);
  }
  void clock_sender(bool handshake);
  void clock_receiver(const Hexbus::Lines& lines);
  [[nodiscard]] Hexbus::Lines own() const;
  void drive() { bus_.drive(device_, own()); }

  Hexbus& bus_;
  std::size_t device_;
  std::uint8_t data_ = 0;
  std::uint8_t status_ = 0;
  std::uint8_t control_ = 0;
  std::uint8_t transmit_ = 0;
  bool was_available_ = false;

  // The sender: two flip-flops go through both halves, 01, 11, 10, 01 and 11.
  bool loaded_ = false; // a byte waits to go
  bool started_ = false;
  bool send1_ = false;
  bool send2_ = false;
  bool upper_ = false; // the half that is out
  bool was_sending_ = false;
  std::uint8_t count_ = 0;

  // The receiver, likewise.
  bool asked_ = false;
  bool was_asked_ = false;
  bool take1_ = false;
  bool take2_ = false;
  bool second_ = false;    // the half that comes
  bool take_low_ = false;  // the data lines go into the lower half
  bool take_high_ = false; // or the upper
  bool unread_ = false;
};

} // namespace vitrine::devices
