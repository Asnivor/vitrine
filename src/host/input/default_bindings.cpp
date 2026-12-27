// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/input/default_bindings.h"

#include "host/input/binding.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <set>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::host {

namespace {

constexpr int kPads = 4;

struct Joystick {
  std::string prefix;             // "P1 ", or "Pad A " (the Atari STE's)
  std::vector<std::string> parts; // "Up", "Fire 1"
  int pad = 0;                    // the one that the core binds something of it to; 0: none
};

// "P1 Up" is "P1 " and "Up", "Pad A Up" is "Pad A " and "Up"; anything else belongs to no joystick.
std::string_view joystick_prefix(std::string_view control) {
  if (const int player = emu::player_number(control); player >= 1 && player <= kPads) {
    return control.substr(0, control.find(' ') + 1);
  }
  constexpr std::size_t kLength = 6; // of "Pad A "
  const bool pad = control.size() > kLength && control.starts_with("Pad ") &&
                   std::isupper(static_cast<unsigned char>(control[4])) && control[5] == ' ';
  return pad ? control.substr(0, kLength) : std::string_view{};
}

// The gamepad that a binding names first; 0: none.
int pad_in(std::string_view binding) {
  constexpr std::string_view kPad = "Pad";
  for (auto at = binding.find(kPad); at != std::string_view::npos; at = binding.find(kPad, at + 1)) {
    const auto digit = at + kPad.size();
    if (digit < binding.size() && binding[digit] >= '1' && binding[digit] <= '9') {
      return binding[digit] - '0';
    }
  }
  return 0;
}

std::vector<Joystick> joysticks(const Bindings& cores_own, const emu::ControllerDefinition& controls) {
  std::vector<Joystick> found;
  for (const auto& button : controls.buttons()) {
    const auto prefix = joystick_prefix(button.name);
    if (prefix.empty()) {
      continue;
    }
    auto at = std::ranges::find(found, prefix, &Joystick::prefix);
    if (at == found.end()) {
      at = found.insert(found.end(), Joystick{std::string(prefix), {}, 0});
    }
    at->parts.push_back(button.name.substr(prefix.size()));
    if (const auto own = cores_own.find(button.name); own != cores_own.end() && at->pad == 0) {
      at->pad = pad_in(own->second);
    }
  }
  std::erase_if(found, [](const Joystick& j) { // a hand-held keypad or a mouse is no joystick
    return std::ranges::find(j.parts, "Left") == j.parts.end() || std::ranges::find(j.parts, "Right") == j.parts.end();
  });
  return found;
}

bool has(const Joystick& joystick, std::string_view part) {
  return std::ranges::find(joystick.parts, part) != joystick.parts.end();
}

// What of the gamepad a part goes to by its name; empty: nothing in particular.
std::string_view by_name(const Joystick& joystick, std::string_view part) {
  using Pair = std::pair<std::string_view, std::string_view>;
  static constexpr std::array<Pair, 18> kNames = {{{"Start", "Start"},
                                                   {"Play", "Start"},
                                                   {"Pause", "Start"},
                                                   {"Run", "Start"},
                                                   {"Select", "Back"},
                                                   {"Option", "Back"},
                                                   {"L", "LB"},
                                                   {"R", "RB"},
                                                   {"Reverse", "LB"},
                                                   {"Forward", "RB"},
                                                   {"Yellow", "Y"},
                                                   {"Green", "X"},
                                                   {"Knob Left", "RStickLeft"},
                                                   {"Knob Right", "RStickRight"},
                                                   {"Pot -", "RStickLeft"},
                                                   {"Pot +", "RStickRight"},
                                                   {"Dial Left", "RStickLeft"},
                                                   {"Dial Right", "RStickRight"}}};
  // Pads whose buttons are lettered: where the letters are on the pad itself, Nintendo's and Sega's.
  static constexpr std::array<Pair, 4> kNintendo = {{{"B", "A"}, {"A", "B"}, {"Y", "X"}, {"X", "Y"}}};
  static constexpr std::array<Pair, 6> kSega = {
      {{"A", "X"}, {"B", "A"}, {"C", "B"}, {"X", "LB"}, {"Y", "Y"}, {"Z", "RB"}}};
  const auto look = [part](const auto& table) {
    const auto at = std::ranges::find(table, part, &Pair::first);
    return at == table.end() ? std::string_view{} : at->second;
  };
  if (has(joystick, "A") && has(joystick, "B")) {
    if (const auto on = has(joystick, "C") ? look(kSega) : look(kNintendo); !on.empty()) {
      return on;
    }
  }
  return look(kNames);
}

// The keys of a keypad beside the stick, which no gamepad has.
bool on_keypad(std::string_view part) {
  return part.starts_with("Keypad") || part.starts_with("Mouse") ||
         std::ranges::none_of(part, [](unsigned char c) { return std::isalpha(c) != 0; });
}

// Not `bind`: with standard types for arguments, std::bind would be the better match wherever <functional> is in.
void add_binding(Bindings& bindings, const std::string& control, const std::string& pad) {
  auto& binding = bindings[control];
  binding += (binding.empty() ? "" : ", ") + pad;
}

void bind_joystick(Bindings& bindings, const Joystick& joystick, int number) {
  const std::string pad = "Pad" + std::to_string(number) + " ";
  std::set<std::string_view> used;
  std::vector<std::string> others; // the buttons without a name of their own
  for (const auto& part : joystick.parts) {
    const auto control = joystick.prefix + part;
    if (part == "Up" || part == "Down" || part == "Left" || part == "Right") {
      add_binding(bindings, control, pad + part + ", " + pad + "LStick" + part);
    } else if (const auto on = by_name(joystick, part); !on.empty()) {
      used.insert(on);
      add_binding(bindings, control, pad + std::string(on));
    } else if (!on_keypad(part)) {
      others.push_back(control);
    }
  }
  static constexpr std::array<std::string_view, 6> kButtons = {"A", "B", "X", "Y", "LB", "RB"};
  auto next = kButtons.begin();
  for (const auto& control : others) {
    while (next != kButtons.end() && used.contains(*next)) {
      ++next;
    }
    if (next == kButtons.end()) {
      return;
    }
    add_binding(bindings, control, pad + std::string(*next++));
  }
}

// The machine's mouse buttons, where the core leaves them without a binding: "Mouse Left", "P1 Mouse Left".
void bind_mouse(Bindings& bindings, const emu::ControllerDefinition& controls) {
  for (const std::string button : {"Mouse Left", "Mouse Middle", "Mouse Right"}) {
    const auto& all = controls.buttons();
    const auto at = std::ranges::find_if(all, [&](const auto& b) { return b.name.ends_with(button); });
    if (at != all.end() && bindings[at->name].empty()) {
      bindings[at->name] = button;
    }
  }
}

} // namespace

