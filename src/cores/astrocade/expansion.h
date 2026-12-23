// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/io/ins8154/ins8154.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::cores::astrocade {

// A box of memory on the 50-pin connector at the back, somewhere in 5000h-FFFFh. All of them have a switch that
// protects the memory, so that a program copied there runs as a cartridge would. The Blue RAM boxes have an INS8154
// at ports 80h-FFh too, with a socket for a cassette recorder on its line B0.
class Expansion {
public:
  // `id`: a value of the "ram" setting; "none" fits nothing.
  explicit Expansion(std::string_view id);

  void power_on();
  void reset() { ports_.reset(); }
  void protect(bool on) { protected_ = on; }

  [[nodiscard]] std::uint8_t read(std::uint16_t address) const;
  void write(std::uint16_t address, std::uint8_t value);
  void poke(std::uint16_t address, std::uint8_t value); // past the switch

  [[nodiscard]] bool has_ports() const { return has_ports_; }
  [[nodiscard]] std::uint8_t read_port(std::uint8_t port, bool tape) const;
  void write_port(std::uint8_t port, std::uint8_t value);
  [[nodiscard]] bool tape_output() const { return (ports_.output(devices::Ins8154::Port::B) & 1) != 0; }

  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kNowhere = SIZE_MAX;
  [[nodiscard]] std::size_t offset(std::uint16_t address) const;

  std::vector<std::uint8_t> ram_;
  std::uint16_t base_ = 0;
  bool mirrored_ = false; // it answers everywhere above its base
  bool has_ports_ = false;
  bool protected_ = false;
  devices::Ins8154 ports_;
};

} // namespace vitrine::cores::astrocade
