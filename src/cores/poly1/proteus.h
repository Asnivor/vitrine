// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/flux_station.h"
#include "cores/shared/parallel_printer.h"
#include "devices/cpu/m6809/m6809.h"
#include "devices/io/mc6821/mc6821.h"
#include "devices/io/mc6840/mc6840.h"
#include "devices/io/mc6850/mc6850.h"
#include "devices/io/mc6854/mc6854.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::cores::poly1 {

inline constexpr std::size_t kRomSize = 0x1000;
using Rom = std::array<std::uint8_t, kRomSize>;

// The Proteus, the Polys' disk unit and server: a second 6809 at 1 MHz with 56K of RAM, two 8-inch drives and the
// controller of the network, whose clock is its timer's third output. It has a Z80 as well, for CP/M at a terminal of its
// own, which isn't here.
class Proteus {
public:
  static constexpr int kClockHz = 1'000'000;

  // `station` is the network controller of the one Poly there is.
  Proteus(const Rom& rom, devices::Mc6854& station);

  void power_on();
  void begin_frame();
  // Runs up to a time of its own clock.
  void run_until(std::int64_t time);

  [[nodiscard]] FluxStation& disks() { return disks_; }
  [[nodiscard]] ParallelPrinter& printer() { return printer_; }
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }

  void sync_state(emu::StateArchive& archive);

private:
  struct Link {
    Proteus* machine_;
    std::uint8_t read(std::uint16_t address) { return machine_->read(address); }
    void write(std::uint16_t address, std::uint8_t value) { machine_->write(address, value); }
    void instruction_start(std::uint16_t /*pc*/) {}
    void interrupt_taken(std::uint16_t /*vector*/) {}
  };

  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t read_port(std::uint16_t address);
  void write_port(std::uint16_t address, std::uint8_t value);
  void tick();
  void select_drive(std::uint8_t value);
  void send_to_printer();

  Rom rom_;
  devices::Mc6854& station_;
  Link link_{this};
  devices::M6809<Link> cpu_{link_};
  devices::Mc6821 port_;
  std::array<devices::Mc6850, 3> serial_{}; // terminal (the Polys' printer), printer, modem
  devices::Mc6840 timer_;
  devices::Mc6854 network_;
  FluxStation disks_;
  ParallelPrinter printer_;

  std::array<std::uint8_t, 0xE000> ram_{};
  std::int64_t clock_ = 0;
  int edges_ = 0;          // of the network's clock, in this byte
  int until_printed_ = 0;  // cycles until the printer has taken its byte
  std::uint8_t selected_ = 0;
  std::array<bool, FluxStation::kDrives> changed_{}; // the disk, since its drive was last selected
  std::array<const devices::FluxDisk*, FluxStation::kDrives> seen_{};
};

} // namespace vitrine::cores::poly1
