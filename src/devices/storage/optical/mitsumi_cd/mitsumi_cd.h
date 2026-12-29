// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/bus/isa/mcd.{h,cpp}, copyright-holders Carl

#pragma once

#include "devices/storage/optical/cd_image/cd_image.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Mitsumi's CD-ROM drives of 1990 to 1994 (CRMC-LU005S, CRMC-FX001) on their own interface: two ports, commands of a
// byte with their parameters after it, data through the port or by DMA of 16 bits.
//
// Time is in microseconds. The machine calls run_to() up to next_event(), and before each access.
class MitsumiCd {
public:
  static constexpr std::int64_t kNever = INT64_MAX;
  static constexpr int kSamplesPerFrame = 588;

  void reset(std::int64_t time);
  // The disc, or nothing. `restored` is with a state, which brings the rest.
  void insert(const optical::CdImage* disc, bool restored);

  void run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const { return event_; }

  // Port 0 is the data and the command, port 1 the flags and the reset.
  std::uint8_t read(int port, std::int64_t time);
  void write(int port, std::uint8_t value, std::int64_t time);
  [[nodiscard]] std::uint8_t peek_flags() const;
  std::uint16_t dma_read(std::int64_t time);

  [[nodiscard]] bool interrupt() const { return interrupt_; }
  [[nodiscard]] bool data_request() const { return dma_ && has_data(); }

  // A frame of a track that plays: 588 pairs of samples, from audio_start() on. Empty while none does.
  [[nodiscard]] std::span<const std::int16_t> audio() const {
    return playing_ ? std::span<const std::int16_t>(sound_) : std::span<const std::int16_t>{};
  }
  [[nodiscard]] std::int64_t audio_start() const { return frame_start_; }
  [[nodiscard]] std::uint32_t audio_frames() const { return frames_; }
  [[nodiscard]] bool busy() const { return playing_ || reading_; }

  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] bool has_data() const { return data_ready_ && taken_ < length_; }
  [[nodiscard]] std::uint8_t status() const;
  void execute(std::uint8_t command);
  void parameter(std::uint8_t value, std::int64_t time);
  void configure(std::uint8_t value);
  void start_read(std::int64_t time);
  void read_sector(std::int64_t time);
  void read_sound(std::int64_t time);
  void sector_taken(std::int64_t time);
  void stop();
  void answer(std::span<const std::uint8_t> bytes);
  void answer_information();
  void answer_position();
  [[nodiscard]] std::int64_t seek_time(std::int32_t from, std::int32_t to) const;

  const optical::CdImage* disc_ = nullptr;
  std::int64_t event_ = kNever;

  std::uint8_t command_ = 0;
  int parameters_ = 0; // still to come
  std::array<std::uint8_t, 6> given_{};
  int given_count_ = 0;
  std::array<std::uint8_t, 12> answer_{};
  int answer_length_ = 0;
  int answer_place_ = 0;

  std::uint8_t mode_ = 0;
  std::uint8_t enabled_ = 0; // the interrupts
  bool dma_ = false;
  std::uint16_t transfer_ = 0x7FF; // one less than a sector's bytes
  bool changed_ = true;
  bool interrupt_ = false;

  std::int32_t place_ = 0; // the next sector
  std::int32_t end_ = 0;   // of the track that plays
  std::int32_t left_ = 0;  // sectors to read
  bool fast_ = false;
  bool reading_ = false;
  bool playing_ = false;
  bool data_ready_ = false;
  bool first_ = false;           // sector of a read
  std::int64_t sector_time_ = 0; // when the last sector had come
  int length_ = 0;
  int taken_ = 0;
  int list_place_ = 0; // in the table of contents
  std::array<std::uint8_t, optical::kRawSectorBytes> sector_{};
  std::array<std::int16_t, kSamplesPerFrame * std::size_t{2}> sound_{};
  std::int64_t frame_start_ = 0;
  std::uint32_t frames_ = 0;
};

} // namespace vitrine::devices
