// SPDX-License-Identifier: GPL-3.0-or-later AND ISC AND MIT
// Copyright (C) 2026 Vitrine contributors
// Derived from: ares @ 620acad1fa ares/md/mcd/megald.cpp, nall/nall/decode/mmi.hpp, Copyright (c) 2004-2025 ares team,
// Near et al; thirdparty/qon/qon.h, Copyright (c) 2025 Roger Sanders

#pragma once

#include "devices/storage/optical/cd_image/cd_image.h"
#include "devices/storage/optical/cd_image/disc_file.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices::optical {

// One side of a LaserDisc: its picture, its analogue sound and its digital tracks, all of them by the same time. Time
// is counted in a CD's sectors from the start of what plays, 75 in a second, as the digital tracks have it: the logical
// block address and two seconds.
class LaserSide {
public:
  static constexpr int kLines = 525; // of a picture, the blanked ones too: two fields, the first of 263
  static constexpr int kFirstFieldLines = 263;
  static constexpr int kSamples = 588; // of a sector's analogue sound

  [[nodiscard]] const std::string& name() const { return name_; }
  [[nodiscard]] int number() const { return number_; } // 1 or 2
  // Turned at a constant linear velocity, and so without a number for each picture.
  [[nodiscard]] bool constant_linear() const { return constant_linear_; }
  [[nodiscard]] bool has_digital() const { return has_digital_; }
  // The digital tracks; on a side without any, a silent one of its length.
  [[nodiscard]] const CdImage& sectors() const { return sectors_; }

  // ---- the picture ----
  [[nodiscard]] int frames() const { return frames_; } // of what plays
  [[nodiscard]] int width() const { return width_; }
  // The picture that a sector is in, from 0, and the first sector of a picture. A second has 30/1.001 pictures.
  [[nodiscard]] static std::int32_t frame_at(std::int32_t sector);
  [[nodiscard]] static std::int32_t sector_of(std::int32_t frame);
  // Its place among all that are stored, where the lead-in's come first. The nearest there is.
  [[nodiscard]] std::int32_t stored_frame(std::int32_t sector) const;
  // Dots of red, green and blue, line by line; an empty vector if it can't be read.
  void read_frame(std::int32_t stored, std::vector<std::uint8_t>& dots) const;
  // Whether a picture's code in the blanked lines tells the player to stand still.
  [[nodiscard]] bool stops_player(std::span<const std::uint8_t> dots) const;

  // ---- the analogue sound ----
  // A sector's samples, left and right in turn, 16 bits with the low byte first. Silence where there is none.
  void read_sound(std::int32_t sector, std::span<std::uint8_t, kRawSectorBytes> out) const;

private:
  friend class LaserDisc;
  void take_picture(DiscFile::Ptr file);
  [[nodiscard]] std::uint32_t line_code(std::span<const std::uint8_t> dots, int line) const;

  std::string name_;
  int number_ = 1;
  int order_ = 0;
  bool constant_linear_ = false;
  bool has_digital_ = false;
  CdImage sectors_;
  DiscFile::Ptr sound_;
  DiscFile::Ptr picture_;
  int width_ = 0;
  int lead_in_ = 0;
  int frames_ = 0;
  std::vector<std::uint64_t> places_; // of the stored pictures in their file
};

// A LaserDisc, or all that belong together, as an .mmi image: a zip that isn't packed, with MediaInfo.json and the
// streams of each side.
class LaserDisc {
public:
  // Throws std::runtime_error when it can't be read.
  explicit LaserDisc(const DiscFile::Ptr& file);
  [[nodiscard]] const std::vector<LaserSide>& sides() const { return sides_; }
  // "MegaLD" or "LD-ROM2".
  [[nodiscard]] const std::string& system() const { return system_; }
  // Such an image by its beginning: a zip whose first files are a side's.
  [[nodiscard]] static bool is_image(std::span<const std::uint8_t> head);

private:
  std::string system_;
  std::vector<LaserSide> sides_;
};

} // namespace vitrine::devices::optical
