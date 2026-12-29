// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) Curt Coder
// Derived from: MAME @ db241df3f0 src/devices/bus/abcbus/lux21046.cpp, lux21046.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/z80/z80.h"
#include "devices/io/z80dma/z80dma.h"
#include "devices/storage/floppy/controllers/wd1793/wd1793.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// Luxor's intelligent disk controller, card 55 21046, with its two drives: the ABC 830, 832 and 838 units of the ABC
// 80 and ABC 800 family. It is a computer of its own (a 4 MHz Z80A, 8K of ROM and of RAM, a Z80 DMA and an FD1793)
// that takes commands and gives data a byte at a time over the ABC bus. Only its real firmware is run: there is no
// high-level disk emulation here.
//
// The machine tells it how far its own clock has come (run_to) before each bus access and at least once a frame.
class Luxor5521046 {
public:
  // The unit, which sets the card's address on the bus, its drive switches and its drives.
  enum class Unit : std::uint8_t {
    Abc830, // 40 tracks, one side: 160K
    Abc832, // 80 tracks, two sides: 640K
    Abc838, // 8-inch, 77 tracks, two sides: 1M
  };

  static constexpr std::size_t kRomBytes = 0x2000;
  static constexpr int kDrives = 2;

  // `rom` is 8K; `host_clock_hz` the clock run_to counts.
  Luxor5521046(Unit unit, std::vector<std::uint8_t> rom, std::int64_t host_clock_hz);

  // The machine's reset: the card's own processor starts again. The clock runs on.
  void reset();
  // Brings the card up to `host_time`, in the machine's clocks since power-on.
  void run_to(std::int64_t host_time);

  // ---- the ABC bus ----
  void bus_select(std::uint8_t card);            // CS
  [[nodiscard]] std::uint8_t bus_input();        // INP
  void bus_output(std::uint8_t value);           // OUT
  [[nodiscard]] std::uint8_t bus_status() const; // STAT
  void bus_command1();                           // C1: the card's NMI
  void bus_command3();                           // C3: the card's reset
  [[nodiscard]] bool selected() const { return selected_; }

  // ---- the drives ----
  [[nodiscard]] Unit unit() const { return unit_; }
  [[nodiscard]] FloppyDrive& drive(int index) { return drives_[static_cast<std::size_t>(index)]; }
  [[nodiscard]] const FloppyDrive& drive(int index) const { return drives_[static_cast<std::size_t>(index)]; }
  // Whether the controller is moving a head or data, for the drive light.
  [[nodiscard]] bool active() const { return fdc_.active(); }

  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  [[nodiscard]] std::uint16_t program_counter() const { return cpu_.reg16(Cpu::PCl, Cpu::PCh); }

  void sync_state(emu::StateArchive& archive);

private:
  struct Link {
    Luxor5521046* card;
    std::uint8_t FetchMemory(std::uint16_t address) { return card->read_memory(address); }
    std::uint8_t ReadMemory(std::uint16_t address) { return card->read_memory(address); }
    void WriteMemory(std::uint16_t address, std::uint8_t value) { card->write_memory(address, value); }
    std::uint8_t ReadHardware(std::uint16_t port) { return card->read_port(port); }
    void WriteHardware(std::uint16_t port, std::uint8_t value) { card->write_port(port, value); }
    std::uint8_t FetchDB() { return 0xFF; }
    void OnExecFetch(std::uint16_t) {}
    void IRQCallback() {}
    void NMICallback() {}
    void IRQACKCallback() { card->acknowledge(); }
  };
  using Cpu = Z80<Link>;

  // The unit's switches: SW1 (sides, tracks or density), SW2 (the drive's make) and SW3 (the card's address).
  struct Switches {
    std::uint8_t sides_and_tracks;
    std::uint8_t drive_type;
    std::uint8_t card_address;
  };
  [[nodiscard]] static Switches switches_of(Unit unit);
  [[nodiscard]] static FloppyDriveProfile profile_of(Unit unit);

  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) const;
  void write_memory(std::uint16_t address, std::uint8_t value);
  std::uint8_t read_port(std::uint16_t port);
  void write_port(std::uint16_t port, std::uint8_t value);
  void write_status(std::uint8_t value);
  void write_drive_select(std::uint8_t value);
  void write_controller_mode(std::uint8_t value);
  [[nodiscard]] std::uint8_t read_switches(std::uint16_t port) const;
  void apply_drive_select();
  void transfer_byte();
  void acknowledge();
  void clock();

  Unit unit_;
  Switches switches_;
  std::vector<std::uint8_t> rom_;
  std::int64_t host_clock_hz_;
  std::array<std::uint8_t, 0x2000> ram_{};
  std::array<FloppyDrive, kDrives> drives_;
  Cpu cpu_{Link{this}};
  Z80Dma dma_;
  Wd1793 fdc_;

  std::int64_t host_time_ = 0;  // how far the machine's clock had come
  std::int64_t clock_debt_ = 0; // the part of a card clock owed, in units of 1 / host_clock_hz_
  int fdc_clocks_ = 0;          // card clocks since the FD1793 was last stepped
  int dma_hold_ = 0;            // clocks the DMA still has the bus
  bool selected_ = false;
  bool busy_ = false;
  bool force_busy_ = false;
  std::uint8_t status_ = 0;
  std::uint8_t to_card_ = 0; // the OUT latch
  std::uint8_t to_host_ = 0; // the INP latch
  std::uint8_t drive_select_ = 0;
  std::uint8_t controller_mode_ = 0;
};

} // namespace vitrine::devices
