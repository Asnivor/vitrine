// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/hard_disk/disk_image.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// IBM's Fixed Disk Adapter for the XT, a Xebec 1210, and the boards that copied its registers (Western Digital's
// WD1002A-WX1 among them): two ST-506 drives of 17 sectors a track, driven by six-byte command blocks at ports 320h to
// 323h, with DMA channel 3 and interrupt 5. Written from the adapter's section of IBM's Options and Adapters Technical
// Reference. The board's own ROM is the machine's to map.
//
// Time is in microseconds, given with each call that needs it.
class XtFixedDisk {
public:
  static constexpr std::size_t kDrives = 2;
  static constexpr std::int64_t kNever = INT64_MAX;

  // Port 322h's switches: two bits for each drive's type.
  explicit XtFixedDisk(std::uint8_t switches = 0) : switches_(switches) {}

  void attach(std::size_t drive, DiskImage* disk) { disks_[drive] = disk; }
  void set_switches(std::uint8_t switches) { switches_ = switches; }

  void reset();
  void run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const { return event_; }

  std::uint8_t read(int port, std::int64_t time);
  void write(int port, std::uint8_t value, std::int64_t time);
  [[nodiscard]] std::uint8_t peek(int port) const;

  [[nodiscard]] bool data_request() const { return (mask_ & kDmaEnable) != 0 && phase_ == Phase::kData; }
  [[nodiscard]] bool interrupt() const { return interrupt_ && (mask_ & kInterruptEnable) != 0; }
  std::uint8_t dma_read(std::int64_t time) { return take_data(time); }
  void dma_write(std::uint8_t value, std::int64_t time) { give_data(value, time); }

  // For the drive lights and sounds.
  [[nodiscard]] bool busy() const { return phase_ != Phase::kIdle; }
  [[nodiscard]] std::uint64_t steps_taken() const { return steps_taken_; }

  void sync_state(emu::StateArchive& archive);

private:
  enum class Phase : std::uint8_t { kIdle, kCommand, kBusy, kData, kStatus };
  static constexpr std::uint8_t kDmaEnable = 0x01;
  static constexpr std::uint8_t kInterruptEnable = 0x02;
  static constexpr int kCommandBytes = 6;
  static constexpr int kParameterBytes = 8;

  void execute(std::int64_t time);
  void begin_transfer(std::int64_t time);
  void next_sector();
  void finish_sector(std::int64_t time);
  void send_bytes(int count);
  void offer_bytes(int count, std::int64_t time);
  void finish(std::uint8_t error, bool with_address);
  void finish_at(std::int64_t time);
  std::uint8_t take_data(std::int64_t time);
  void give_data(std::uint8_t value, std::int64_t time);
  bool address_sector(std::uint64_t& sector) const;
  std::int64_t seek_time();
  void format(int tracks);

  std::array<DiskImage*, kDrives> disks_{};
  std::uint8_t switches_;
  std::uint8_t mask_ = 0;
  Phase phase_ = Phase::kIdle;
  std::array<std::uint8_t, kCommandBytes + kParameterBytes> block_{};
  int received_ = 0;
  int expected_ = kCommandBytes;

  // Where the command is: its drive and the disk address it has got to.
  std::size_t drive_ = 0;
  int cylinder_ = 0;
  int head_ = 0;
  int sector_ = 0;
  int sectors_left_ = 0;
  std::array<int, kDrives> arm_{};
  bool writing_ = false;

  std::array<std::uint8_t, DiskImage::kSectorBytes> buffer_{};
  int position_ = 0;
  int length_ = 0;
  bool to_disk_ = false; // the buffer goes to or comes from the disk, not just the computer

  std::array<std::uint8_t, 4> sense_{};
  bool failed_ = false;
  bool pending_finish_ = false;
  bool pending_data_ = false;
  bool interrupt_ = false;
  std::int64_t event_ = kNever;
  std::uint64_t steps_taken_ = 0;
};

} // namespace vitrine::devices
