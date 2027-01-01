// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/parallel_printer.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/storage/floppy/controllers/upd765/upd765.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace vitrine::cores::sc3000 {

// Sega's SF-7000 Super Control Station, the disk unit that plugs into the SC-3000's cartridge slot (MAME's
// sf7000.cpp, BSD-3-Clause, Curt Coder): 64K of RAM taking over the whole address space, an 8K IPL ROM switched
// in at &0000-&3FFF while the PPI's port C bit 6 is low, an 8255 at ports &E4-&E7 (port A: FDC interrupt, printer
// busy and the drive's index; port B: printer data; port C: printer strobe, the drive's motor, the FDC's TC and
// reset, /ROM SEL), a uPD765A FDC at
// &E0-&E3 and an 8251 USART at &E8-&EB (its data register and a ready status; no serial port is wired here).
class Sf7000 {
public:
  Sf7000(std::span<const std::uint8_t> ipl, std::int64_t cpu_hz);

  void power_on();
  void reset(std::int64_t cycle);

  [[nodiscard]] std::uint8_t read_cpu(std::uint16_t address) const;
  void write_cpu(std::uint16_t address, std::uint8_t value);

  // The port offset as the SC-3000's I/O map passes it (A7-A0).
  [[nodiscard]] std::uint8_t read_io(std::uint8_t port);
  void write_io(std::uint8_t port, std::uint8_t value);

  // The FDC and the drive's clock, up to the machine's current CPU cycle.
  void catch_up(std::int64_t cycle);

  void load_disk(std::shared_ptr<devices::FluxDisk> disk) { drive_.disk = std::move(disk); }
  [[nodiscard]] devices::FloppyDrive& drive() { return drive_; }
  [[nodiscard]] const devices::FloppyDrive& drive() const { return drive_; }
  [[nodiscard]] devices::Upd765& fdc() { return fdc_; }
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  [[nodiscard]] std::span<const std::uint8_t> rom() const { return rom_; }
  [[nodiscard]] ParallelPrinter& printer() { return printer_; }
  [[nodiscard]] const ParallelPrinter& printer() const { return printer_; }

  // The PPI's listener (Ppi8255<Sf7000>).
  void ppi_port_a_output(int) {}
  int ppi_port_a_input();
  void ppi_port_b_output(int value);
  int ppi_port_b_input() { return 0xFF; }
  void ppi_port_c_output(int latch, bool lower_out, bool upper_out);
  int ppi_port_c_pins() { return 0xFF; }

  void sync_state(emu::StateArchive& ar);

  // The raw .sf7 layout: 40 cylinders, one side, 16 sectors of 256 bytes.
  static constexpr int kCylinders = 40, kSectors = 16, kSectorSize = 256;
  static constexpr std::size_t kImageSize = kCylinders * kSectors * kSectorSize;

private:
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> ram_;
  devices::Ppi8255<Sf7000> ppi_;
  devices::Upd765 fdc_;
  devices::FloppyDrive drive_;
  ParallelPrinter printer_;
  bool romsel_ = true;
  bool motor_ = false;
  bool tc_ = false;
  bool fdc_reset_ = false;
  std::int64_t last_cycle_ = 0;
};

// A .sf7 raw sector image as flux, and back: 40 cylinders, one side, 16 sectors of 256 bytes.
[[nodiscard]] devices::FluxDisk load_sf7(std::span<const std::uint8_t> image);
[[nodiscard]] std::vector<std::uint8_t> sf7_from_flux(const devices::FluxDisk& disk);

} // namespace vitrine::cores::sc3000
