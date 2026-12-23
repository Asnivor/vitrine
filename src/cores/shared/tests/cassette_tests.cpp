// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The recorders of a machine: the first keeps the names every core has always used, and a second has its own.

#include "cores/shared/cassette.h"
#include "devices/storage/tape/tape_block.h"
#include "emu/controller.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

using namespace vitrine;

namespace {

std::vector<devices::TapeBlock> no_tape(std::span<const std::uint8_t>, std::string_view) { return {}; }

} // namespace

TEST_CASE("A machine's second recorder has names of its own", "[cassette]") {
  const std::int64_t clock = 0;
  cores::Cassette first({}, no_tape, clock, 1'000'000);
  cores::Cassette second({}, no_tape, clock, 1'000'000, 2);
  CHECK(first.slot().id == "tape");
  CHECK(second.slot().id == "tape2");

  emu::ControllerDefinition controller("Test");
  first.add_buttons(controller);
  second.add_buttons(controller);
  CHECK(controller.find_button("Play Tape").has_value());
  CHECK(controller.find_button("Record Tape 2").has_value());
}
