// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright 2020 Soji Yamakawa (CaptainYS, http://www.ysflight.com)
// Derived from: Tsugaru @ 778cfd6898 src/towns/cdrom/cdrom.cpp and cdrom.h (the commands and their status bytes)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/optical/cd_image/cd_image.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <memory>
#include <span>

namespace vitrine::cores::fmtowns {

// The CD-ROM drive and its controller (ports 4C0h to 4C6h). A command has eight parameters and answers with groups of
// four status bytes; a sector goes to memory by DMA channel 3, or through a port. The disc turns at one speed: a sector
// passes every 1/75 second, whether the program is ready for it or not.
class CdDrive {
public:
  // `sectors_per_second` is 75, or 150 for a double-speed drive.
  explicit CdDrive(int sectors_per_second) : sectors_per_second_(sectors_per_second) {}

  void reset();
  // A disc put in, or with null taken out.
  void insert(std::shared_ptr<const devices::optical::CdImage> disc);
  // The disc a state had, before the state is read.
  void set_disc(std::shared_ptr<const devices::optical::CdImage> disc) { disc_ = std::move(disc); }

  [[nodiscard]] std::uint8_t read(int port, std::int64_t time);
  void write(int port, std::uint8_t value, std::int64_t time);

  [[nodiscard]] std::int64_t next_event() const { return event_ == Event::None ? INT64_MAX : event_time_; }
  void run_to(std::int64_t time);
  [[nodiscard]] bool interrupt() const { return interrupt_; }

  // A sector stands ready for the DMA controller. The one who takes it says so.
  [[nodiscard]] bool sector_waiting() const { return sector_waiting_; }
  [[nodiscard]] std::span<const std::uint8_t> sector() const {
    return std::span(sector_).first(static_cast<std::size_t>(sector_bytes_));
  }
  void sector_taken(std::int64_t time);

  // Its audio, in 256ths of the disc's own level for each side. Time runs in the synth's clocks from `frame_start`,
  // `ticks_per_clock` master ticks each.
  void play_to(std::int64_t time, devices::StereoSynth& synth, std::int64_t frame_start, std::int64_t ticks_per_clock,
               int left_gain, int right_gain);

  [[nodiscard]] bool active(std::int64_t time) const { return playing() || time < busy_until_; }
  [[nodiscard]] bool playing() const { return audio_ == Audio::Playing; }
  [[nodiscard]] std::int32_t position() const { return position_; }

  void sync_state(emu::StateArchive& archive);

private:
  enum class Event : std::uint8_t { None, Execute, SeekDone, SectorIn, DataLost, TransferDone, StopDone };
  enum class Audio : std::uint8_t { Idle, Playing, Paused };
  static constexpr std::size_t kParameters = 8;
  static constexpr std::size_t kMaxStatus = 1024;

  void schedule(Event event, std::int64_t time);
  void execute(std::int64_t time);
  void start_read(std::int64_t time);
  void sector_in(std::int64_t time);
  void read_sector();
  void end_transfer(std::int64_t time);
  void start_audio(std::int64_t time);
  void push(int first, int second = 0, int third = 0, int fourth = 0);
  void clear_status() { status_head_ = status_count_ = 0; }
  void push_contents();
  void push_position();
  void push_disc_type();
  void stop_audio();
  // The answers when there is no disc, or a new one. False when the disc is as it was.
  bool push_not_ready();
  void push_state();
  [[nodiscard]] int second_byte() const;
  void raise();
  void raise_if_asked();
  [[nodiscard]] bool wants_status() const { return (command_ & 0x20) != 0; }
  [[nodiscard]] bool wants_interrupt() const { return (command_ & 0x40) != 0; }
  [[nodiscard]] int function() const { return command_ & 0x9F; }
  // The sector number three BCD parameters give, counted from the first track's start.
  [[nodiscard]] std::int32_t sector_parameter(std::size_t first) const;
  [[nodiscard]] std::int64_t seek_time(std::int32_t to) const;

  int sectors_per_second_;
  std::shared_ptr<const devices::optical::CdImage> disc_;
  bool disc_changed_ = false;
  bool repeated_state_ = false; // a second status after the news of a changed disc hasn't been superseded

  bool status_flag_ = false;  // SIRQ
  bool end_flag_ = false;     // DEI
  bool status_enabled_ = false;
  bool end_enabled_ = false;
  bool interrupt_ = false;
  bool port_transfer_ = false; // STSF
  bool dma_transfer_ = false;  // DTSF
  bool ready_ = true;          // DRY: it will take a command

  bool command_waiting_ = false;
  std::uint8_t command_ = 0;
  std::array<std::uint8_t, kParameters> parameters_{};
  std::uint8_t parameter_count_ = 0;
  std::array<std::uint8_t, kMaxStatus> status_{};
  std::uint32_t status_head_ = 0;
  std::uint32_t status_count_ = 0;

  Event event_ = Event::None;
  std::int64_t event_time_ = 0;
  std::int64_t busy_until_ = 0; // for the drive's lamp

  std::int32_t position_ = 0; // the sector under the head
  std::int32_t next_ = 0;
  std::int32_t last_ = 0;
  std::int64_t passes_ = 0; // when the sector being waited for has passed
  std::array<std::uint8_t, devices::optical::kRawSectorBytes> sector_{};
  int sector_bytes_ = 0;
  int sector_position_ = 0;
  bool sector_waiting_ = false;

  Audio audio_ = Audio::Idle;
  std::int32_t audio_first_ = 0;
  std::int32_t audio_last_ = 0;
  bool audio_repeats_ = false;
  std::int64_t audio_starts_ = 0; // when the head has got there
  std::int64_t samples_ = 0;      // 44.1 kHz samples of the machine's time so far
  int sample_ = 0;                // in the sector
  int left_ = 0;
  int right_ = 0;

  // The sector playing, worked out from the image again after a state is read.
  std::int32_t loaded_ = -1;
  std::array<std::uint8_t, devices::optical::kRawSectorBytes> audio_sector_{};
};

} // namespace vitrine::cores::fmtowns
