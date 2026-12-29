// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/optical/cd_image/cd_image.h"

#include <cstdint>

namespace vitrine::devices::optical {

// What a LaserActive's player needs of the drive in the module that it turns the disc for: the head that a CD-ROM
// console's own drive has as well. Places are logical block addresses.
class DiscHead {
public:
  static constexpr std::int32_t kNoStop = -1'000'000;
  struct Sample { // of 44100 in a second
    int left = 0;
    int right = 0;
  };

  virtual ~DiscHead() = default;
  [[nodiscard]] virtual const CdImage* disc() const = 0;
  [[nodiscard]] virtual std::int32_t place() const = 0;
  [[nodiscard]] virtual int track_number() const = 0;
  [[nodiscard]] virtual bool on_data() const = 0;
  [[nodiscard]] virtual bool seeking() const = 0;
  [[nodiscard]] virtual bool playing() const = 0;
  virtual void halt() = 0;
  virtual void hold(bool paused) = 0;
  // `ticks`: how long it takes, or 0 for what a compact disc's drive needs.
  virtual void go_to(std::int32_t lba, bool paused, int ticks) = 0;
  // Each sector comes so many times, then the head goes on by so many. It doesn't go back beyond `first`.
  virtual void set_pace(int step, int repeats, std::int32_t first) = 0;
  // It stands still at this sector, and says so once.
  virtual void set_stop(std::int32_t lba) = 0;
  [[nodiscard]] virtual bool take_stop() = 0;
  // Whether a sector has gone by since the last call.
  [[nodiscard]] virtual bool take_passed() = 0;
  // The next one of the digital sound, and whether nothing is to come of it.
  virtual Sample sample() = 0;
  [[nodiscard]] virtual bool silent() const = 0;

protected:
  DiscHead() = default;
  DiscHead(const DiscHead&) = default;
  DiscHead& operator=(const DiscHead&) = default;
};

} // namespace vitrine::devices::optical
