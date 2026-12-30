// SPDX-License-Identifier: GPL-3.0-or-later AND ISC AND MIT
// Copyright (C) 2026 Vitrine contributors
// Derived from: ares @ 620acad1fa ares/md/mcd/cdd.cpp, Copyright (c) 2004-2025 ares team, Near et al
// Derived from: krikzz/mega-ed-pub @ 80708bec1c fpga/mapper/lib_mcd/cdd.sv (the fader), Copyright (c) 2026 krikzz

#pragma once

#include "devices/storage/optical/cd_image/cd_image.h"
#include "devices/storage/optical/laserdisc/disc_head.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <utility>

namespace vitrine::cores::megadrive {

// The Mega-CD's drive with the 4-bit processor that runs it, by what it does: ten nibbles of a command come in, ten of
// its state go out, 75 times in a second, and it plays the disc's sound through a fader.
class CdDrive final : public devices::optical::DiscHead {
public:
  using Disc = devices::optical::CdImage;
  using Nibbles = std::array<std::uint8_t, 10>;
  static constexpr int kSamples = 588; // of a sector

  void power_on();
  // Another disc, or none. A disc that was in already when a state is loaded doesn't start anew.
  void insert(const Disc* disc, bool restored);

  // The last nibble's arrival sends the command.
  void command(const Nibbles& nibbles);
  [[nodiscard]] const Nibbles& status() const { return status_; }

  // A 75th of a second: true if the state has changed, for the interrupt.
  bool tick();
  // The data sector that the head passes since the last tick, or none.
  [[nodiscard]] bool has_sector() const { return has_sector_; }
  [[nodiscard]] std::span<const std::uint8_t, devices::optical::kRawSectorBytes> sector() const { return sector_; }
  // The subcode that came with it, eight channels to a byte; false if the head stands.
  [[nodiscard]] bool has_subcode() const { return has_subcode_; }
  [[nodiscard]] const std::array<std::uint8_t, 96>& subcode() const { return subcode_; }

  // The next of 44100 in a second.
  Sample sample() override;
  // There is no sound to come: samples would all be nothing.
  [[nodiscard]] bool silent() const override { return !plays_sound() && fade_ == fade_to_; }

  // The fader: 0 to 1024, a step for each sample.
  void set_fade(int level);
  [[nodiscard]] bool fading() const { return fade_ != fade_to_; }
  // The track under the head isn't sound, or none is read.
  [[nodiscard]] bool mute() const { return !plays_sound(); }

  // ---- for the LaserActive's player, which works the same head another way ----
  [[nodiscard]] const Disc* disc() const override { return disc_; }
  [[nodiscard]] std::int32_t place() const override { return lba_; }
  [[nodiscard]] int track_number() const override;
  [[nodiscard]] bool on_data() const override { return data_; }
  [[nodiscard]] bool seeking() const override { return state_ == kSeeking; }
  [[nodiscard]] bool playing() const override { return state_ == kPlaying; }
  void halt() override;
  void hold(bool paused) override;
  void go_to(std::int32_t lba, bool paused, int ticks) override;
  void set_pace(int step, int repeats, std::int32_t first) override;
  void set_stop(std::int32_t lba) override { stop_ = lba; }
  [[nodiscard]] bool take_stop() override { return std::exchange(at_stop_, false); }
  [[nodiscard]] bool take_passed() override { return std::exchange(passed_, false); }

  void sync_state(emu::StateArchive& archive);

private:
  enum State : std::uint8_t {
    kStopped = 0,
    kPlaying = 1,
    kSeeking = 2,
    kPaused = 4,
    kChecksumError = 6,
    kCommandError = 7,
    kReadingContents = 9,
    kNoDisc = 11,
    kLeadOut = 12,
  };

  [[nodiscard]] bool plays_sound() const { return state_ == kPlaying && !data_; }
  void find_track();
  void advance();
  void seek(const Nibbles& nibbles, State then);
  void move_to(std::int32_t target, State then);
  void report(int kind, const Nibbles& nibbles);
  void put(int kind, std::array<int, 3> pairs, int last);
  void put_checksum();
  void read_subcode();

  const Disc* disc_ = nullptr;
  Nibbles status_{};
  State state_ = kNoDisc;
  State then_ = kPaused; // after seeking
  bool changed_ = false; // the state has to be told
  bool data_ = false;    // the track under the head
  int wait_ = 0;         // for the head, or for the table of contents
  std::int32_t lba_ = 0;
  int sample_ = 0;      // of the sector
  bool loaded_ = false; // sound_ is the sector's
  bool has_sector_ = false;
  bool has_subcode_ = false;
  std::array<std::uint8_t, devices::optical::kRawSectorBytes> sector_{};
  std::array<std::uint8_t, devices::optical::kRawSectorBytes> sound_{};
  std::array<std::uint8_t, 96> subcode_{};
  int step_ = 1;
  int repeats_ = 1;
  int repeated_ = 0;
  std::int32_t first_ = 0;
  bool passed_ = false;
  std::int32_t stop_ = kNoStop;
  bool at_stop_ = false;
  int fade_ = kFull;
  int fade_to_ = kFull;

  static constexpr int kFull = 1024;
};

} // namespace vitrine::cores::megadrive
