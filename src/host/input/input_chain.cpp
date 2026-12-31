// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/input/input_chain.h"

#include <algorithm>
#include <charconv>
#include <system_error>

namespace vitrine::host {

InputChain::InputChain(const emu::ControllerDefinition& def)
    : def_(&def), button_bindings_(def.buttons().size()), axis_bindings_(def.axes().size()),
      button_overrides_(def.buttons().size()), axis_overrides_(def.axes().size()), frame_(def) {
  // the ports' matching controls: "P1 Up" with "P2 Up", and so on
  const auto buttons = def.buttons();
  for (std::size_t i = 0; i < buttons.size(); ++i) {
    const auto& n = buttons[i].name;
    if (n.starts_with("P1 ")) {
      if (const auto other = def.find_button("P2 " + n.substr(3))) {
        port_pairs_.emplace_back(i, *other);
      }
    }
  }
  const auto axes = def.axes();
  for (std::size_t i = 0; i < axes.size(); ++i) {
    if (axes[i].name.starts_with("P1 ")) {
      if (const auto other = def.find_axis("P2 " + axes[i].name.substr(3))) {
        axis_pairs_.emplace_back(i, *other);
      }
    }
  }
}

void InputChain::set_bindings(const std::map<std::string, std::string>& bindings) {
  for (auto& b : button_bindings_) {
    b = {};
  }
  for (auto& b : axis_bindings_) {
    b = {};
  }
  for (const auto& [control, text] : bindings) {
    if (const auto index = def_->find_button(control)) {
      button_bindings_[*index] = Binding::parse(text);
    } else if (const auto axis = def_->find_axis(control)) {
      axis_bindings_[*axis] = AxisBinding::parse(text);
    }
  }
}

std::map<std::string, std::string> InputChain::bindings() const {
  std::map<std::string, std::string> out;
  const auto buttons = def_->buttons();
  for (std::size_t i = 0; i < buttons.size(); ++i) {
    out[buttons[i].name] = button_bindings_[i].to_string();  // "" = deliberately unbound
  }
  const auto axes = def_->axes();
  for (std::size_t i = 0; i < axes.size(); ++i) {
    out[axes[i].name] = axis_bindings_[i].to_string();
  }
  return out;
}

std::unordered_set<std::string> InputChain::bound_names() const {
  std::unordered_set<std::string> out;
  for (const auto& b : button_bindings_) {
    for (auto& n : b.names()) {
      out.insert(std::move(n));
    }
  }
  for (const auto& b : axis_bindings_) {
    for (auto& n : b.names()) {
      out.insert(std::move(n));
    }
  }
  return out;
}

std::set<int> InputChain::pads_of(std::size_t player) const {
  if (ports_swapped_ && player < 2) {
    player = 1 - player;
  }
  std::set<int> out;
  const auto add = [&](const std::string& control, const auto& binding) {
    const bool numbered =
        control.size() > 3 && control[0] == 'P' && control[1] >= '1' && control[1] <= '9' && control[2] == ' ';
    if ((numbered ? static_cast<std::size_t>(control[1] - '1') : 0) != player) {
      return;
    }
    for (const std::string& name : binding.names()) {
      int pad = 0;
      if (name.starts_with("Pad") &&
          std::from_chars(name.data() + 3, name.data() + name.size(), pad).ec == std::errc{}) {
        out.insert(pad);
      }
    }
  };
  for (std::size_t i = 0; i < button_bindings_.size(); ++i) {
    add(def_->buttons()[i].name, button_bindings_[i]);
  }
  for (std::size_t i = 0; i < axis_bindings_.size(); ++i) {
    add(def_->axes()[i].name, axis_bindings_[i]);
  }
  return out;
}

bool InputChain::set_binding(const std::string& control, const std::string& text) {
  const auto index = def_ != nullptr ? def_->find_button(control) : std::nullopt;
  if (!index) {
    const auto axis = def_ != nullptr ? def_->find_axis(control) : std::nullopt;
    if (axis) {
      axis_bindings_[*axis] = AxisBinding::parse(text);
    }
    return axis.has_value();
  }
  button_bindings_[*index] = Binding::parse(text);
  return true;
}

void InputChain::override_button(std::size_t button, bool pressed) { button_overrides_[button] = pressed; }

void InputChain::override_axis(std::size_t axis, std::int32_t value) { axis_overrides_[axis] = value; }

bool InputChain::axis_pushed(std::size_t axis, const HostInput& host) const {
  return axis_bindings_[axis].value(host) != 0.0f;
}

void InputChain::apply_overrides() {
  for (std::size_t i = 0; i < button_overrides_.size(); ++i) {
    if (button_overrides_[i]) {
      frame_.set_pressed(i, *button_overrides_[i]);
      button_overrides_[i].reset();
    }
  }
  for (std::size_t i = 0; i < axis_overrides_.size(); ++i) {
    if (axis_overrides_[i]) {
      frame_.set_axis(i, *axis_overrides_[i]);
      axis_overrides_[i].reset();
    }
  }
}

void InputChain::set_keyboard_joystick(const std::map<std::string, std::string>& bindings) {
  joystick_buttons_.clear();
  joystick_axes_.clear();
  joystick_names_.clear();
  const auto take = [this](std::vector<std::string> names) {
    joystick_names_.insert(joystick_names_.end(), names.begin(), names.end());
  };
  for (const auto& [control, text] : bindings) {
    if (const auto button = def_->find_button(control)) {
      take(joystick_buttons_.emplace_back(*button, Binding::parse(text)).second.names());
    } else if (const auto axis = def_->find_axis(control)) {
      take(joystick_axes_.emplace_back(*axis, AxisBinding::parse(text)).second.names());
    }
  }
}

void InputChain::apply_bindings(const HostInput& host) {
  // A chord's key is the chord's alone: with F1 on Left Alt+1, those two press no 1. Its modifiers stay as they are,
  // since the machine has seen them go down already.
  chord_keys_.clear();
  for (const auto& binding : button_bindings_) {
    if (const auto* chord = binding.matched(host); chord != nullptr && chord->size() > 1) {
      for (const auto& name : *chord) {
        if (!is_modifier(name) && !name.starts_with("Pad")) {
          chord_keys_.push_back(name);
        }
      }
    }
  }
  for (std::size_t i = 0; i < button_bindings_.size(); ++i) {
    const auto* chord = button_bindings_[i].matched(host);
    if (chord != nullptr &&
        (chord->size() > 1 || std::ranges::find(chord_keys_, chord->front()) == chord_keys_.end())) {
      frame_.set_pressed(i, true);
    }
  }
  for (std::size_t i = 0; i < axis_bindings_.size(); ++i) {
    if (const float value = axis_bindings_[i].value(host); value != 0.0f) {
      frame_.set_axis(i, axis_position(def_->axes()[i].spec, value));
    }
  }
}

const emu::InputFrame& InputChain::latch(const HostInput& host) {
  frame_.clear();
  if (keyboard_joystick()) {
    HostInput rest = host;
    for (const auto& name : joystick_names_) {
      rest.pressed.erase(name);
    }
    apply_bindings(rest);
    for (const auto& [button, binding] : joystick_buttons_) {
      if (binding.active(host)) {
        frame_.set_pressed(button, true);
      }
    }
    for (const auto& [axis, binding] : joystick_axes_) {
      if (const float value = binding.value(host); value != 0.0f) {
        frame_.set_axis(axis, axis_position(def_->axes()[axis].spec, value));
      }
    }
  } else {
    apply_bindings(host);
  }
  if (ports_swapped_) {
    for (const auto& [one, two] : axis_pairs_) {
      const auto a = frame_.axis(one), b = frame_.axis(two);
      frame_.set_axis(one, b);
      frame_.set_axis(two, a);
    }
    for (const auto& [one, two] : port_pairs_) {
      const bool a = frame_.pressed(one), b = frame_.pressed(two);
      frame_.set_pressed(one, b);
      frame_.set_pressed(two, a);
    }
  }
  apply_overrides();
  return frame_;
}

const emu::InputFrame& InputChain::latch_overrides_only() {
  frame_.clear();
  apply_overrides();
  return frame_;
}

} // namespace vitrine::host
