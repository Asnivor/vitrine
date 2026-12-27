// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Hitachi's HD63463 hard disk controller on a 16-bit bus, with ST-506 drives (README.md). Times are in its own clocks.
class Hd63463 {
public:
  // A drive, lent by the machine. Sectors are counted from 0; the first byte of a pair is the bus's high one.
  class Disk {
  public:
    static constexpr std::size_t kMostBytes = 4096;
    virtual ~Disk() = default;
    [[nodiscard]] virtual int cylinders() const = 0;
    [[nodiscard]] virtual int heads() const = 0;
    [[nodiscard]] virtual int sectors() const = 0;
    [[nodiscard]] virtual int sector_bytes() const = 0;
    virtual void read(int cylinder, int head, int sector, std::span<std::uint8_t> data) = 0;
    virtual void write(int cylinder, int head, int sector, std::span<const std::uint8_t> data) = 0;
  };

  static constexpr int kUnits = 4;
  // The status register.
  enum Status : std::uint8_t {
    kBusy = 0x80,
    kParametersRejected = 0x40,
    kCommandEnd = 0x20,
    kSeekEnd = 0x10,
    kDriveError = 0x08,
    kAbnormalEnd = 0x04,
    kPolling = 0x02
  };
  // The error codes, in a command's result.
  enum Error : std::uint8_t {
    kNone = 0x00,
    kAborted = 0x04,
    kInvalidCommand = 0x08,
    kNotInitialised = 0x10,
    kRejectedTest = 0x14,
    kNotReady = 0x20,
    kInvalidCylinder = 0x2C,
    kOverrun = 0x38,
    kInvalidHead = 0x3C,
    kNotHit = 0x50,
    kTimeOver = 0x58
  };

  explicit Hd63463(std::int64_t clocks_per_second);

  void connect(int unit, Disk* disk) { disks_[static_cast<std::size_t>(unit)] = disk; }
  void reset();
  void run_to(std::int64_t clock);

  [[nodiscard]] std::uint8_t status() const { return status_; }
  void command(std::uint8_t code, std::int64_t clock);
  // The data transfer register, as the CPU reaches it and as a DMA controller does.
  std::uint16_t read_data();
  void write_data(std::uint16_t value);
  std::uint16_t read_dma(std::int64_t clock);
  void write_dma(std::uint16_t value, std::int64_t clock);

  [[nodiscard]] bool interrupt() const;
  [[nodiscard]] bool data_request() const { return request_; }
  [[nodiscard]] bool active() const { return (status_ & (kBusy | kPolling)) == kBusy; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kBufferBytes = 256;
  static constexpr std::int64_t kNever = INT64_MAX;

  enum class Phase : std::uint8_t {
    Idle,
    Begin,       // the command has been given
    Settle,      // a seek's pulses, or the arm's own time with them
    Sector,      // the wanted sector comes round
    Piece,       // 256 bytes of it have passed
    Track,       // the whole track has passed: Read ID and Write Format
    Drain,       // the last of the data waits for the host
    End
  };

  // What Specify set.
  struct Mode {
    std::uint8_t mode1 = 0;
    std::uint8_t step_low = 0;
    std::uint8_t units = 0;
    std::uint8_t step_high = 0;
    int last_cylinder = 0;
    int last_head = 0;
    int last_sector = 0;
    int time_over = 1;
    int bytes = 256;
  };

  [[nodiscard]] Disk* disk() const { return disks_[unit_ & 3]; }
  [[nodiscard]] int word(std::size_t at) const { return parameters_[at] << 8 | parameters_[at + 1]; }
  void begin();
  void specify();
  void seek(int cylinder);
  void start_access();
  void start_track();
  void sector_start();
  void piece_done();
  void track_done();
  void next_sector();
  void wait_for_sector();
  void end(int error = kNone, int bits = kCommandEnd);
  void at(Phase phase, std::int64_t clocks) {
    phase_ = phase;
    event_ = now_ + clocks;
  }
  void update_request();
  [[nodiscard]] bool dma() const { return (mode_.mode1 & 0x80) != 0; }
  [[nodiscard]] std::int64_t milliseconds(std::int64_t count) const { return clocks_per_second_ * count / 1000; }
  [[nodiscard]] std::int64_t turn() const { return clocks_per_second_ / 60; } // 3600 rpm

  std::int64_t clocks_per_second_;
  std::array<Disk*, kUnits> disks_{};

  std::uint8_t status_ = 0;
  std::uint8_t command_ = 0;
  std::array<std::uint8_t, 16> parameters_{};
  std::array<std::uint8_t, 2 * kBufferBytes> buffers_{};
  std::array<std::uint8_t, Disk::kMostBytes> sector_{};
  std::uint16_t pointer_ = 0;
  bool buffers_open_ = false;
  bool initialised_ = false;
  Mode mode_;

  Phase phase_ = Phase::Idle;
  std::int64_t event_ = kNever;
  std::int64_t now_ = 0;
  std::uint8_t error_ = 0;
  std::uint8_t end_bits_ = 0;

  std::uint8_t unit_ = 0;
  std::array<int, kUnits> cylinder_{};
  std::array<std::int64_t, kUnits> seek_end_{}; // when the arm arrives, for Polling; 0 when it isn't moving
  std::uint8_t valid_units_ = 0;

  // A disk access: the ID it looks for, and how far it is.
  int logical_cylinder_ = 0;
  int logical_head_ = 0;
  int physical_head_ = 0;
  int wanted_ = 0;
  int count_ = 0;
  int piece_ = 0;
  // The two buffers take turns: how many are full, the one the disk's side uses, and the host's place.
  int full_ = 0;
  int disk_buffer_ = 0;
  int host_buffer_ = 0;
  int host_place_ = 0;
  int pieces_to_give_ = 0; // still to ask the host for
  bool to_disk_ = false;
  bool request_ = false;
};

} // namespace vitrine::devices