Bindings default_bindings(const Bindings& cores_own, const emu::ControllerDefinition& controls) {
  auto bindings = cores_own;
  bind_mouse(bindings, controls);
  const auto found = joysticks(cores_own, controls);
  for (const bool lettered : {false, true}) { // the STE's pads have sockets of their own: they start from Pad1 again
    const auto counts = [lettered](const Joystick& j) { return j.prefix.starts_with("Pad ") == lettered; };
    std::set<int> taken;
    for (const auto& joystick : found) {
      if (counts(joystick) && joystick.pad != 0) {
        taken.insert(joystick.pad);
      }
    }
    int number = 1;
    for (const auto& joystick : found) {
      if (!counts(joystick) || joystick.pad != 0) {
        continue;
      }
      while (taken.contains(number)) {
        ++number;
      }
      if (number > kPads) {
        break;
      }
      bind_joystick(bindings, joystick, number++);
    }
  }
  return bindings;
}

Bindings changed_bindings(const Bindings& now, const Bindings& defaults) {
  Bindings changed;
  for (const auto& [control, binding] : now) {
    const auto before = defaults.find(control);
    if (Binding::parse(binding) != Binding::parse(before == defaults.end() ? std::string() : before->second)) {
      changed[control] = binding;
    }
  }
  return changed;
}

} // namespace vitrine::host
