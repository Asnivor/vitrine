// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/optical/cd_image/cd_image.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// A CD-ROM drive on an IDE cable, alone on it as its master: the packet interface of SFF-8020i (ATAPI), by programmed
// transfers of 16 bits, and the MMC commands that DOS and Windows drivers use, audio discs included. Written from
// SFF-8020i revision 2.6 and the MMC standard (X3.304).
//
// Times are the machine's, in microseconds. The disc turns at four times the speed of an audio disc for data.
class AtapiDrive {
public:
  static constexpr std::int64_t kNever = INT64_MAX;
  static constexpr int kSamplesPerFrame = 588; // stereo pairs in a 1/75 s

  AtapiDrive() { reset(); }

  // The disc has been changed, or taken out.
  void insert(const optical::CdImage* disc);
  // The same disc after a state was loaded.
  void reattach(const optical::CdImage* disc) { disc_ = disc; }
  void reset();

  // The command block's registers by their low three bits, and the data register.
  std::uint8_t read(int reg, std::int64_t time);
  void write(int reg, std::uint8_t value, std::int64_t time);
  std::uint16_t read_data(std::int64_t time);
  void write_data(std::uint16_t value, std::int64_t time);
  // The control block's.
  [[nodiscard]] std::uint8_t alternate_status() const { return status(); }
  void write_control(std::uint8_t value);

  void run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const { return event_ < audio_event_ ? event_ : audio_event_; }
  [[nodiscard]] bool interrupt() const { return interrupt_ && (control_ & 0x02) == 0; }
  [[nodiscard]] bool busy() const { return phase_ != Phase::kIdle || playing_; }

  // The audio output: the 1/75 s that began at audio_start(), as pairs of samples, or nothing when no disc is playing.
  // audio_frames() changes with each.
  [[nodiscard]] std::span<const std::int16_t> audio() const;
  [[nodiscard]] std::int64_t audio_start() const { return audio_start_; }
  [[nodiscard]] std::uint32_t audio_frames() const { return audio_frames_; }

  void sync_state(emu::StateArchive& archive);

private:
  enum class Phase : std::uint8_t { kIdle, kCommand, kPacket, kWorking, kSending, kReceiving, kEnding };
  static constexpr std::size_t kPacketBytes = 12;
  static constexpr std::size_t kBufferBytes = optical::kRawSectorBytes + 8;

  [[nodiscard]] bool selected() const { return (head_ & 0x10) == 0; }
  [[nodiscard]] std::uint8_t status() const;
  void put_signature();
  void start_command(std::uint8_t command, std::int64_t time);
  void end_command();
  void finish(bool failed);
  void fail(int key, int code, int qualifier = 0);

  void execute(std::int64_t time);
  // The answer is in the buffer: as much of it as the system wants goes out after `delay`.
  void answer(std::size_t bytes, std::size_t wanted, std::int64_t time);
  void offer();
  void start_reading(std::int32_t address, std::int32_t sectors, int fields, std::int64_t time);
  void load_sector(std::int64_t time);
  [[nodiscard]] bool check_disc(bool attention = true);
  [[nodiscard]] std::int64_t seek_time(std::int32_t address);

  void play(std::int32_t from, std::int32_t to, std::int64_t time);
  void stop_audio();
  void load_audio();

  void identify();
  [[nodiscard]] std::size_t inquiry();
  [[nodiscard]] std::size_t contents();
  [[nodiscard]] std::size_t position();
  [[nodiscard]] std::size_t mode_page(int page, std::size_t at);
  [[nodiscard]] std::size_t mode_pages();
  void take_mode_pages();
  void put_address(std::size_t at, std::int32_t address, bool as_time);

  const optical::CdImage* disc_ = nullptr;
  std::uint8_t error_ = 1;
  std::uint8_t features_ = 0;
  std::uint8_t reason_ = 1; // the sector count's place: why it interrupts
  std::uint8_t sector_ = 1;
  std::uint8_t count_low_ = 0x14, count_high_ = 0xEB; // the cylinder's place: how many bytes at once
  std::uint8_t head_ = 0;
  std::uint8_t control_ = 0;
  std::uint8_t command_ = 0;
  Phase phase_ = Phase::kIdle;
  bool ready_ = false; // not until the first command after a reset
  bool data_request_ = false;
  bool failed_ = false;
  bool interrupt_ = false;
  std::array<std::uint8_t, kPacketBytes> packet_{};
  std::array<std::uint8_t, kBufferBytes> buffer_{};
  std::uint32_t position_ = 0; // in the buffer
  std::uint32_t block_ = 0;    // where the bytes of this turn end
  std::uint32_t filled_ = 0;   // and all of them
  std::int64_t event_ = kNever;

  std::uint8_t sense_ = 0, sense_code_ = 0, sense_qualifier_ = 0;
  bool attention_ = true;    // the disc has been changed, or the drive reset
  std::int32_t address_ = 0; // of the next sector
  std::int32_t left_ = 0;    // sectors of the command still to come
  std::uint8_t fields_ = 0;  // what of each: the byte 9 of READ CD, or 0 for its data alone
  std::int64_t media_time_ = 0;

  bool playing_ = false;
  bool paused_ = false;
  std::uint8_t audio_status_ = 0x15;
  std::int32_t play_address_ = 0, play_end_ = 0;
  std::int64_t audio_event_ = kNever;
  std::int64_t audio_start_ = 0;
  std::uint32_t audio_frames_ = 0;
  std::array<std::int16_t, kSamplesPerFrame * 2> samples_{};
  std::array<std::uint8_t, 4> ports_{1, 0xFF, 2, 0xFF}; // which channel each output takes, and how loud
};

} // namespace vitrine::devices
