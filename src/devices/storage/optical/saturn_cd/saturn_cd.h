// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2025 StrikerX3 and Ymir contributors
// Derived from: Ymir @ d82da4045e libs/ymir-core/src/ymir/hw/cdblock/{cdblock.cpp,cdblock_partition_manager.cpp},
//   include/ymir/hw/cdblock/
// Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

#include "common/least.h"
#include "devices/storage/optical/cd_image/cd_image.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <utility>
#include <vector>

namespace vitrine::devices::optical {

// The Saturn's CD block: a drive of double speed with a computer of its own, which keeps 200 sectors in 24 heaps, sorts
// them there by filters and knows the disc's directories. Here are its commands as the console sees them; its own
// program (an SH-1's) isn't run.
class SaturnCd {
public:
  // Its time: a third of its 20 MHz clock's cycle, which has whole numbers for 60, 75 and 150 a second.
  static constexpr std::int64_t kClockHz = 60'000'000;
  static constexpr std::size_t kSectors = 200, kHeaps = 24;

  void reset(bool hard, std::int64_t now);
  // The disc in it, or none. `restored` when a state brings back the one that was there.
  void set_disc(const CdImage* disc, bool restored = false);
  void set_tray(bool open);

  // Offsets of 16 bits from 25890000h, even.
  [[nodiscard]] std::uint16_t read(std::uint32_t offset, std::int64_t now);
  void write(std::uint32_t offset, std::uint16_t value, std::int64_t now);

  void run_to(std::int64_t now);
  [[nodiscard]] std::int64_t next_event() const { return least(command_due_, drive_due_, selectors_due_, unread_due_); }

