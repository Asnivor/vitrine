// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "emu/controller.h"

#include <map>
#include <stdexcept>

namespace vitrine::emu {

int player_number(std::string_view control_name) {
  // Matches BizHawk's ^P(\d+) prefix.
  if (control_name.size() < 3 || control_name[0] != 'P') {
    return 0;
  }
  std::size_t i = 1;
  int player = 0;
  while (i < control_name.size() && control_name[i] >= '0' && control_name[i] <= '9') {
    player = player * 10 + (control_name[i] - '0');
    ++i;
  }
  if (i == 1 || i >= control_name.size() || control_name[i] != ' ') {
    return 0;
  }
  return player;
}

bool ControllerDefinition::name_taken(std::string_view name) const {
  return find_button(name).has_value() || find_axis(name).has_value();
}

std::size_t ControllerDefinition::add_button(std::string name, std::string category) {
  if (name_taken(name)) {
    throw std::invalid_argument("duplicate control name: " + name);
  }
  buttons_.push_back({std::move(name), std::move(category)});
  return buttons_.size() - 1;
}

std::size_t ControllerDefinition::add_axis(std::string name, AxisSpec spec, std::string category) {
  if (name_taken(name)) {
    throw std::invalid_argument("duplicate control name: " + name);
  }
  axes_.push_back({std::move(name), spec, std::move(category)});
  return axes_.size() - 1;
}

std::optional<std::size_t> ControllerDefinition::find_button(std::string_view name) const {
  for (std::size_t i = 0; i < buttons_.size(); ++i) {
    if (buttons_[i].name == name) {
      return i;
    }
  }
  return std::nullopt;
}

std::optional<std::size_t> ControllerDefinition::find_axis(std::string_view name) const {
  for (std::size_t i = 0; i < axes_.size(); ++i) {
    if (axes_[i].name == name) {
      return i;
    }
  }
  return std::nullopt;
}

std::vector<std::vector<ControllerDefinition::LogControl>> ControllerDefinition::log_groups() const {
  std::map<int, std::vector<LogControl>> by_player;
  for (std::size_t i = 0; i < axes_.size(); ++i) {
    by_player[player_number(axes_[i].name)].push_back({true, i});
  }
  for (std::size_t i = 0; i < buttons_.size(); ++i) {
    by_player[player_number(buttons_[i].name)].push_back({false, i});
  }
  std::vector<std::vector<LogControl>> groups;
  groups.reserve(by_player.size());
  for (auto& [player, controls] : by_player) {
    groups.push_back(std::move(controls));
  }
  return groups;
}

InputFrame::InputFrame(const ControllerDefinition& def)
    : bits_((def.buttons().size() + 63) / 64, 0), button_count_(def.buttons().size()) {
  axes_.reserve(def.axes().size());
  neutral_.reserve(def.axes().size());
  for (const auto& axis : def.axes()) {
    axes_.push_back(axis.spec.neutral);
    neutral_.push_back(axis.spec.neutral);
  }
}

void InputFrame::set_pressed(std::size_t button, bool down) {
  const std::uint64_t mask = std::uint64_t{1} << (button % 64);
  if (down) {
    bits_[button / 64] |= mask;
  } else {
    bits_[button / 64] &= ~mask;
  }
}

void InputFrame::clear() {
  for (auto& word : bits_) {
    word = 0;
  }
  axes_ = neutral_;
}

} // namespace vitrine::emu
