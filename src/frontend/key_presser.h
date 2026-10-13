// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <algorithm>
#include <string>
#include <vector>

namespace vitrine::frontend {

// What the on-screen keyboard holds down. A click on a shift latches it (a second click releases
// it); a click on any other key holds it for a few frames - long enough for a machine that scans
// its keyboard once a frame - then releases it together with the latched shifts. Header-only and
// SDL-free so it is unit-tested directly.
class KeyPresser {
public:
  static constexpr int kPressFrames = 4;

  void click(const std::string& control, bool sticky) {
    if (sticky) {
      if (const auto it = std::ranges::find(latched_, control); it != latched_.end()) {
        latched_.erase(it);
      } else {
        latched_.push_back(control);
      }
      return;
    }
    key_ = control;
    frames_ = kPressFrames;
  }

  // The controls to hold for the next frame. Call once per emulated frame.
  [[nodiscard]] std::vector<std::string> next_frame() {
    std::vector<std::string> held = latched_;
    if (!key_.empty()) {
      held.push_back(key_);
      if (--frames_ <= 0) {
        key_.clear();
        latched_.clear();
      }
    }
    return held;
  }

  [[nodiscard]] bool held(const std::string& control) const {
    return control == key_ || std::ranges::find(latched_, control) != latched_.end();
  }
  [[nodiscard]] bool idle() const { return key_.empty() && latched_.empty(); }
  void clear() {
    key_.clear();
    latched_.clear();
    frames_ = 0;
  }

private:
  std::vector<std::string> latched_;
  std::string key_;
  int frames_ = 0;
};

} // namespace vitrine::frontend
