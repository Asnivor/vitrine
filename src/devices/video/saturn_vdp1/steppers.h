// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2025 StrikerX3 and Ymir contributors
// Derived from: Ymir @ d82da4045e libs/ymir-core/include/ymir/hw/vdp/renderer/common/vdp1_steppers.hpp
// Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <utility>

// How the VDP1 walks along lines, edges, textures and shades: each keeps a remainder that decides when the smaller
// direction moves, with the starting values that the chip was measured to have.
namespace vitrine::devices::saturn_vdp1 {

[[nodiscard]] constexpr std::int32_t signed13(std::int32_t value) {
  return static_cast<std::int32_t>(static_cast<std::uint32_t>(value) << 19) >> 19;
}

// The remainders of lines and edges have thirteen bits and wrap: they are kept at the top of a word.
class Remainder {
public:
  constexpr Remainder() = default;
  constexpr explicit Remainder(std::int32_t value) : value_(static_cast<std::uint32_t>(value) << 19) {}
  constexpr void add(Remainder other) { value_ += other.value_; }
  constexpr void take(Remainder other) { value_ -= other.value_; }
  [[nodiscard]] constexpr std::int32_t signed_value() const { return static_cast<std::int32_t>(value_); }

private:
  std::uint32_t value_ = 0;
};

class TextureStepper {
public:
  // `shrink` takes every second texel, the even or the odd ones.
  TextureStepper(std::int32_t length, std::int32_t start, std::int32_t end, bool shrink = false, bool odd = false) {
    if (shrink) {
      start >>= 1;
      end >>= 1;
    }
    const std::int32_t delta = end - start, size = std::abs(delta);
    value_ = start;
    step_ = delta >= 0 ? 1 : -1;
    if (shrink) {
      value_ = value_ << 1 | (odd ? 1 : 0);
      step_ *= 2;
    }
    if (length <= size) {
      add_ = (size + 1) * 2;
      take_ = length * 2;
      rest_ = size - length * 2 + (delta >= 0 ? 1 : 0);
    } else {
      add_ = size * 2;
      take_ = (length - 1) * 2;
      rest_ = -length + (delta < 0 ? 1 : 0);
    }
  }
  [[nodiscard]] std::int32_t value() const { return value_; }
  [[nodiscard]] bool due() const { return rest_ >= 0; }
  void next_texel() {
    value_ += step_;
    rest_ -= take_;
  }
  void next_dot() { rest_ += add_; }

private:
  std::int32_t add_, take_, rest_, value_, step_;
};

// One of the three colours of Gouraud's shading.
class ShadeStepper {
public:
  void set(std::int32_t length, std::int32_t start, std::int32_t end) {
    const std::int32_t delta = end - start, size = std::abs(delta);
    value_ = start;
    whole_ = 0;
    step_ = delta >= 0 ? 1 : -1;
    std::int32_t rest = 0;
    if (length <= size) {
      add_ = (size + 1) * 2;
      take_ = length * 2;
      rest = size - length * 2 + (delta >= 0 ? 1 : 0);
    } else {
      add_ = size * 2;
      take_ = (length - 1) * 2;
      rest = -length + (delta < 0 ? 1 : 0);
    }
    if (take_ != 0) {
      for (; rest >= 0; rest -= take_)
        value_ += step_;
      whole_ = add_ / take_ * step_;
      add_ %= take_;
    }
    rest_ = ~rest;
  }
  void next() {
    value_ += whole_;
    rest_ -= add_;
    if (rest_ < 0) {
      value_ += step_;
      rest_ += take_;
    }
  }
  [[nodiscard]] unsigned value() const { return static_cast<unsigned>(value_) & 31; }
  [[nodiscard]] unsigned blend(unsigned colour) const {
    return static_cast<unsigned>(std::clamp(static_cast<int>(value() + colour) - 16, 0, 31));
  }

private:
  std::int32_t add_, take_, rest_, value_, whole_, step_;
};

class Shade {
public:
  void set(std::int32_t length, std::uint16_t start, std::uint16_t end) {
    for (unsigned part = 0; part < 3; ++part)
      parts_[part].set(length, start >> part * 5 & 31, end >> part * 5 & 31);
  }
  void next() {
    for (ShadeStepper& part : parts_)
      part.next();
  }
  [[nodiscard]] std::uint16_t value() const {
    return static_cast<std::uint16_t>(parts_[0].value() | parts_[1].value() << 5 | parts_[2].value() << 10);
  }
  [[nodiscard]] std::uint16_t blend(std::uint16_t colour) const {
    return static_cast<std::uint16_t>((colour & 0x8000) | parts_[0].blend(colour & 31U) |
                                      parts_[1].blend(colour >> 5 & 31U) << 5 |
                                      parts_[2].blend(colour >> 10 & 31U) << 10);
  }

private:
  std::array<ShadeStepper, 3> parts_;
};

class LineStepper {
public:
  // A `smooth` line has a second dot wherever it moves in both directions, so that the lines of a shape leave no holes.
  LineStepper(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, bool smooth) : x_(x1), y_(y1) {
    std::int32_t dx = x2 - x1, dy = y2 - y1;
    const bool level = std::abs(dx) >= std::abs(dy);
    const std::int32_t right = dx >= 0 ? 1 : -1, down = dy >= 0 ? 1 : -1;
    major_x_ = level ? right : 0;
    major_y_ = level ? 0 : down;
    minor_x_ = level ? 0 : right;
    minor_y_ = level ? down : 0;
    if (!level)
      std::swap(dx, dy);
    length_ = std::abs(dx);
    add_ = Remainder(std::abs(dy) * 2);
    take_ = Remainder(length_ * 2);
    std::int32_t rest = length_ + 1 + std::abs(dy) * 2, target = !smooth && dx < 0 ? 1 : 0;
    x_ -= major_x_;
    y_ -= major_y_;
    if (smooth) {
      --rest;
      --target;
      const bool same = (x1 > x2) == (y1 > y2);
      extra_x_ = same ? 0 : -(level ? major_x_ : minor_x_);
      extra_y_ = same ? -(level ? minor_y_ : major_y_) : 0;
    }
    rest_ = Remainder(rest);
    target_ = Remainder(target).signed_value();
  }
  // To the next dot, the first call to the first one. True if it moved in both directions.
  bool next() {
    ++step_;
    x_ += major_x_;
    y_ += major_y_;
    rest_.take(add_);
    if (rest_.signed_value() > target_)
      return false;
    rest_.add(take_);
    x_ += minor_x_;
    y_ += minor_y_;
    return true;
  }
  [[nodiscard]] bool on() const { return step_ <= length_ + 1; }
  [[nodiscard]] std::int32_t dots() const { return length_ + 1; }
  // Before the first step: at how many dots after the first one it will have moved in both directions
  [[nodiscard]] std::int32_t corners() const {
    constexpr int kUnused = 19; // the bits below a remainder
    const std::int32_t add = add_.signed_value() >> kUnused, take = take_.signed_value() >> kUnused;
    const std::int32_t rest = (rest_.signed_value() >> kUnused) - (target_ >> kUnused);
    constexpr std::int32_t kSafe = 1000; // no remainder wraps
    if (length_ == 0) {
      return 0;
    }
    if (length_ < kSafe) {
      const auto until = [&](std::int32_t steps) {
        const std::int32_t below = steps * add - rest;
        return below < 0 ? 0 : below / take + 1;
      };
      return until(length_ + 1) - until(1);
    }
    LineStepper walk = *this;
    walk.next();
    std::int32_t count = 0;
    for (std::int32_t dot = 1; dot <= length_; ++dot) {
      count += walk.next() ? 1 : 0;
    }
    return count;
  }
  [[nodiscard]] std::int32_t x() const { return x_; }
  [[nodiscard]] std::int32_t y() const { return y_; }
  [[nodiscard]] std::int32_t extra_x() const { return x_ + extra_x_; }
  [[nodiscard]] std::int32_t extra_y() const { return y_ + extra_y_; }

private:
  std::int32_t x_, y_;
  std::int32_t major_x_ = 0, major_y_ = 0, minor_x_ = 0, minor_y_ = 0;
  std::int32_t extra_x_ = 0, extra_y_ = 0;
  std::int32_t length_ = 0, step_ = 0, target_ = 0;
  Remainder add_, take_, rest_;
};

// The left or the right edge of a shape, walked in as many steps as the longer of the two has.
class EdgeStepper {
public:
  EdgeStepper(std::int32_t x1, std::int32_t y1, std::int32_t x2, std::int32_t y2, std::int32_t steps) : x_(x1), y_(y1) {
    const std::int32_t dx = signed13(x2 - x1), dy = signed13(y2 - y1);
    const std::int32_t wide = std::abs(dx), high = std::abs(dy);
    length_ = std::max(wide, high);
    step_x_ = dx >= 0 ? 1 : -1;
    step_y_ = dy >= 0 ? 1 : -1;
    add_x_ = Remainder(wide * 2);
    add_y_ = Remainder(high * 2);
    take_own_ = Remainder(length_ * 2);
    rest_x_ = rest_y_ = Remainder(~length_);
    target_x_ = Remainder(dy < 0 ? -1 : 0).signed_value();
    target_y_ = Remainder(dx < 0 ? -1 : 0).signed_value();
    add_ = Remainder(length_ * 2);
    take_ = Remainder(steps * 2);
    rest_ = Remainder(~steps);
    target_ = wide >= high ? target_y_ : target_x_;
  }
  void set_shade(std::uint16_t start, std::uint16_t end) {
    shade_.set(length_ + 1, start, end);
    shaded_ = true;
  }
  void next() {
    rest_.add(add_);
    if (rest_.signed_value() < target_)
      return;
    rest_.take(take_);
    rest_x_.add(add_x_);
    if (rest_x_.signed_value() >= target_x_) {
      rest_x_.take(take_own_);
      x_ += step_x_;
    }
    rest_y_.add(add_y_);
    if (rest_y_.signed_value() >= target_y_) {
      rest_y_.take(take_own_);
      y_ += step_y_;
    }
    if (shaded_)
      shade_.next();
  }
  [[nodiscard]] std::int32_t x() const { return x_; }
  [[nodiscard]] std::int32_t y() const { return y_; }
  [[nodiscard]] std::uint16_t shade() const { return shade_.value(); }

private:
  std::int32_t x_, y_, length_ = 0, step_x_ = 0, step_y_ = 0;
  std::int32_t target_x_ = 0, target_y_ = 0, target_ = 0;
  Remainder add_x_, add_y_, take_own_, rest_x_, rest_y_, add_, take_, rest_;
  Shade shade_{};
  bool shaded_ = false;
};

} // namespace vitrine::devices::saturn_vdp1
