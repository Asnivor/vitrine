// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/input/binding.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <utility>

namespace vitrine::host {

namespace {

std::string_view trim(std::string_view s) {
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) {
    s.remove_prefix(1);
  }
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) {
    s.remove_suffix(1);
  }
  return s;
}

// Other spellings of the keys that are taken for SDL's own names.
constexpr std::array<std::pair<std::string_view, std::string_view>, 14> kSpellings = {{
    {"Page Up", "PageUp"},
    {"Page Down", "PageDown"},
    {"Caps Lock", "CapsLock"},
    {"Num Lock", "Numlock"},
    {"NumLock", "Numlock"},
    {"Scroll Lock", "ScrollLock"},
    {"Print Screen", "PrintScreen"},
    {"Esc", "Escape"},
    {"Left Control", "Left Ctrl"},
    {"Right Control", "Right Ctrl"},
    {"Backslash", "\\"},
    {"Backquote", "`"},
    {"Grave", "`"},
    {"Keypad Minus", "Keypad -"},
}};

std::string_view sdl_name(std::string_view name) {
  for (const auto& [spelling, sdl] : kSpellings) {
    if (name == spelling) return sdl;
  }
  return name;
}

bool is_gamepad(std::string_view name) {
  if (name.starts_with('-')) { // an axis the other way round
    name.remove_prefix(1);
  }
  constexpr std::string_view kPad = "Pad";
  return name.starts_with(kPad) && name.size() > kPad.size() && name[kPad.size()] >= '0' && name[kPad.size()] <= '9';
}

Binding::Device device_of(const std::vector<std::string>& chord) {
  return std::ranges::any_of(chord, is_gamepad) ? Binding::Device::Gamepad : Binding::Device::Keys;
}

} // namespace

// Alternatives are separated by ',' and a chord's keys by '+'. A ',' standing alone where a key's name is expected
// (at the start, or after ',', '+' or a space, and followed by the end, a space, ',' or '+') is the comma key itself,
// as SDL names it: "," and "Left Shift+," and "A, ," all parse, and "A,,B" is still A or B. The keypad's own two,
// SDL's "Keypad +" and "Keypad ,", become "Keypad Plus" and "Keypad Comma", as the frontend names them.
Binding Binding::parse(std::string_view text) {
  Binding b;
  std::vector<std::string> chord;
  std::string name;
  const auto end_name = [&] {
    const auto t = trim(name);
    if (!t.empty()) {
      chord.emplace_back(sdl_name(t));
    }
    name.clear();
  };
  const auto end_chord = [&] {
    end_name();
    if (!chord.empty()) {
      b.alternatives_.push_back(std::move(chord));
    }
    chord.clear();
  };
  for (std::size_t i = 0; i < text.size(); ++i) {
    const char c = text[i];
    const bool expecting_name = trim(name).empty();
    const char next = i + 1 < text.size() ? text[i + 1] : '\0';
    const bool alone = next == '\0' || next == ' ' || next == ',' || next == '+';
    if ((c == ',' || c == '+') && alone && trim(name) == "Keypad") {
      name = c == '+' ? "Keypad Plus" : "Keypad Comma";
    } else if (c == ',' && expecting_name && alone) {
      name += c;  // the comma key
    } else if (c == ',') {
      end_chord();
    } else if (c == '+') {
      if (!expecting_name) {
        end_name();
      }
    } else {
      name += c;
    }
  }
  end_chord();
  return b;
}

bool is_modifier(std::string_view name) {
  return name == "Shift" || name == "Ctrl" || name == "Alt" || name == "Gui" || name.ends_with(" Shift") ||
         name.ends_with(" Ctrl") || name.ends_with(" Alt") || name.ends_with(" GUI");
}

bool Binding::active(const HostInput& input) const {
  return std::any_of(alternatives_.begin(), alternatives_.end(), [&](const std::vector<std::string>& chord) {
    return std::all_of(chord.begin(), chord.end(), [&](const std::string& name) { return input.is_pressed(name); });
  });
}

const std::vector<std::string>* Binding::matched(const HostInput& input) const {
  const std::vector<std::string>* best = nullptr;
  for (const auto& chord : alternatives_) {
    const bool all = std::all_of(chord.begin(), chord.end(), [&](const std::string& n) { return input.is_pressed(n); });
    if (all && (best == nullptr || chord.size() > best->size())) {
      best = &chord;
    }
  }
  return best;
}

std::vector<std::string> Binding::alternatives() const {
  std::vector<std::string> list;
  for (const auto& chord : alternatives_) {
    std::string& text = list.emplace_back();
    for (std::size_t i = 0; i < chord.size(); ++i) {
      if (i != 0) {
        text += '+';
      }
      text += chord[i];
    }
  }
  return list;
}

std::string Binding::to_string() const {
  std::string out;
  for (const auto& one : alternatives()) {
    out += (out.empty() ? "" : ", ") + one;
  }
  return out;
}

Binding Binding::on(Device device) const {
  Binding out;
  std::ranges::copy_if(alternatives_, std::back_inserter(out.alternatives_),
                       [&](const auto& chord) { return device_of(chord) == device; });
  return out;
}

Binding Binding::replaced(Device device, const Binding& with) const {
  Binding out;
  bool placed = false;
  const auto place = [&] {
    if (!placed) {
      out.alternatives_.insert(out.alternatives_.end(), with.alternatives_.begin(), with.alternatives_.end());
    }
    placed = true;
  };
  for (const auto& chord : alternatives_) {
    if (device_of(chord) == device) {
      place(); // where the old ones were, so that putting a default back is no change
    } else {
      out.alternatives_.push_back(chord);
    }
  }
  place();
  return out;
}

std::vector<std::string> Binding::names() const {
  std::vector<std::string> out;
  for (const auto& chord : alternatives_) {
    out.insert(out.end(), chord.begin(), chord.end());
  }
  return out;
}

} // namespace vitrine::host
