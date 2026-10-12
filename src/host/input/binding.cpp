// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/input/binding.h"

#include <algorithm>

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

std::vector<std::string_view> split(std::string_view s, char sep) {
  std::vector<std::string_view> parts;
  std::size_t start = 0;
  while (start <= s.size()) {
    const auto at = s.find(sep, start);
    const auto end = at == std::string_view::npos ? s.size() : at;
    parts.push_back(s.substr(start, end - start));
    start = end + 1;
  }
  return parts;
}

} // namespace

Binding Binding::parse(std::string_view text) {
  Binding b;
  for (const auto alternative : split(text, ',')) {
    std::vector<std::string> chord;
    // A literal "+" key would be ambiguous; SDL names it "=" / "Keypad +", so this never arises.
    for (const auto part : split(alternative, '+')) {
      const auto name = trim(part);
      if (!name.empty()) {
        chord.emplace_back(name);
      }
    }
    if (!chord.empty()) {
      b.alternatives_.push_back(std::move(chord));
    }
  }
  return b;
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

std::string Binding::to_string() const {
  std::string out;
  for (const auto& chord : alternatives_) {
    if (!out.empty()) {
      out += ", ";
    }
    for (std::size_t i = 0; i < chord.size(); ++i) {
      if (i != 0) {
        out += '+';
      }
      out += chord[i];
    }
  }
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
