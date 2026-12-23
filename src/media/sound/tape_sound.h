// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/tape/formats/tape_formats.h"
#include "media/medium/medium.h"

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// A tape as its sound: a recording's own, or what the tape an image describes would sound like. For looking at and
// listening to.
namespace vitrine::media {

class TapeSound {
public:
  // Both throw std::runtime_error, with a reason for the user, for what has no sound to give.
  explicit TapeSound(const Medium& medium);
  TapeSound(std::string_view format, std::span<const std::uint8_t> image);

  [[nodiscard]] double seconds() const { return seconds_; }
  [[nodiscard]] bool recorded() const { return !samples_.empty(); } // a sound file, and not made from pulses
  [[nodiscard]] int rate() const { return rate_; }

  // How far the wave goes down and up, from -1 to 1, in each of `columns` equal parts of a stretch of it.
  struct Peak {
    float low = 0, high = 0;
  };
  [[nodiscard]] std::vector<Peak> peaks(double from, double to, std::size_t columns) const;
  // To be played: one channel at rate(). No longer than ten minutes.
  [[nodiscard]] std::vector<std::int16_t> samples(double from, double to) const;

  // What the pulses say, in order.
  struct Part {
    double start = 0, end = 0;
    std::string name;      // "Header: GAME", "Data", "Pulses"
    std::size_t bytes = 0; // read from it; 0: none
    bool good = true;      // its check is right, for the kinds that have one
  };
  [[nodiscard]] const std::vector<Part>& parts() const { return parts_; }

private:
  void load(std::string_view format, std::span<const std::uint8_t> image);
  void read_wave(std::span<const std::uint8_t> wav);
  void find_parts_of(const std::vector<devices::SignalRun>& runs, bool exact);
  [[nodiscard]] std::size_t run_at(double seconds) const;

  double seconds_ = 0;
  int rate_ = 44'100;
  std::vector<Part> parts_;
  std::vector<std::int16_t> samples_;                         // of a recording...
  std::vector<std::pair<std::int16_t, std::int16_t>> coarse_; // ...and the least and most of every kCoarse of them
  std::vector<double> starts_; // of an image: when each run of one level begins, and the end
  std::vector<bool> levels_;
};

} // namespace vitrine::media
