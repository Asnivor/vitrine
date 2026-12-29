// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: neocd_libretro @ b1e04c738c src/cdromcontroller.cpp (LGPL-3.0; its files name no authors)

#pragma once

#include "devices/storage/optical/cd_image/cd_image.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::cores::neogeocd {

// The Neo Geo CD's drive with the processor that runs it, by what it does: ten nibbles of a command come in and ten of
// its state go out in turn. It is of the same kind as the Mega-CD's, with commands of its own and another sum.
class Drive {
public:
  using Disc = devices::optical::CdImage;
  using Nibbles = std::array<std::uint8_t, 10>;
  static constexpr int kSamples = 588; // of a sector

  void power_on();
  // Another disc, or none: someone opens the lid and closes it. A disc that was in already when a state is loaded
  // doesn't start anew.
  void insert(const Disc* disc, bool restored);

  void command(const Nibbles& nibbles);
  [[nodiscard]] const Nibbles& status() const { return status_; }
  [[nodiscard]] bool open() const { return state_ == kTrayOpen; }
  void stop();

  // One period of its talk with the console, a sector long while the disc turns under the head.
  void tick();
  [[nodiscard]] bool playing() const { return state_ == kPlaying; }
  [[nodiscard]] bool reading_data() const { return state_ == kPlaying && data_; }
  // The data sector that the head passes since the last tick, or none.
  [[nodiscard]] bool has_sector() const { return has_sector_; }
  [[nodiscard]] std::span<const std::uint8_t, devices::optical::kRawSectorBytes> sector() const { return sector_; }

  // The next of 44100 in a second.
  struct Sample {
    int left = 0;
    int right = 0;
  };
  Sample sample();
  [[nodiscard]] bool silent() const { return state_ != kPlaying || data_; }

  void sync_state(emu::StateArchive& archive);

private:
  enum State : std::uint8_t {
    kIdle = 0,
    kPlaying = 1,
    kSeeking = 2,
    kPaused = 4,
    kReady = 9, // stopped, and the table of contents is read
    kNoDisc = 11,
    kLeadOut = 12,
    kTrayOpen = 14,
  };

  void find_track();
  void advance();
  void seek(std::int32_t target);
  void scan(int sectors);
  void report(const Nibbles& nibbles);
  [[nodiscard]] int track_index(int index) const;
  void put(int kind, std::array<int, 3> pairs, int last);
  void put_checksum();

  const Disc* disc_ = nullptr;
  Nibbles status_{};
  State state_ = kIdle;
  State then_ = kPlaying; // after seeking
  bool data_ = false;     // the track under the head
  bool started_ = false;  // the console has been on for a moment
  int wait_ = 0;          // for the head, the lid, or the table of contents
  std::int32_t lba_ = 0;
  int sample_ = 0;      // of the sector
  bool loaded_ = false; // sound_ is the sector's
  bool has_sector_ = false;
  std::array<std::uint8_t, devices::optical::kRawSectorBytes> sector_{};
  std::array<std::uint8_t, devices::optical::kRawSectorBytes> sound_{};
};

} // namespace vitrine::cores::neogeocd
