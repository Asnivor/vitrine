// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <span>
#include <stdexcept>
#include <vector>

namespace vitrine::devices {

class A2rError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

// One reading of a track, from the sync signal on. `flux` belongs to the image.
struct A2rCapture {
  enum class Kind : std::uint8_t {
    kTiming = 1,   // a revolution and a quarter
    kBits = 2,     // 16,384 bytes of cells: Applesauce's first versions
    kExtended = 3, // two revolutions and more
    kSolved = 4    // one revolution exactly, put right by hand
  };

  Kind kind = Kind::kTiming;
  int location = 0; // of a 3.5" disk: the cylinder twice, plus the side; of a 5.25" one: the quarter track
  std::uint32_t tick_picoseconds = 0;
  std::uint32_t loop_ticks = 0; // when the sync signal came again; 0: not known
  std::span<const std::uint8_t> flux; // the ticks between reversals, 255 carried on into the next byte
};

struct A2rImage {
  static constexpr int kDrive525 = 1;
  static constexpr int kDriveApple35 = 2;

  int drive = 0; // the specification's number
  bool write_protected = false;
  std::vector<A2rCapture> captures; // in the file's order
};

[[nodiscard]] bool is_a2r(std::span<const std::uint8_t> image);
// An Applesauce flux image, version 2 or 3. Its captures point into `image`. Throws A2rError.
[[nodiscard]] A2rImage parse_a2r(std::span<const std::uint8_t> image);

// A track's cells, packed, the first in the top bit of bits[0].
struct FluxCells {
  std::vector<std::uint8_t> bits;
  std::uint32_t count = 0;

  [[nodiscard]] bool cell(std::uint32_t index) const { return ((bits[index >> 3] >> (7 - (index & 7))) & 1) != 0; }
};
// Intervals between reversals (255 carried on) as cells: each interval is the nearest whole number of cells, half of
// the difference carried into the next so that a slow or fast stretch keeps its length.
[[nodiscard]] FluxCells cells_from_flux(std::span<const std::uint8_t> flux, int ticks_per_cell);
// A capture's one revolution. Throws A2rError if its ticks are too long to tell a cell.
[[nodiscard]] FluxCells a2r_revolution(const A2rCapture& capture, std::uint32_t cell_picoseconds);

} // namespace vitrine::devices
