// SPDX-License-Identifier: GPL-3.0-or-later AND MIT
// Copyright (C) 2026 Vitrine contributors
// Derived from: BizHawk @ b30494f03b src/BizHawk.Emulation.Cores/Consoles/Nintendo/NES/FDS/ (RamAdapter.cs, FDS.cs)

#pragma once

#include "devices/sound/rp2c33/rp2c33.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::cores::nes {

// A Disk Card. A file has each side's blocks one after another; the sides here are what the head reads: a gap, a bit
// that ends it, the block and its check sum, again and again.
class DiskCard {
public:
  static constexpr std::size_t kSideBytes = 65'500; // in a file

  // A .fds file, with a header or without one. Throws std::runtime_error for anything else.
  explicit DiskCard(std::span<const std::uint8_t> file);

  [[nodiscard]] std::size_t sides() const { return sides_.size(); }
  [[nodiscard]] std::vector<std::uint8_t>& side(std::size_t number) { return sides_[number].bytes; }
  void wrote(std::size_t number) { sides_[number].written = true; }
  [[nodiscard]] bool has_writes() const;
  // The file as it is now; nullopt if a side can't be read back as blocks.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> file() const;
  void sync_writes(emu::StateArchive& archive);

  bool write_protected = false;

private:
  struct Side {
    std::vector<std::uint8_t> bytes;
    bool written = false;
  };

  [[nodiscard]] std::span<const std::uint8_t> blocks(std::size_t number) const;

  std::vector<std::uint8_t> file_;
  std::size_t header_ = 0;
  std::vector<Side> sides_;
};

// The registers and the drive of the Famicom's Disk System, 4020h to 4092h: a chip, the RP2C33, with a timer, a shift
// register for the disk and a voice. Its program and its memory are the board's (Cartridge).
class DiskSystem {
public:
  void power_on();
  // Another disk goes in with its first side, or none; or the one that is in, turned to its next side.
  void insert(std::shared_ptr<DiskCard> disk);
  void turn();
  [[nodiscard]] bool has_disk() const { return disk_ != nullptr; }
  [[nodiscard]] std::size_t side() const { return side_; }

  std::uint8_t read(std::uint16_t address, std::uint8_t open);
  void write(std::uint16_t address, std::uint8_t value);
  // A cycle of the processor's.
  void tick();

  [[nodiscard]] bool interrupt() const { return timer_interrupt_ || byte_interrupt_; }
  [[nodiscard]] bool names_across() const { return (control_ & 0x08) == 0; } // the pages of names side by side
  [[nodiscard]] bool busy() const { return drive_ == Drive::Starting || drive_ == Drive::Running; }
  [[nodiscard]] const devices::Rp2c33Sound& sound() const { return sound_; }

  void sync_state(emu::StateArchive& archive);

private:
  enum class Drive : std::uint8_t { Still, Inserting, Starting, Running, Returning };

  void write_control(std::uint8_t value);
  void put_in();
  void set_drive(Drive now);
  void drive_step();
  void read_bit();
  void write_bit();
  void byte_done();
  [[nodiscard]] std::int32_t bits() const;

  std::shared_ptr<DiskCard> disk_;
  std::size_t side_ = 0;

  bool disk_enabled_ = false;
  bool sound_enabled_ = false;
  std::uint8_t port_ = 0; // the plug at the back

  std::uint16_t timer_latch_ = 0;
  std::uint16_t timer_ = 0;
  bool timer_on_ = false;
  bool timer_again_ = false;
  bool timer_interrupt_ = false;

  Drive drive_ = Drive::Still;
  std::int32_t left_ = 0; // of the picture's dots until the next step
  std::int32_t place_ = 0;
  std::uint8_t control_ = 0;
  bool byte_interrupt_ = false;
  bool byte_done_ = false;
  bool in_gap_ = false; // reading: it looks for the gap's end; writing: it puts out bytes and not only a gap
  std::uint16_t check_ = 0;
  bool checking_ = false;
  std::uint8_t shift_ = 0;
  std::uint8_t shift_place_ = 0;
  std::uint8_t read_byte_ = 0;
  std::uint8_t write_byte_ = 0;

  devices::Rp2c33Sound sound_;
};

} // namespace vitrine::cores::nes
