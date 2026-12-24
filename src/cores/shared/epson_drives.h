// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Epson's floppy drives with a processor of their own, the TF-20 (two of 5.25") and the PF-10, as the HX-20, PX-8 and
// PX-4 see them: messages over their serial line, each with a function's number and a text. This carries the messages
// out on the disks. The drives' own program isn't run: how long a function takes is an estimate.
//   0D reset    77 read a record    78 write a record    79 write what is waiting
// A disk has 40 tracks of two sides with 16 sectors of 256 bytes, which CP/M sees as 64 records of 128 to a track.
// Written from F. J. Kraan's description of the protocol (electrickery.nl) and from what the PX-8's ROM sends.

#pragma once

#include "cores/shared/disk_station.h"

#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores {

class EpsonDrives final : public DiskDrives {
public:
  static constexpr std::uint8_t kDevice = 0x31; // the first unit's address on the line
  static constexpr std::size_t kRecord = 128;

  // `message_ms`: how long a message and its answer take on the line, for a machine that sends them whole.
  explicit EpsonDrives(int clock_hz, int message_ms = 0);

  // Carries out a function at `now`. The reply's text, whose last byte is the result: 0 is good.
  [[nodiscard]] std::span<const std::uint8_t> execute(std::uint8_t function, std::span<const std::uint8_t> text,
                                                      std::int64_t now);
  // When the reply to the last function begins.
  [[nodiscard]] std::int64_t reply_time() const { return reply_time_; }

  // Once a frame or more often: the motors stop some time after the last function.
  void run_to(std::int64_t now);
  void reset();
  [[nodiscard]] bool busy() const override { return now_ < reply_time_; }

  void sync_state(emu::StateArchive& archive);

private:
  struct Place {
    std::size_t drive;
    int track;
    int side;
    int sector;         // from 1
    std::size_t offset; // of the record in the sector
  };
  enum Result : std::uint8_t {
    kGood = 0x00,
    kReadError = 0xFA,
    kWriteError = 0xFB,
    kNotReady = 0xFC,
    kProtected = 0xFD
  };

  [[nodiscard]] Result find(std::span<const std::uint8_t> text, Place& place) const;
  void go_to(const Place& place);
  Result read(std::span<const std::uint8_t> text);
  Result write(std::span<const std::uint8_t> text);

  const int clock_hz_;
  const int message_ms_;
  std::vector<std::uint8_t> reply_;
  std::int64_t now_ = 0;
  std::int64_t reply_time_ = 0;
  std::int64_t last_place_ = -1; // the side of the track the head was last on
};

} // namespace vitrine::cores
