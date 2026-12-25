// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "common/rational.h"
#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::cores::cpm {

// The lines of a picture whose dots have a crystal of their own, counted in the CPU's cycles.
class RasterClock {
public:
  struct Shape {
    std::int64_t cpu_hz = 0;
    std::int64_t dot_hz = 0;
    int dots = 0;  // of a line, the blank ones too
    int lines = 0; // of a frame, the blank ones too
  };

  explicit RasterClock(const Shape& shape) { set_shape(shape); }
  // A machine whose program sets its picture up may change it at any time.
  void set_shape(const Shape& shape) { shape_ = shape; }
  [[nodiscard]] const Shape& shape() const { return shape_; }

  // When the next line starts, and which one it is after next_line().
  [[nodiscard]] std::int64_t next_at() const { return next_at_; }
  [[nodiscard]] int line() const { return line_; }
  void set_line(int line) { line_ = line; }
  int next_line() {
    line_ = line_ + 1 >= shape_.lines ? 0 : line_ + 1;
    fraction_ += shape_.cpu_hz * shape_.dots;
    next_at_ += fraction_ / shape_.dot_hz;
    fraction_ %= shape_.dot_hz;
    return line_;
  }
  [[nodiscard]] Rational refresh_rate() const {
    return Rational{static_cast<std::uint64_t>(shape_.dot_hz),
                    static_cast<std::uint64_t>(shape_.dots) * static_cast<std::uint64_t>(shape_.lines)};
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("raster", 1, [&] {
      archive.sync("next_at", next_at_);
      archive.sync("fraction", fraction_);
      archive.sync("line", line_);
    });
  }

private:
  Shape shape_;
  std::int64_t next_at_ = 0;
  std::int64_t fraction_ = 0;
  int line_ = 0;
};

} // namespace vitrine::cores::cpm