  // Whether it has asked for the console's attention since the last question.
  bool take_interrupt() { return std::exchange(raised_, false); }
  // One of 44,100 pairs of samples a second, of the CD's music; silence when there is none.
  std::pair<std::int16_t, std::int16_t> take_sample();
  [[nodiscard]] bool busy() const { return (status_ & 15) == kPlay || (status_ & 15) == kSeek; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();
  static constexpr std::uint8_t kNowhere = 0xFF;
  static constexpr std::uint32_t kNoAddress = 0xFF'FFFF;

  enum Status : std::uint8_t {
    kBusy = 0,
    kPause = 1,
    kStandby = 2,
    kPlay = 3,
    kSeek = 4,
    kScan = 5,
    kOpen = 6,
    kNoDisc = 7,
    kFailed = 9,
    kPeriodic = 0x20,
    kTransfers = 0x40,
    kWait = 0x80,
    kReject = 0xFF,
  };
  enum Flag : std::uint16_t {
    kDone = 0x0001,
    kDataReady = 0x0002,
    kSectorStored = 0x0004,
    kFull = 0x0008,
    kPlayEnded = 0x0010,
    kDiscChanged = 0x0020,
    kSelected = 0x0040,
    kTransferred = 0x0080,
    kCopied = 0x0100,
    kFilesDone = 0x0200,
    kSubcode = 0x0400,
    kMpeg = 0x0800,
    kMpegStatus = 0x2000,
    kAllFlags = 0x3FFF,
  };
  enum class Transfer : std::uint8_t { None, Contents, Get, GetAndDelete, Put, Files, Subcode };

  struct Sector {
    std::array<std::uint8_t, kRawSectorBytes> data;
    std::uint16_t size;
    std::uint32_t address;
    std::uint8_t file, channel, mode, coding;
  };
  struct Filter {
    std::uint32_t start = 0, count = 0;
    std::uint8_t mode = 0, file = 0, channel = 0;
    std::uint8_t mode_mask = 0, mode_value = 0, coding_mask = 0, coding_value = 0;
    std::uint8_t pass = kNowhere, fail = kNowhere;
    void clear_conditions();
    [[nodiscard]] bool takes(const Sector& sector) const;
  };
  struct File {
    std::uint32_t address = kNoAddress, size = 0;
    std::uint8_t unit = 0, gap = 0, number = 0, attributes = 0;
  };

  void execute();
  void selector_command(unsigned command);
  void reset_selectors();
  void heap_command(unsigned command);
  void file_command(unsigned command);
  void raise(unsigned flags);
  void answer(unsigned first, unsigned second, unsigned third, unsigned fourth);
  void report() { report(status()); }
  void report(std::uint8_t status);
  [[nodiscard]] std::uint8_t status(bool as_it_is = false) const;

  // The drive.
  void step_drive();
  void play_on();
  void store(Sector& sector);
  void play_sound(const Sector& sector, bool quieter);
  void end_play();
  void nowhere();
  void stand_at(std::uint32_t address);
  void stop_at(std::uint8_t status);
  bool begin_play(std::uint32_t from, std::uint32_t to, unsigned repeats);
  void seek_to(std::uint32_t address);
  void go_on();
  void seek_command(std::uint32_t where);
  [[nodiscard]] std::uint32_t track_start(int track) const;
  [[nodiscard]] std::uint32_t track_last(int track) const;
  [[nodiscard]] std::uint32_t disc_end() const;
  [[nodiscard]] int last_track() const;

  // The heaps.
  [[nodiscard]] std::size_t free_sectors() const { return free_.size() - reserved_; }
  void clear_heaps();
  void clear_heap(std::size_t heap);
  void remove(std::size_t heap, std::size_t first, std::size_t count);
  void append(std::size_t heap, const Sector& sector);
  // The sectors that a command means: false, and its answer is given, if there are none.
  bool choose(std::size_t heap, std::size_t& first, std::size_t& count);
  [[nodiscard]] std::size_t length_of(const Sector& sector) const;
  void copy_sectors(bool move);
  void reset_filters();
  void disconnect(std::uint8_t filter);

  // The host's transfers.
  void begin_transfer(Transfer kind, std::size_t words);
  void load_sector();
  void fill_queue();
  void advance_queue();
  std::uint16_t read_word();
  void write_word(std::uint16_t value);
  void end_transfer();
  void put_contents();
  bool put_subcode(unsigned kind);
  void get_sectors(bool and_delete);

  // The disc's files.
  bool read_directory(std::uint32_t address, std::uint32_t size);
  bool change_directory(std::uint32_t file);
  bool play_file(std::uint32_t file, std::uint32_t offset, std::uint8_t filter);

  void check_state() const;

  const CdImage* disc_ = nullptr;

  std::array<std::uint16_t, 4> commands_{}, answers_{};
  std::uint16_t flags_ = 0, mask_ = 0;
  bool raised_ = false, reports_ = false, awaits_reading_ = false;
  std::int64_t command_due_ = 0, drive_due_ = 0;
  std::int64_t selectors_due_ = kNever; // when it has done with resetting its selectors
  std::int64_t unread_due_ = kNever;    // when it says that the drive reads no data, as it seeks
  bool seeks_ = false;                  // the command began a seek
  std::uint8_t selectors_reset_ = 0;    // which of them

  std::uint8_t status_ = kPause;
  std::uint8_t position_flags_ = 15, repeats_ = 15, control_ = 0xFF, track_ = 0xFF, index_ = 0xFF;
  std::uint32_t address_ = kNoAddress;
  std::int64_t period_ = 1;
  std::uint32_t from_ = 0, to_ = 0, first_ = 0, last_ = 0;
  std::uint8_t repeat_mode_ = 0, most_repeats_ = 0;
  std::uint8_t full_for_ = 0; // reports since it found no room for a sector
  bool plays_file_ = false, full_ = false, ended_ = false, backwards_ = false;
  std::uint8_t scan_count_ = 0, seek_ticks_ = 0, busy_for_ = 0, speed_ = 1;
  std::uint8_t disc_checked_ = 0, mpeg_checked_ = 0;

  std::vector<Sector> sectors_ = std::vector<Sector>(kSectors);
  std::array<std::vector<std::uint8_t>, kHeaps> heaps_;
  std::vector<std::uint8_t> free_;
  std::size_t reserved_ = 0;
  std::array<Filter, kHeaps> filters_{};
  std::uint8_t drive_to_ = kNowhere, last_heap_ = kNowhere;
  std::uint32_t measured_ = 0;
  struct {
    std::uint16_t place = 0;
    std::uint8_t heap = 0;
    std::uint32_t address = 0;
  } found_;
  std::uint16_t get_length_ = 2048, put_length_ = 2048;

  Transfer transfer_ = Transfer::None;
  std::uint32_t at_ = 0, length_ = 0, moved_ = kNoAddress;
  std::array<std::uint16_t, kRawSectorBytes / 2> buffer_{};
  std::uint32_t buffer_at_ = 0;
  std::array<std::uint16_t, 6> queue_{};
  std::uint8_t queue_in_ = 0, queue_out_ = 0;
  std::uint32_t transfer_heap_ = 0, transfer_sector_ = 0, delete_from_ = 0, delete_count_ = 0;
  std::uint32_t sector_length_ = 0;    // of the one in the buffer
  std::vector<std::uint8_t> incoming_; // sectors on their way in, which are in no heap yet
  std::uint32_t incoming_at_ = 0;
  std::uint32_t subcode_address_ = 0;
  std::uint8_t subcode_group_ = 0;

  std::vector<File> files_; // the first two are the directory itself and the one above
  std::uint32_t files_from_ = 2;

  static constexpr std::size_t kMusic = 588 * 8;
  std::array<std::int16_t, kMusic * 2> music_{};
  std::uint32_t music_in_ = 0, music_count_ = 0;
};

} // namespace vitrine::devices::optical
