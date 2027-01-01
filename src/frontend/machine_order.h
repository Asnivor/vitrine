// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <algorithm>
#include <string>
#include <string_view>
#include <tuple>

// The orders that the start screen's list of machines can be in. Without the window's libraries, so that it is tested.
namespace vitrine::frontend {

enum class MachineOrder { Name, Maker, Year };

// As the configuration has it ("launcher/order"); by name if it is something else.
[[nodiscard]] inline MachineOrder machine_order(std::string_view value) {
  return value == "maker" ? MachineOrder::Maker : value == "year" ? MachineOrder::Year : MachineOrder::Name;
}
[[nodiscard]] inline std::string_view to_string(MachineOrder order) {
  return order == MachineOrder::Maker ? "maker" : order == MachineOrder::Year ? "year" : "name";
}

struct ListedMachine {
  std::string name, maker;
  int year = 0; // 0 if it isn't a machine (the jukebox), which comes last in every order
};

// Whether `a` comes before `b`. A maker's machines are in the order of their years, and those of a year by name.
[[nodiscard]] inline bool comes_before(const ListedMachine& a, const ListedMachine& b, MachineOrder order) {
  const auto key = [order](const ListedMachine& m) {
    const auto lower = [](std::string text) {
      std::ranges::transform(text, text.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
      return text;
    };
    return std::tuple(m.year == 0, order == MachineOrder::Maker ? lower(m.maker) : std::string(),
                      order == MachineOrder::Name ? 0 : m.year, lower(m.name));
  };
  return key(a) < key(b);
}

struct MakerAndName {
  std::string maker, name;

  friend bool operator==(const MakerAndName&, const MakerAndName&) = default;
};

// A machine in a list by makers: "Atari" and "2600". The first of several makers; one that the name begins with is
// taken out of it (Apple II), and none is given where it is part of the name's first word (ColecoVision).
[[nodiscard]] inline MakerAndName maker_and_name(const ListedMachine& machine) {
  if (machine.year == 0) {
    return {{}, machine.name};
  }
  const std::string maker = machine.maker.substr(0, std::min(machine.maker.find(" / "), machine.maker.find(", ")));
  if (!machine.name.starts_with(maker)) {
    return {maker, machine.name};
  }
  if (machine.name.size() > maker.size() + 1 && machine.name[maker.size()] == ' ') {
    return {maker, machine.name.substr(maker.size() + 1)};
  }
  return {{}, machine.name};
}

} // namespace vitrine::frontend
