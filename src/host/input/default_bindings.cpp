// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/input/default_bindings.h"

#include "host/input/analogue.h"
#include "host/input/binding.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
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

// ---- analogue controls ----

std::string pad_name(int number) { return "Pad" + std::to_string(number) + " "; }

// A stick that moves a control all the way no longer presses the direction as well, which would put it at its end at
// once.
void give_up_stick(Bindings& bindings, const std::string& prefix, const std::string& pad) {
  for (const std::string direction : {"Up", "Down", "Left", "Right"}) {
    const auto at = bindings.find(prefix + direction);
    if (at == bindings.end()) {
      continue;
    }
    std::string kept;
    for (std::string_view rest = at->second; !rest.empty();) { // the alternatives, by their commas
      const auto comma = rest.find(", ");
      const auto one = rest.substr(0, comma);
      if (one != pad + "LStick" + direction) {
        kept += (kept.empty() ? "" : ", ") + std::string(one);
      }
      rest = comma == std::string_view::npos ? std::string_view{} : rest.substr(comma + 2);
    }
    at->second = kept;
  }
}

// The fire button on a paddle: "P1 Paddle X Fire", "P1 Paddle A Button".
void bind_paddle_button(Bindings& bindings, const emu::ControllerDefinition& controls, const std::string& paddle,
                        const std::string& pad) {
  for (const auto& button : controls.buttons()) {
    if (button.name.starts_with(paddle + " ") && pad_in(bindings[button.name]) == 0) {
      add_binding(bindings, button.name, pad);
    }
  }
}

// "Paddle 3" of the machines that number them through. With keys for the joysticks they are the joysticks' (two or
// three of them each); otherwise each is a player's own.
void bind_numbered_paddles(Bindings& bindings, const emu::ControllerDefinition& controls) {
  std::vector<const emu::ControllerDefinition::Axis*> paddles;
  for (const auto& axis : controls.axes()) {
    if (axis.name.starts_with("Paddle ")) {
      paddles.push_back(&axis);
    }
  }
  if (paddles.empty()) {
    return;
  }
  std::size_t sticks = 0;
  for (const auto& button : controls.buttons()) {
    const int player = emu::player_number(button.name);
    sticks += player > 0 && button.name == "P" + std::to_string(player) + " Left" &&
              (button.category == paddles.front()->category || paddles.front()->category == "Game port");
  }
  const std::size_t each = sticks == 0 ? 1 : std::max<std::size_t>(paddles.size() / sticks, 1);
  constexpr std::array<const char*, 3> kSticks = {"LStickX", "LStickY", "RStickX"};
  for (std::size_t i = 0; i < paddles.size(); ++i) {
    const int number = static_cast<int>(i / each) + 1;
    if (number > kPads || i % each >= kSticks.size() || !bindings[paddles[i]->name].empty()) {
      continue;
    }
    bindings[paddles[i]->name] = pad_name(number) + kSticks[i % each];
    if (sticks != 0) {
      give_up_stick(bindings, "P" + std::to_string(number) + " ", pad_name(number));
    }
  }
}

void bind_axes(Bindings& bindings, const emu::ControllerDefinition& controls) {
  bind_numbered_paddles(bindings, controls);
  std::vector<int> paddle_players;
  for (const auto& axis : controls.axes()) {
    const int player = emu::player_number(axis.name);
    if (axis.category == "Mouse" || player == 0 || player > kPads || points_at_picture(axis.name) ||
        !bindings[axis.name].empty() || has_direction_buttons(controls, axis.name + " ")) {
      continue; // a knob or bat with keys of its own is turned by them, which suits a stick better
    }
    const std::string prefix = "P" + std::to_string(player) + " ";
    if (axis.name.starts_with(prefix + "Paddle")) {
      if (std::ranges::find(paddle_players, player) == paddle_players.end()) {
        paddle_players.push_back(player);
      }
      const auto rank = std::ranges::find(paddle_players, player) - paddle_players.begin();
      const auto pad = pad_name(static_cast<int>(rank) + 1);
      const bool second = axis.name.ends_with(" B") || axis.name.ends_with(" Y");
      bindings[axis.name] = pad + (second ? "RStickX" : "LStickX");
      bind_paddle_button(bindings, controls, axis.name, pad + (second ? "B" : "A"));
      continue;
    }
    const bool vertical = axis.name.ends_with(" Y") || axis.name == prefix + "Y";
    const bool keys = has_direction_buttons(controls, prefix);
    const int own = keys ? pad_in(bindings[prefix + "Left"]) : 0;
    const auto pad = pad_name(own != 0 ? own : player);
    const std::string end = vertical ? "Y" : "X";
    bindings[axis.name] = pad + "LStick" + end + (keys ? "" : ", " + pad + "DPad" + end);
    if (keys) {
      give_up_stick(bindings, prefix, pad);
    }
  }
}

