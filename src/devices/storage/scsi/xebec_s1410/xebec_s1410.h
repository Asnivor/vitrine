// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/hard_disk/disk_image.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::devices {

// Xebec's S1410 disk controller, a board between a SASI bus and ST-506 drives, with one drive on it. The computer's
// side is the bus: its request, command/data, input/output, message and busy lines, and a byte for each handshake.
// Written from Xebec's S1410 manual (104524C, August 1983). See README.md.
//
// Time is in clocks of the caller's. The disk is lent to it, and null means that no drive is connected.
class XebecS1410 {
public:
  // A jumper on the board chooses the sectors: 32 of 256 bytes on a track, or 17 of 512.
  enum class Sectors : std::uint8_t { k256, k512 };

  explicit XebecS1410(std::int64_t clocks_per_second, Sectors sectors = Sectors::k256)
      : second_(clocks_per_second), sector_(sectors == Sectors::k512 ? 512 : 256),
        per_track_(sectors == Sectors::k512 ? 17 : 32) {}

  void attach(DiskImage* disk) { disk_ = disk; }
  void reset(); // the bus's RESET line, or the power

  void select(std::int64_t time); // SEL with the controller's bit on the data lines
  [[nodiscard]] bool busy() const { return phase_ != Phase::kFree; }
  [[nodiscard]] bool request() const { return request_; }
  [[nodiscard]] bool command() const { return phase_ == Phase::kCommand || phase_ == Phase::kStatus || message(); }
  [[nodiscard]] bool input() const { return phase_ == Phase::kRead || phase_ == Phase::kStatus || message(); }
  [[nodiscard]] bool message() const { return phase_ == Phase::kMessage; }
  [[nodiscard]] std::uint8_t data() const; // the lines, in an input phase
  // The computer's acknowledgement, with this on the lines in an output phase.
  void acknowledge(std::uint8_t value, std::int64_t time);

  void run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const { return next_event_; }

  void sync_state(emu::StateArchive& archive);

private:
  enum class Phase : std::uint8_t { kFree, kCommand, kRead, kWrite, kStatus, kMessage };

  void enter(Phase phase, int length, std::int64_t time, std::int64_t delay);
  void request_after(std::int64_t time, std::int64_t delay);
  void execute(std::int64_t time);
  void finish_block(std::int64_t time);
  void finish(std::int64_t time, std::int64_t delay);
  void fail(std::uint8_t error, std::int64_t time);
  [[nodiscard]] std::int64_t seek(); // moves the heads to the block's track, and gives the time it takes
  bool read_block();
  bool write_block();
  bool format(std::uint32_t blocks);
  [[nodiscard]] std::uint32_t disk_blocks() const;

  static constexpr std::size_t kCheckBytes = 4;

  std::int64_t second_;
  std::size_t sector_;
  int per_track_;
  DiskImage* disk_ = nullptr;

  Phase phase_ = Phase::kFree;
  bool request_ = false;
  std::int64_t next_event_ = INT64_MAX;
  std::array<std::uint8_t, 6> command_{};
  std::array<std::uint8_t, 512 + kCheckBytes> buffer_{}; // a sector, and its check bytes
  std::array<std::uint8_t, 8> drive_{};                  // the drive's shape, as the computer gave it
  std::array<std::uint8_t, 4> sense_{};
  std::int32_t position_ = 0;
  std::int32_t length_ = 0;
  std::uint32_t block_ = 0;
  std::int32_t blocks_left_ = 0;
  std::int32_t cylinder_ = 0;
  std::uint8_t status_ = 0;
};

} // namespace vitrine::devices
