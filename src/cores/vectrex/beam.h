// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/miltonbradley/vectrex_v.cpp (how far the integrators go in a cycle, how late
// the analogue signals are), copyright-holders Mathis Rosenhauer

#pragma once

#include "devices/video/vector_screen/vector_screen.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::vectrex {

// The analogue board: two integrators that move the beam as fast as the converter's values say while RAMP is on, and
// the circuit that lights it. Everything but the blanking comes 8.5 us late. A unit is one of the converter's for one
// cycle.
class Beam {
public:
  static constexpr int kHalfWidth = 17'873;
  static constexpr int kHalfHeight = 23'831;

  // What the processor's side asks for in a cycle.
  struct Drive {
    std::int8_t x = 0;
    std::int8_t y = 0;
    std::int8_t offset = 0; // added to both
    std::int8_t strength = 0;
    bool ramp = false;
    bool zero = false; // both integrators back to the middle
  };

  // What was drawn between two refreshes, in the wheel of the 3D Imager's 256ths of a turn as well.
  struct Pass {
    std::vector<devices::BeamStroke> strokes;
    std::vector<std::uint8_t> angles;
  };

  Beam() {
    for (Pass& pass : passes_) {
      pass.strokes.reserve(kMostStrokes);
      pass.angles.reserve(kMostStrokes);
    }
  }

  void reset() {
    late_.fill({});
    x_ = y_ = 0;
    drawing_ = false;
  }

  void tick(const Drive& drive, bool lit, std::uint8_t angle) {
    const Drive now = late_[at_];
    late_[at_] = drive;
    at_ = (at_ + 1) % kLateCycles;

    Speed speed;
    if (now.zero) {
      if (x_ != 0 || y_ != 0) {
        drawing_ = false;
        x_ = y_ = 0;
      }
    } else if (now.ramp) {
      speed = {now.x + now.offset, now.y + now.offset};
    }
    if (!lit || now.strength <= 0) {
      drawing_ = false;
      move(speed);
      return;
    }
    if (!drawing_ || speed.x != speed_.x || speed.y != speed_.y || now.strength != strength_ || angle != angle_) {
      begin(speed, now.strength, angle);
    }
    move(speed);
    if (drawing_) {
      devices::BeamStroke& stroke = passes_[0].strokes.back();
      stroke.x1 = x_;
      stroke.y1 = y_;
      stroke.light += strength_;
    }
  }

  // A refresh is over: the one before is kept.
  void next_pass() {
    std::swap(passes_[0], passes_[1]);
    passes_[0].strokes.clear();
    passes_[0].angles.clear();
    drawing_ = false;
  }
  [[nodiscard]] const Pass& finished() const { return passes_[0]; }
  [[nodiscard]] const Pass& before() const { return passes_[1]; }

  // Whether the lit beam is within `reach` of a place.
  [[nodiscard]] bool shines_on(int x, int y, int reach) const {
    return drawing_ && x_ - x <= reach && x - x_ <= reach && y_ - y <= reach && y - y_ <= reach;
  }
  [[nodiscard]] std::int32_t x() const { return x_; }
  [[nodiscard]] std::int32_t y() const { return y_; }

  void sync_state(emu::StateArchive& archive) {
    for (std::size_t index = 0; index < late_.size(); ++index) {
      Drive& drive = late_[index];
      const std::string name = "late" + std::to_string(index);
      archive.sync(name + "_x", drive.x);
      archive.sync(name + "_y", drive.y);
      archive.sync(name + "_offset", drive.offset);
      archive.sync(name + "_strength", drive.strength);
      archive.sync(name + "_ramp", drive.ramp);
      archive.sync(name + "_zero", drive.zero);
    }
    archive.sync("late_at", at_);
    at_ %= kLateCycles;
    archive.sync("x", x_);
    archive.sync("y", y_);
    archive.sync("speed_x", speed_.x);
    archive.sync("speed_y", speed_.y);
    archive.sync("strength", strength_);
    archive.sync("angle", angle_);
    archive.sync("drawing", drawing_);
    sync_pass(archive, "pass", passes_[0]);
    sync_pass(archive, "before", passes_[1]);
    drawing_ = drawing_ && !passes_[0].strokes.empty();
  }

private:
  static constexpr std::size_t kLateCycles = 13;
  static constexpr std::size_t kMostStrokes = 16'384;
  static constexpr std::int32_t kMostAway = 60'000; // the amplifiers go no further

  struct Speed {
    std::int32_t x = 0;
    std::int32_t y = 0;
  };

  void move(const Speed& speed) {
    x_ = std::clamp(x_ + speed.x, -kMostAway, kMostAway);
    y_ = std::clamp(y_ + speed.y, -kMostAway, kMostAway);
  }

  void begin(const Speed& speed, std::int8_t strength, std::uint8_t angle) {
    speed_ = speed;
    strength_ = strength;
    angle_ = angle;
    drawing_ = passes_[0].strokes.size() < kMostStrokes;
    if (drawing_) {
      passes_[0].strokes.push_back({x_, y_, x_, y_, 0});
      passes_[0].angles.push_back(angle);
    }
  }

  static void sync_pass(emu::StateArchive& archive, const std::string& name, Pass& pass) {
    auto count = static_cast<std::uint32_t>(pass.strokes.size());
    archive.sync(name + "_strokes", count);
    count = std::min<std::uint32_t>(count, kMostStrokes);
    std::vector<std::int32_t> flat(std::size_t{count} * 5);
    for (std::size_t index = 0; index < pass.strokes.size() && index < count; ++index) {
      const devices::BeamStroke& stroke = pass.strokes[index];
      const std::array<std::int32_t, 5> parts = {stroke.x0, stroke.y0, stroke.x1, stroke.y1, stroke.light};
      std::ranges::copy(parts, flat.begin() + static_cast<std::ptrdiff_t>(index * 5));
    }
    pass.strokes.resize(count);
    pass.angles.resize(count);
    archive.sync_array(name + "_places", std::span(flat));
    archive.sync_array(name + "_angles", std::span(pass.angles));
    for (std::size_t index = 0; index < count; ++index) {
      const std::int32_t* parts = &flat[index * 5];
      pass.strokes[index] = {parts[0], parts[1], parts[2], parts[3], parts[4]};
    }
  }

  std::array<Drive, kLateCycles> late_{};
  std::uint32_t at_ = 0;
  std::int32_t x_ = 0;
  std::int32_t y_ = 0;
  Speed speed_; // the stroke's
  std::int8_t strength_ = 0;
  std::uint8_t angle_ = 0;
  bool drawing_ = false;
  std::array<Pass, 2> passes_;
};

} // namespace vitrine::cores::vectrex