// ---- keys for the first joystick ----

bool only_pads(const Bindings& bindings, const std::string& control) {
  const auto at = bindings.find(control);
  return at == bindings.end() || std::ranges::all_of(Binding::parse(at->second).names(),
                                                     [](const auto& name) { return name.starts_with("Pad"); });
}

std::set<std::string> host_names(const Bindings& bindings) {
  std::set<std::string> out;
  for (const auto& [control, binding] : bindings) {
    for (auto& name : Binding::parse(binding).names()) {
      out.insert(std::move(name));
    }
  }
  return out;
}

// What Pad1 plays: "P1 ", or an Amiga's "P2 ". Empty: nothing.
std::string first_pads_joystick(const Bindings& bindings, const emu::ControllerDefinition& controls) {
  for (const auto& button : controls.buttons()) {
    const auto prefix = std::string(joystick_prefix(button.name));
    if (!prefix.empty() && button.name == prefix + "Left") {
      if (const auto at = bindings.find(button.name); at != bindings.end() && pad_in(at->second) == 1) {
        return prefix;
      }
    }
  }
  for (const auto& axis : controls.axes()) {
    const auto at = bindings.find(axis.name);
    if (at != bindings.end() && at->second.starts_with("Pad1 LStickX, Pad1 DPadX")) {
      return std::string(joystick_prefix(axis.name));
    }
  }
  return {};
}

struct JoystickKeys {
  std::array<const char*, 4> stick; // up, down, left, right
  std::vector<const char*> buttons;
  const char* start;
  const char* select;
};

const std::array<JoystickKeys, 2>& joystick_keys() {
  static const std::array<JoystickKeys, 2> kKeys = {
      {{{"Keypad 8", "Keypad 2", "Keypad 4", "Keypad 6"},
        {"Keypad 0", "Keypad .", "Keypad -", "Keypad *", "Keypad /", "Keypad 5"},
        "Keypad Enter",
        "Keypad Plus"},
       {{"Up", "Down", "Left", "Right"}, {"Right Ctrl", "Right Alt", "Right Shift", "Left Alt"}, "Home", "End"}}};
  return kKeys;
}

// The joystick's controls by these keys, but for the keys in `taken`.
Bindings keys_of_joystick(const JoystickKeys& keys, const std::string& prefix, const std::set<std::string>& taken,
                          const emu::ControllerDefinition& controls) {
  Bindings out;
  constexpr std::array<std::string_view, 4> kDirections = {"Up", "Down", "Left", "Right"};
  auto next = keys.buttons.begin();
  for (const auto& button : controls.buttons()) {
    if (!button.name.starts_with(prefix)) {
      continue;
    }
    const auto part = std::string_view(button.name).substr(prefix.size());
    if (const auto way = std::ranges::find(kDirections, part); way != kDirections.end()) {
      out[button.name] = keys.stick[static_cast<std::size_t>(way - kDirections.begin())];
      continue;
    }
    if (on_keypad(part)) {
      continue;
    }
    const auto on = by_name({}, part);
    const char* key = on == "Start" ? keys.start : on == "Back" ? keys.select : nullptr;
    if (key == nullptr) {
      while (next != keys.buttons.end() && taken.contains(*next)) {
        ++next;
      }
      key = next == keys.buttons.end() ? nullptr : *next++;
    }
    if (key != nullptr && !taken.contains(key)) {
      out[button.name] = key;
    }
  }
  if (!has_direction_buttons(controls, prefix)) {
    for (const auto& axis : controls.axes()) {
      if (axis.name.starts_with(prefix) && axis.category != "Mouse") {
        const std::size_t first = axis.name.ends_with("Y") ? 0 : 2;
        out[axis.name] = std::string(keys.stick[first]) + " to " + keys.stick[first + 1];
      }
    }
  }
  return out;
}

void bind_keys(Bindings& bindings, const emu::ControllerDefinition& controls) {
  const auto prefix = first_pads_joystick(bindings, controls);
  if (prefix.empty() || !only_pads(bindings, prefix + "Left")) {
    return;
  }
  const auto used = host_names(bindings);
  const auto keys = std::ranges::find_if(joystick_keys(), [&](const JoystickKeys& k) {
    return std::ranges::none_of(k.stick, [&](const char* key) { return used.contains(key); });
  });
  if (keys == joystick_keys().end()) {
    return; // the machine has both itself: keyboard_joystick() is for that
  }
  for (const auto& [control, key] : keys_of_joystick(*keys, prefix, used, controls)) {
    if (only_pads(bindings, control)) {
      add_binding(bindings, control, key);
    }
  }
}

