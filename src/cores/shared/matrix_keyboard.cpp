// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/matrix_keyboard.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace vitrine::cores {

MatrixKeyboard::MatrixKeyboard(emu::ControllerDefinition& controller, std::vector<MatrixRow> rows)
    : rows_(std::move(rows)) {
  for (const MatrixRow& row : rows_) {
    for (const MatrixKey& key : row.keys) {
      const std::string control = key.control;
      const bool known =
          std::any_of(keys_.begin(), keys_.end(), [&](const Key& other) { return other.control == control; });
      if (control.empty() || known) {
        continue;
      }
      keys_.push_back({control, controller.add_button(control, "Keyboard"), key.line, key.bit});
    }
  }
  down_.assign(keys_.size(), false);
}

void MatrixKeyboard::sample(const emu::InputFrame& input) {
  lines_.fill(0);
  for (std::size_t index = 0; index < keys_.size(); ++index) {
    const Key& key = keys_[index];
    const bool down = input.pressed(key.button);
    down_[index] = down;
    if (down && key.line >= 0) {
      lines_[static_cast<std::size_t>(key.line)] |= 1u << key.bit;
    }
  }
}

std::size_t MatrixKeyboard::key_index(std::string_view control) const {
  for (std::size_t index = 0; index < keys_.size(); ++index) {
    if (keys_[index].control == control) {
      return index;
    }
  }
  throw std::logic_error("No key " + std::string(control) + " on this keyboard");
}

std::vector<emu::KeyboardRow> MatrixKeyboard::layout() const {
  using Place = emu::KeyLegend::Place;
  std::vector<emu::KeyboardRow> out;
  for (const MatrixRow& row : rows_) {
    emu::KeyboardRow drawn;
    drawn.indent = row.indent;
    for (const MatrixKey& key : row.keys) {
      emu::KeyCap cap;
      cap.control = key.control;
      cap.label = key.label;
      cap.alt = key.shifted;
      cap.width = key.width;
      cap.sticky = (key.look & MatrixKey::kSticky) != 0;
      cap.modifier = (key.look & MatrixKey::kModifier) != 0;
      cap.accent = (key.look & MatrixKey::kAccent) != 0;
      const std::string third = key.third;
      if (!cap.alt.empty() || !third.empty()) {
        cap.legends.push_back({Place::Main, cap.label});
        if (!cap.alt.empty()) {
          cap.legends.push_back({Place::Top, cap.alt});
        }
        if (!third.empty()) {
          cap.legends.push_back({Place::TopRight, third});
        }
      }
      drawn.keys.push_back(std::move(cap));
    }
    out.push_back(std::move(drawn));
  }
  return out;
}

std::map<std::string, std::string> MatrixKeyboard::bindings(const std::vector<MatrixRow>& rows) {
  std::map<std::string, std::string> out;
  for (const MatrixRow& row : rows) {
    for (const MatrixKey& key : row.keys) {
      const std::string control = key.control;
      const std::string host = key.host;
      if (!control.empty() && !host.empty()) {
        out[control] = host;
      }
    }
  }
  return out;
}

} // namespace vitrine::cores
