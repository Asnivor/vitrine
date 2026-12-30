// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Phill Harvey-Smith, Carl
// Derived from: MAME @ db241df3f0 src/mame/rm/rmnimbus_m.cpp (the mailbox and the port's bits)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/mcs51/mcs51.h"
#include "devices/nvram/nmc93c46/nmc93c46.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::nimbus {

// The Nimbus's second processor, an 8031 that runs the school network and keeps the machine's settings in an EEPROM of
// sixteen words. It talks to the 80186 through a byte each way with its flags, and may interrupt it. No network is
// connected: its line is always idle.
class PeripheralController {
public:
  // The three interrupts it can give, one for each of the addresses that do.
  enum Interrupt : std::uint8_t { kByteTaken = 1, kStatusReady = 2, kByteReady = 4 };

  PeripheralController(std::span<const std::uint8_t> rom, std::int64_t clock_hz);
  PeripheralController(const PeripheralController&) = delete;
  PeripheralController& operator=(const PeripheralController&) = delete;

  void reset();
  void run_to(std::int64_t clock);

  // Ports C0h and C2h.
  [[nodiscard]] std::uint8_t read(bool status);
  void write(bool command, std::uint8_t value);
  // The interrupts given since this was last called, a bit for each.
  [[nodiscard]] std::uint8_t take_interrupts();

  // The EEPROM's 32 bytes, low byte first.
  [[nodiscard]] std::vector<std::uint8_t> settings() const;
  void load_settings(std::span<const std::uint8_t> bytes);

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kWords = 16;

  struct Link {
    PeripheralController* owner;
    std::uint8_t port_in(int port) const { return owner->port_in(port); }
    void port_out(int port, std::uint8_t value) const { owner->port_out(port, value); }
    std::uint8_t external_read(std::uint16_t address) const { return owner->external_read(address); }
    void external_write(std::uint16_t address, std::uint8_t value) const { owner->external_write(address, value); }
    void serial_out(std::uint8_t, bool) const {} // to the network
  };

  std::uint8_t port_in(int port) const;
  void port_out(int port, std::uint8_t value);
  std::uint8_t external_read(std::uint16_t address);
  void external_write(std::uint16_t address, std::uint8_t value);

  std::vector<std::uint8_t> rom_;
  std::int64_t clock_hz_;
  devices::Nmc93c46 eeprom_;

  // The mailbox.
  std::uint8_t to_controller_ = 0;
  std::uint8_t to_controller_status_ = 0;
  std::uint8_t to_host_ = 0;
  std::uint8_t to_host_status_ = 0;
  std::uint8_t interrupts_ = 0;

  std::uint8_t eeprom_port_ = 0;
  bool eeprom_listens_ = false;
  std::int64_t clock_ = 0;
  std::int64_t credit_ = 0; // time not yet used, in parts of a clock
  devices::Mcs51<Link> processor_;
};

} // namespace vitrine::cores::nimbus
