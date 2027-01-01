// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/machine_order.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string>
#include <vector>

using namespace vitrine::frontend;

namespace {

std::string listed(MachineOrder order) {
  std::vector<ListedMachine> machines{{"Jukebox", "Vitrine", 0},      {"Jaguar", "Atari", 1993}, {"ZX81", "Sinclair", 1981},
                                      {"Apple II", "Apple", 1977},    {"2600", "Atari", 1977},   {"Lynx", "Atari", 1989},
                                      {"alphaTronic", "Triumph", 1981}, {"Atom", "Acorn", 1980}};
  std::ranges::sort(machines, [order](const auto& a, const auto& b) { return comes_before(a, b, order); });
  std::string names;
  for (const auto& m : machines) {
    names += (names.empty() ? "" : ", ") + m.name;
  }
  return names;
}

} // namespace

TEST_CASE("The list of machines goes by name, by maker or by year", "[frontend][machine-order]") {
  CHECK(listed(MachineOrder::Name) == "2600, alphaTronic, Apple II, Atom, Jaguar, Lynx, ZX81, Jukebox");
  CHECK(listed(MachineOrder::Maker) == "Atom, Apple II, 2600, Lynx, Jaguar, ZX81, alphaTronic, Jukebox");
  CHECK(listed(MachineOrder::Year) == "2600, Apple II, Atom, alphaTronic, ZX81, Lynx, Jaguar, Jukebox");
}

TEST_CASE("The order of the list is kept as a word", "[frontend][machine-order]") {
  for (const auto order : {MachineOrder::Name, MachineOrder::Maker, MachineOrder::Year}) {
    CHECK(machine_order(to_string(order)) == order);
  }
  CHECK(machine_order("something else") == MachineOrder::Name);
}

TEST_CASE("A maker stands before its machine's name once", "[frontend][machine-order]") {
  CHECK(maker_and_name({"2600", "Atari", 1977}) == MakerAndName{"Atari", "2600"});
  CHECK(maker_and_name({"Apple II", "Apple", 1977}) == MakerAndName{"Apple", "II"});
  CHECK(maker_and_name({"ColecoVision", "Coleco", 1982}) == MakerAndName{"", "ColecoVision"});
  CHECK(maker_and_name({"ZX81", "Sinclair / Timex / Lambda", 1981}) == MakerAndName{"Sinclair", "ZX81"});
  CHECK(maker_and_name({"Vision", "Commodore, Radofin and others", 1981}) == MakerAndName{"Commodore", "Vision"});
  CHECK(maker_and_name({"Jukebox", "Vitrine", 0}) == MakerAndName{"", "Jukebox"});
}
