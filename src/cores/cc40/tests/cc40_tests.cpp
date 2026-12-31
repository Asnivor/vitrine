// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The CC-40 with TI's ROMs: its start, BASIC's arithmetic on the display, and a cartridge's list of programs.

#include "cores/registry.h"
#include "cores/shared/tests/test_machine.h"
#include "host/typing/loading.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace {

using namespace vitrine;
using cores::testing::check_controls;
using cores::testing::kLocalData;
using cores::testing::TestMachine;

// The line that the display shows.
std::string shown(TestMachine& machine) {
  std::string text;
  for (std::uint16_t at = 0; at < 31; ++at) {
    text += static_cast<char>(machine.peek(at, "Display"));
  }
  return text;
}
bool shows(TestMachine& machine, std::string_view text) {
  machine.run(2); // a picture is drawn, and the line read from it
  INFO(shown(machine));
  return shown(machine).find(text) != std::string::npos;
}

void type(TestMachine& machine, std::string_view script, int frames) {
  auto& session = machine.session();
  host::Typist typist(session.core(), "cc40");
  typist.type(script);
  for (int frame = 0; frame < frames; ++frame) {
    auto input = session.make_input();
    typist.fill(input);
    session.run_frame(input);
  }
}

} // namespace

TEST_CASE("CC-40: BASIC keeps a program and runs it", "[cc40][local]") {
  TestMachine machine("cc40", "");
  check_controls(machine);
  machine.run(150);
  type(machine, "\n~60{Key 1}0 A=6*7\n", 300);
  type(machine, "RUN\n", 200);
  type(machine, "PRINT A*1001\n", 300);
  CHECK(shows(machine, "42042"));
}

TEST_CASE("CC-40: a cartridge's programs are listed and the first is run", "[cc40][local]") {
  TestMachine machine("cc40", "");
  const auto cartridge = cores::testing::read_file(kLocalData / "pocket/cc40/games1.bin");
  machine.insert("cartridge", cartridge, "games1.bin");
  const auto* factory = cores::find_core("cc40");
  REQUIRE(factory != nullptr);
  const std::string script =
      host::loading_script(*factory, emu::SettingsValues(factory->sync_schema()), "games1.bin", cartridge);
  REQUIRE(!script.empty());
  type(machine, script, 900);
  // the games' first question
  CHECK(shows(machine, "Use Printer?"));
}

TEST_CASE("CC-40: a BASIC program is there when the machine is next switched on", "[cc40][local]") {
  for (const bool switched_off : {true, false}) {
    INFO((switched_off ? "OFF was pressed" : "it was left on"));
    TestMachine first("cc40", "");
    first.run(150);
    type(first, "\n~60{Key 1}0 A=6*7\n", 300);
    if (switched_off) {
      type(first, "{Key Off}", 60);
    }
    auto* battery = first.session().core().service<emu::SaveRam>();
    REQUIRE(battery != nullptr);
    CHECK(battery->save_ram_name() == "CC-40-18K");
    const auto kept = battery->save_ram();

    TestMachine later("cc40", "");
    later.session().load_save_ram(kept);
    later.run(150);
    CHECK(shows(later, "Memory contents may be lost") != switched_off);
    type(later, "\n~60RUN\n", 300);
    type(later, "PRINT A*1001\n", 300);
    CHECK(shows(later, "42042"));
  }
}

TEST_CASE("CC-40: debugger services, trace and disassembly", "[cc40][debugger][local]") {
  TestMachine machine("cc40", "");
  auto& core = machine.session().core();
  REQUIRE(core.service<emu::Debuggable>() != nullptr);
  REQUIRE(core.service<emu::Disassembler>() != nullptr);
  REQUIRE(core.service<emu::Tracer>() != nullptr);
  REQUIRE(core.service<emu::ExecHooks>() != nullptr);

  int executed = 0;
  int traced = 0;
  core.service<emu::ExecHooks>()->set_exec_hook([&](std::uint64_t) { ++executed; });
  core.service<emu::Tracer>()->set_trace_sink([&](const emu::TraceLine& line) {
    if (!line.registers.empty()) {
      ++traced;
    }
  });
  machine.run(1);
  core.service<emu::ExecHooks>()->set_exec_hook({});
  core.service<emu::Tracer>()->set_trace_sink({});
  CHECK(executed == traced);
  CHECK(executed > 100);

  auto* debug = core.service<emu::Debuggable>();
  REQUIRE(debug->set_register("A", 0x55));
  const auto registers = debug->registers();
  CHECK(std::find_if(registers.begin(), registers.end(), [](const emu::RegisterValue& r) { return r.name == "A"; }) !=
        registers.end());
  const auto instruction = core.service<emu::Disassembler>()->disassemble(0xF800);
  CHECK(instruction.length >= 1);
  CHECK(!instruction.text.empty());
}
