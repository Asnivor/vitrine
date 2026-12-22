// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"
#include "emu/services.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vitrine::cores {

// One key of a keyboard table, in its place on the real keyboard. A key without a control is a gap.
struct MatrixKey {
  enum Look : std::uint8_t { kPlain = 0, kModifier = 1, kAccent = 2, kSticky = 4, kShift = kModifier | kSticky };

  const char* control = ""; // the controller button ("Key A")
  const char* label = "";   // the main legend
  const char* shifted = ""; // the shifted legend, above it
  const char* third = "";   // a third legend (Cyrillic, graphics), at the bottom right
  int line = -1;            // the matrix line, or -1 for a key wired elsewhere (read it with pressed())
  int bit = 0;              // and its contact on that line
  const char* host = "";    // the default host key, or keys separated by commas
  float width = 1.0f;       // in standard keys
  std::uint8_t look = kPlain;
};

struct MatrixRow {
  std::vector<MatrixKey> keys;
  float indent = 0.0f; // in standard keys
};

// A keyboard described by one table: the controller's buttons, the matrix the machine scans, the on-screen keyboard
// and the default bindings all come from it. A control may appear twice (a key with two caps, such as the two
// shifts); it is then one button.
class MatrixKeyboard {
public:
  static constexpr std::size_t kMaxLines = 32;

  MatrixKeyboard(emu::ControllerDefinition& controller, std::vector<MatrixRow> rows);

  void sample(const emu::InputFrame& input);

  // The contacts closed on a line, a set bit for each key down.
  [[nodiscard]] std::uint32_t line(std::size_t index) const { return lines_[index]; }
  // A key by its control's name, for keys outside the matrix. Slow: look the index up once with key_index().
  [[nodiscard]] std::size_t key_index(std::string_view control) const;
  [[nodiscard]] bool pressed(std::size_t key) const { return down_[key]; }

  [[nodiscard]] std::vector<emu::KeyboardRow> layout() const;
  [[nodiscard]] static std::map<std::string, std::string> bindings(const std::vector<MatrixRow>& rows);

private:
  struct Key {
    std::string control;
    std::size_t button = 0;
    int line = -1;
    int bit = 0;
  };

  std::vector<MatrixRow> rows_;
  std::vector<Key> keys_;
  std::vector<bool> down_;
  std::array<std::uint32_t, kMaxLines> lines_{};
};

} // namespace vitrine::cores
