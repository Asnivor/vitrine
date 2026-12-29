// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Atari's Jaguar CD of 1995, which sits on the cartridge port: a drive of double speed with a controller of its own,
// and Butch, the chip between it and the console. Butch takes the samples from the drive, a pair at a time, into a
// queue that the processors read, or sends them on to Jerry's serial port, or both; the drive's commands and replies go
// through it too. See docs/jaguar.md.

#pragma once

#include "devices/nvram/nmc93c46/nmc93c46.h"
#include "devices/storage/optical/cd_image/cd_image.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::cores::jaguar {

class Board;

class CdUnit {
public:
  static constexpr std::uint32_t kRegisters = 0xDFFF00;
  static constexpr std::uint32_t kRegistersSize = 0x40;

  CdUnit(Board& board, int clock_hz) : board_(board), clock_hz_(clock_hz) {}

  void reset(std::int64_t time);
  // The disc has to stay for as long as it is in; null is none.
  void insert(const devices::optical::CdImage* disc);

  // The registers have 32 bits; these are the halves, by the offset from DFFF00h.
  [[nodiscard]] std::uint16_t read(std::uint32_t offset);
  void write(std::uint32_t offset, std::uint16_t value, std::int64_t time);

  [[nodiscard]] std::int64_t next_event() const;
  void run_to(std::int64_t time);

  [[nodiscard]] devices::Nmc93c46& eeprom() { return eeprom_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kQueue = 16; // long words
  // The longest answer is the list of a session's tracks, five words for each.
  static constexpr std::size_t kReplies = 5 * 99;
  static constexpr std::size_t kPairs = devices::optical::kRawSectorBytes / 4;

  enum class Drive : std::uint8_t { kStopped, kSeeking, kPlaying, kPaused };

  // ---- the drive ----
  void take_pair(std::int64_t time);
  void run_command(std::int64_t time);
  void go_to(std::int32_t sector, bool play, std::int64_t time);
  void reply(unsigned value);
  void reply_tracks(int session);
  void reply_track_list(int session);
  void stop_drive();
  [[nodiscard]] std::int64_t ticks(int microseconds) const {
    return std::int64_t{clock_hz_} * microseconds / 1'000'000;
  }
  [[nodiscard]] int pairs_per_second() const;
  void load_sector();

  // ---- Butch ----
  [[nodiscard]] std::uint32_t status() const;
  void set_line();
  void show_rom(bool shown);

  Board& board_;
  const int clock_hz_;
  const devices::optical::CdImage* disc_ = nullptr;
  devices::Nmc93c46 eeprom_;

  std::array<std::uint32_t, kQueue> queue_{};
  std::array<std::uint16_t, kReplies> replies_{};
  std::array<std::uint8_t, devices::optical::kRawSectorBytes> bytes_{}; // of the sector under the head
  std::int64_t next_pair_ = 0;
  std::int64_t command_done_ = 0;
  std::int64_t reply_comes_ = 0;
  std::int64_t found_ = 0;
  std::int32_t pair_rest_ = 0; // what the pair's time has beyond whole ticks, in parts of a second's pairs
  std::int32_t sector_ = 0;
  std::uint32_t pair_ = 0;
  std::uint32_t repeats_ = 0; // of a pair, with oversampling
  std::uint32_t queued_ = 0;
  std::uint32_t first_ = 0;
  std::uint32_t reply_count_ = 0;
  std::uint32_t reply_next_ = 0;
  std::uint32_t enabled_ = 0; // the first register as it was written
  std::uint32_t path_ = 0;    // DFFF10h
  std::uint32_t subcode_ = 0;
  std::uint16_t reply_ = 0;
  std::uint16_t command_ = 0;
  std::uint16_t right_ = 0; // of the pair before
  std::uint8_t minute_ = 0;
  std::uint8_t second_ = 0;
  Drive drive_ = Drive::kStopped;
  bool plays_ = false; // when it has found the place
  std::uint8_t speed_ = 1;
  std::uint8_t oversampling_ = 1;
  bool data_mode_ = false;
  bool muted_ = false;
  bool sending_ = false;
  bool sent_ = false;
  bool replied_ = false;
  bool line_ = false;
  bool rom_shown_ = true;
};

} // namespace vitrine::cores::jaguar