// The models of a core share its table of keys, and not all of them have the same. A host key that two of a machine's
// keys name goes to one of them: to the one that has no other, else to the one that names it first. A hexadecimal pad
// beside a keyboard gives way in the same way, and so do the number pads and buttons of hand controllers beside a
// keyboard with figures of its own (the Intellivision's with the ECS), but not their directions.
void share_out_keys(Bindings& bindings, const emu::ControllerDefinition& controls) {
  struct Key {
    std::string control;
    std::vector<std::string> hosts;
    bool pad = false;
    bool controllers = false;
  };
  const auto has = [&controls](std::string_view name) {
    return std::ranges::any_of(controls.buttons(), [name](const auto& button) { return button.name == name; });
  };
  const bool both_have_figures = has("Key 0") && has("P1 0");
  const auto is_direction = [](std::string_view part) {
    return part == "Up" || part == "Down" || part == "Left" || part == "Right";
  };
  std::vector<Key> keys;
  std::map<std::string, const Key*> owners;
  for (const auto& button : controls.buttons()) {
    const bool pad = button.name.starts_with("Pad ") && joystick_prefix(button.name).empty();
    const auto at = bindings.find(button.name);
    const bool controllers = both_have_figures && emu::player_number(button.name) != 0 &&
                             !is_direction(std::string_view(button.name).substr(button.name.find(' ') + 1));
    if (at != bindings.end() && (pad || controllers || button.name.starts_with("Key "))) {
      keys.push_back({button.name, Binding::parse(at->second).alternatives(), pad, controllers});
    }
  }
  std::set<std::string> of_keyboard;
  for (const Key& key : keys) {
    if (key.hosts.empty() || key.pad || key.controllers) {
      continue;
    }
    of_keyboard.insert(key.hosts.begin(), key.hosts.end());
    const Key*& owner = owners[key.hosts.front()];
    if (owner == nullptr || (owner->hosts.size() > 1 && key.hosts.size() == 1)) {
      owner = &key;
    }
  }
  for (const Key& key : keys) {
    std::string kept;
    std::size_t count = 0;
    for (const auto& host : key.hosts) {
      const auto owner = owners.find(host);
      if (key.controllers ? !of_keyboard.contains(host) : owner == owners.end() || owner->second == &key) {
        kept += (kept.empty() ? "" : ", ") + host;
        ++count;
      }
    }
    if (count > 0 && count < key.hosts.size()) {
      bindings[key.control] = kept;
    }
  }
}

} // namespace

Bindings with_function_keys(Bindings bindings) {
  // 0: not an F key
  const auto number = [](std::string_view control) {
    if (control.starts_with("Key ")) {
      control.remove_prefix(4);
    }
    if (control.starts_with("PF")) {
      control.remove_prefix(1);
    }
    if (control.size() < 2 || control.size() > 3 || (control[0] != 'F' && control[0] != 'f')) {
      return 0;
    }
    int n = 0;
    const auto [end, error] = std::from_chars(control.data() + 1, control.data() + control.size(), n);
    if (error != std::errc{} || end != control.data() + control.size() || n > 12) {
      return 0;
    }
    return n == 0 ? 10 : n;
  };
  std::set<std::string> taken;
  for (const auto& [control, binding] : bindings) {
    for (auto& key : Binding::parse(binding).alternatives()) {
      taken.insert(std::move(key));
    }
  }
  for (auto& [control, binding] : bindings) {
    const int n = number(control);
    if (n == 0 || (control.ends_with("0") && !control.ends_with("10") &&
                   bindings.contains(control.substr(0, control.size() - 1) + "10"))) {
      continue;
    }
    if (const auto key = "F" + std::to_string(n); !taken.contains(key)) {
      binding += (binding.empty() ? "" : ", ") + key;
    }
  }
  return bindings;
}

Bindings default_bindings(const Bindings& cores_own, const emu::ControllerDefinition& controls) {
  auto bindings = with_function_keys(cores_own);
  share_out_keys(bindings, controls);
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
  bind_axes(bindings, controls);
  bind_keys(bindings, controls);
  std::erase_if(bindings, [](const auto& b) { return b.second.empty(); });
  return bindings;
}

Bindings keyboard_joystick(const Bindings& bindings, const emu::ControllerDefinition& controls) {
  const auto prefix = first_pads_joystick(bindings, controls);
  return prefix.empty() ? Bindings{} : keys_of_joystick(joystick_keys().back(), prefix, {}, controls);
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
