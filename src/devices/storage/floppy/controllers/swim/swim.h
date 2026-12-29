// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) Olivier Galibert
// Derived from: MAME @ db241df3f0 src/devices/machine/swim1.cpp and swim1.h, BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/storage/floppy/controllers/iwm/iwm.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::devices {

// Apple's SWIM (344S0062, "Sander-Wozniak Integrated Machine"): an IWM until the computer writes four bytes to its mode
// register, and then the ISM, which reads and writes the MFM of 1.44 MB disks as well as GCR, through a FIFO of two
// bytes. See README.md. Its times are whole clocks of FCLK; inside, the ISM counts half clocks.
class Swim {
public:
  void connect(int select, IwmDrive* drive, std::uint64_t now);
  void reset(std::uint64_t now);

  std::uint8_t read(int address, std::uint64_t now);
  void write(int address, std::uint8_t value, std::uint64_t now);
  [[nodiscard]] std::uint8_t peek(int address) const;
  // Brings the reading or writing up to `now`, as the IWM's does.
  void sync(std::uint64_t now);

  [[nodiscard]] bool ism() const { return (mode_ & kIsm) != 0; }
  [[nodiscard]] std::uint8_t error() const { return error_; }

  void sync_state(emu::StateArchive& archive);

private:
  // The mode register.
  static constexpr std::uint8_t kClearFifo = 0x01;
  static constexpr std::uint8_t kDrives = 0x06;
  static constexpr std::uint8_t kAction = 0x08;
  static constexpr std::uint8_t kWriting = 0x10;
  static constexpr std::uint8_t kIsm = 0x40;
  static constexpr std::uint8_t kMotorOn = 0x80;

  // How the correction machine comes by the disk's speed, from the run of short cells before a mark.
  enum class Correction : std::uint8_t { kStart, kMeasure, kWaitForMark, kCheckMark, kSynchronised };

  [[nodiscard]] std::uint8_t ism_read(int reg);
  void ism_write(int reg, std::uint8_t value, std::uint64_t now);
  void ism_sync(std::uint64_t now);
  void run_read(std::uint64_t end);
  void run_write(std::uint64_t end);
  void next_write_bit();
  void set_mode(std::uint8_t mode, std::uint64_t now);
  void select_ism_drive(std::uint64_t now);
  void drive_phases(std::uint64_t now);
  void fail(std::uint8_t error);
  [[nodiscard]] unsigned cells_in(std::uint64_t length, int first, int second) const;
  void resolve(std::uint64_t length, bool edge);
  void take_cell(int type, std::uint64_t length);
  void take_mfm_cell(int type, bool drop_first);
  bool push(unsigned value);
  unsigned pop();
  void clear_fifo();
  void crc_bit(int bit);

  Iwm iwm_;
  std::array<IwmDrive*, 2> drives_{};
  IwmDrive* drive_ = nullptr; // the ISM's

  std::uint64_t time_ = 0; // half clocks
  std::uint8_t mode_ = 0;
  std::uint8_t setup_ = 0;
  std::uint8_t error_ = 0;
  std::uint8_t phases_ = 0xf0;
  std::uint8_t switch_step_ = 0; // of the four writes
  std::array<std::uint8_t, 16> parameters_{};
  std::uint8_t parameter_index_ = 0;
  std::array<std::uint16_t, 2> fifo_{};
  std::uint8_t fifo_count_ = 0;
  std::uint16_t crc_ = 0;
  // writing
  std::uint16_t write_value_ = 0;
  std::uint8_t write_bits_ = 0;    // left of write_value_
  std::uint8_t write_history_ = 0; // the last data bits
  std::uint8_t write_cells_ = 0;   // the times still to go for this bit, a bit each: with a reversal or not
  std::uint8_t write_cell_count_ = 0;
  std::uint32_t write_wait_ = 0;
  // reading
  std::uint64_t last_edge_ = 0;
  std::uint8_t last_long_ = 1;  // the last interval in cells, if the one before it was a long one,
  std::uint8_t last_short_ = 1; // or a short one
  Correction correction_ = Correction::kStart;
  std::array<std::uint32_t, 2> measured_{};
  std::array<std::uint8_t, 2> factor_{};
  std::uint8_t side_ = 0; // of a pair of cells: a head's two directions are rarely equal
  std::uint8_t measured_cells_ = 0;
  std::uint8_t data_ = 0;
  std::uint8_t data_bits_ = 0;
  bool mark_ = false;
};

} // namespace vitrine::devices
