// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/flux_station.h"
#include "devices/cpu/z80/z80.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::applix {

// The 1616's disk controller card (SSDCC): a Z80H at 8 MHz with a program of its own, 64K of RAM and a WD1772 for two
// 3.5-inch drives. The computer gives it commands and takes its data through one byte each way, with a flag for each.
// The card's SCSI and second serial port aren't modelled: nothing would be connected to them.
//
// The connections are documented by MAME's driver (src/mame/applix/applix.cpp, BSD-3-Clause, Robbbert). The 1772's DRQ
// and INTRQ aren't connected there, and the card's program doesn't need them.
class DiskCard {
public:
  static constexpr int kClockHz = 8'000'000;
  static constexpr std::size_t kRomSize = 0x8000;

  explicit DiskCard(std::vector<std::uint8_t> rom);
  DiskCard(const DiskCard&) = delete;
  DiskCard& operator=(const DiskCard&) = delete;

  void power_on();
  void reset();
  // Brings the card up to a time, in its own clock's cycles since the start.
  void catch_up(std::int64_t cycles);

  // ---- the computer's side, once the card has caught up ----
  std::uint8_t take_data();
  [[nodiscard]] std::uint8_t peek_data() const { return to_computer_; }
  void give(std::uint8_t value, bool command);
  // The status registers, in the order of their addresses.
  [[nodiscard]] bool data_ready() const { return !taken_; }
  [[nodiscard]] bool can_give() const { return !given_; }
  [[nodiscard]] bool data_is_status() const { return is_status_; }

  [[nodiscard]] FluxStation& drives() { return drives_; }
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }

  void sync_state(emu::StateArchive& archive);

private:
  struct Link {
    DiskCard* card = nullptr;
    std::uint8_t FetchMemory(std::uint16_t address) { return card->read(address); }
    std::uint8_t ReadMemory(std::uint16_t address) { return card->read(address); }
    void WriteMemory(std::uint16_t address, std::uint8_t value) { card->write(address, value); }
    std::uint8_t ReadHardware(std::uint16_t port) { return card->read_port(port); }
    void WriteHardware(std::uint16_t port, std::uint8_t value) { card->write_port(port, value); }
    std::uint8_t FetchDB() { return 0xFF; }
    void OnExecFetch(std::uint16_t /*address*/) {}
    void IRQCallback() {}
    void NMICallback() {}
    void IRQACKCallback() {}
  };

  [[nodiscard]] std::uint8_t read(std::uint16_t address) const;
  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t read_port(std::uint16_t port);
  void write_port(std::uint16_t port, std::uint8_t value);
  [[nodiscard]] int selected_drive() const;
  [[nodiscard]] std::uint8_t drive_lines();
  void select_drive(std::uint8_t value);
  [[nodiscard]] std::size_t ram_offset(std::uint16_t address) const;

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> ram_;
  devices::Z80<Link> cpu_;
  FluxStation drives_;
  std::int64_t clock_ = 0;
  std::uint8_t drive_control_ = 0;
  std::uint8_t to_card_ = 0;
  std::uint8_t to_computer_ = 0;
  bool given_ = false;     // the computer gave a byte that the card hasn't read
  bool is_command_ = false;
  bool taken_ = true;      // the computer has read the card's last byte
  bool is_status_ = false; // which of its two ports the card sent it by
};

} // namespace vitrine::cores::applix
