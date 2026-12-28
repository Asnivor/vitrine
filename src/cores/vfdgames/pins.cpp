// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/vfdgames/pins.h"

#include <algorithm>
#include <stdexcept>
#include <string>

namespace vitrine::cores::vfdgames {
namespace {

[[noreturn]] void refuse(std::string_view word) {
  throw std::runtime_error("A game's table names a pin that isn't there: " + std::string(word));
}

[[nodiscard]] int digit(char c) { return c >= '0' && c <= '9' ? c - '0' : -1; }

[[nodiscard]] int read_pin(std::string_view word, Family family) {
  if (word == "INT" || word == "INT0") {
    return kInt0;
  }
  if (word == "INT1") {
    return kInt1;
  }
  if (word == "RESET") {
    return kReset;
  }
  if (word.size() < 2) {
    refuse(word);
  }
  if (family == Family::Nec) {
    const int port = word[0] - 'A';
    const int bit = digit(word[1]);
    if (word.size() != 2 || port < 0 || port > 8 || bit < 0 || bit > 3) {
      refuse(word);
    }
    return port * 4 + bit;
  }
  if (family == Family::Mitsubishi && word[0] != 'D') {
    constexpr std::string_view kPorts = "SSFGUKT";
    const std::size_t port = kPorts.find(word[0]);
    const int bit = digit(word[1]);
    if (word.size() != 2 || port == std::string_view::npos || bit < 0 || bit > (word[0] == 'S' ? 7 : 3)) {
      refuse(word);
    }
    return static_cast<int>(port) * 4 + bit;
  }
  int pin = 0;
  if (word[0] == 'R') { // the port's digit and the bit's
    if (word.size() != 3 || digit(word[1]) < 0 || digit(word[1]) > 7 || digit(word[2]) < 0 || digit(word[2]) > 3) {
      refuse(word);
    }
    return digit(word[1]) * 4 + digit(word[2]);
  }
  for (const char c : word.substr(1)) {
    if (digit(c) < 0) {
      refuse(word);
    }
    pin = pin * 10 + digit(c);
  }
  if (word[0] != 'D' || pin > 15) {
    refuse(word);
  }
  return kFirstD + pin;
}

template <class Take>
void each_word(std::string_view list, Take&& take) {
  while (!list.empty()) {
    const std::size_t end = std::min(list.find(' '), list.size());
    if (end != 0) {
      take(list.substr(0, end));
    }
    list.remove_prefix(std::min(end + 1, list.size()));
  }
}

} // namespace

std::vector<int> read_pins(std::string_view list, Family family) {
  std::vector<int> pins;
  each_word(list, [&](std::string_view word) {
    if (word == ".") {
      pins.push_back(kNoPin);
      return;
    }
    const std::size_t dash = word.find('-');
    const int first = read_pin(word.substr(0, dash), family);
    const int last = dash == std::string_view::npos ? first : read_pin(word.substr(dash + 1), family);
    for (int pin = first; pin <= last; ++pin) {
      pins.push_back(pin);
    }
  });
  return pins;
}

std::uint64_t pin_mask(std::string_view list, Family family) {
  std::uint64_t mask = 0;
  for (const int pin : read_pins(list, family)) {
    mask |= pin == kNoPin ? 0 : std::uint64_t{1} << pin;
  }
  return mask;
}

Wiring::Wiring(std::string_view grids, std::string_view plates, std::string_view strobes, std::string_view speaker,
               Family family, std::string_view plates_too) {
  const auto connect = [&](std::string_view list, auto&& add) {
    const std::vector<int> pins = read_pins(list, family);
    for (std::size_t index = 0; index < pins.size(); ++index) {
      if (pins[index] >= kPins) {
        refuse(list);
      }
      if (pins[index] != kNoPin) {
        each_value(pins[index], [&](Lines& lines) { add(lines, index); });
      }
    }
    return pins.size();
  };
  grid_count_ = connect(grids, [](Lines& lines, std::size_t index) { lines.grids |= 1u << index; });
  for (const std::string_view list : {plates, plates_too}) {
    connect(list, [](Lines& lines, std::size_t index) { lines.plates |= std::uint64_t{1} << index; });
  }
  connect(strobes, [](Lines& lines, std::size_t index) { lines.strobes |= 1u << index; });
  int pushing = 0;
  int pulling = 0;
  each_word(speaker, [&](std::string_view word) {
    const bool other_lead = word.starts_with('~');
    const int step = other_lead ? -1 : 1;
    ++(other_lead ? pulling : pushing);
    connect(other_lead ? word.substr(1) : word, [&](Lines& lines, std::size_t) { lines.speaker += step; });
  });
  loudest_ = std::max({pushing, pulling, 1});
}

} // namespace vitrine::cores::vfdgames
