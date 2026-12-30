// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Gigatron with its own ROM (v5a): the menu, Tiny BASIC typed at through the keyboard's adapter, a game started
// with the controller, and a program file.

#include "cores/shared/tests/test_machine.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <set>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::check_controls;
using cores::testing::kLocalData;
using cores::testing::TestMachine;

// How many colours the picture has, and whether a dot of it is `colour`.
std::set<std::uint32_t> colours(TestMachine& machine) {
  const auto view = machine.session().core().video();
  std::set<std::uint32_t> seen;
  for (int y = 0; y < view.height; y += 4) {
    for (int x = 0; x < view.width; ++x) {
      seen.insert(view.pixels[y * view.pitch + x]);
    }
  }
  return seen;
}

std::vector<std::uint32_t> picture(TestMachine& machine) {
  const auto view = machine.session().core().video();
  std::vector<std::uint32_t> dots;
  for (int y = 0; y < view.height; ++y) {
    dots.insert(dots.end(), view.pixels + y * view.pitch, view.pixels + y * view.pitch + view.width);
  }
  return dots;
}

void type(TestMachine& machine, std::string_view script, int frames) {
  auto& session = machine.session();
  host::Typist typist(session.core(), "gigatron");
  typist.type(script);
  for (int frame = 0; frame < frames; ++frame) {
    auto input = session.make_input();
    typist.fill(input);
    session.run_frame(input);
  }
}

// The picture's first dot.
constexpr std::uint16_t kVideoTop = 0x0800;

} // namespace

TEST_CASE("Gigatron: the menu, and Tiny BASIC through the keyboard", "[gigatron][local]") {
  TestMachine machine("gigatron", "");
  check_controls(machine);
  machine.run(300);
  CHECK(colours(machine).size() >= 3); // the menu: blue, white, yellow
  // BASIC is the fourth of the second column
  type(machine, "{P1 Right}~20{P1 Down}~20{P1 Down}~20{P1 Down}~20{P1 A}", 400);
  // a program that pokes the top-left dot of the picture, which is at 0800
  type(machine, "POKE 2048,63\n", 300);
  CHECK(machine.peek(kVideoTop, "RAM") == 63);
}

TEST_CASE("Gigatron: a game from the menu takes over the picture", "[gigatron][local]") {
  TestMachine machine("gigatron", "");
  machine.run(300);
  type(machine, "{P1 Down}~20{P1 A}", 400); // Racer
  CHECK(colours(machine).size() >= 8);
  const auto before = picture(machine);
  machine.run(30);
  CHECK(picture(machine) != before); // the road moves
}

TEST_CASE("Gigatron: a program file starts by itself", "[gigatron][local]") {
  TestMachine machine("gigatron", "");
  machine.insert_file("program", kLocalData / "modern/gigatron/Queens.gt1");
  machine.run(900);
  // the eight queens' program counts its solutions on the screen in white on the menu's blue: the picture has both,
  // and the menu's yellow is gone
  const auto seen = colours(machine);
  CHECK(seen.size() >= 2);
  CHECK(!seen.contains(0xFFFFFF00u));
  CHECK_THROWS(machine.insert("program", std::vector<std::uint8_t>{1, 2}, "bad.gt1"));
}

TEST_CASE("Gigatron: debugger services, trace and instruction decoding", "[gigatron][debugger][local]") {
  TestMachine machine("gigatron", "");
  auto& core = machine.session().core();
  REQUIRE(core.service<emu::Debuggable>() != nullptr);
  REQUIRE(core.service<emu::Disassembler>() != nullptr);
  REQUIRE(core.service<emu::Tracer>() != nullptr);
  REQUIRE(core.service<emu::ExecHooks>() != nullptr);

  int traced = 0;
  int executed = 0;
  core.service<emu::Tracer>()->set_trace_sink([&](const emu::TraceLine& line) {
    if (!line.registers.empty()) {
      ++traced;
    }
  });
  core.service<emu::ExecHooks>()->set_exec_hook([&](std::uint64_t) { ++executed; });
  machine.run(1);
  core.service<emu::Tracer>()->set_trace_sink({});
  core.service<emu::ExecHooks>()->set_exec_hook({});
  CHECK(traced == executed);
  CHECK(traced > 100);

  auto* debug = core.service<emu::Debuggable>();
  REQUIRE(debug->set_register("A", 0x55));
  const auto registers = debug->registers();
  CHECK(std::find_if(registers.begin(), registers.end(), [](const emu::RegisterValue& r) { return r.name == "PC"; }) !=
        registers.end());
  const auto instruction = core.service<emu::Disassembler>()->disassemble(0);
  CHECK(instruction.length == 1);      // a word of the ROM
  CHECK(instruction.text == "ld $00"); // as every version of the ROM begins
}
