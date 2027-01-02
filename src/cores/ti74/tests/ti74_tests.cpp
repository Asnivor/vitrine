// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The TI-74 and TI-95 with TI's ROMs: what each says at its start, and its arithmetic, read from the display.

#include "cores/shared/tests/test_machine.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>

namespace {

using namespace vitrine;
using cores::testing::check_controls;
using cores::testing::TestMachine;

// The display's characters: the first line's sixteen, then the second's.
std::string shown(TestMachine& machine) {
  machine.run(2); // a picture is drawn, and the characters read from it
  std::string text;
  for (std::uint16_t at = 0; at < 31; ++at) {
    text += static_cast<char>(machine.peek(at, "Display"));
  }
  return text;
}

void type(TestMachine& machine, std::string_view script, int frames) {
  auto& session = machine.session();
  host::Typist typist(session.core(), "ti74");
  typist.type(script);
  for (int frame = 0; frame < frames; ++frame) {
    auto input = session.make_input();
    typist.fill(input);
    session.run_frame(input);
  }
}

} // namespace

TEST_CASE("TI-74: BASIC after the start's warning", "[ti74][local]") {
  TestMachine machine("ti74", "ti74");
  check_controls(machine);
  machine.run(150);
  CHECK(shown(machine).find("Initialized") != std::string::npos);
  type(machine, "\n~60PRINT 6*7\n", 500);
  INFO(shown(machine));
  CHECK(shown(machine).find(" 42") != std::string::npos);
}

TEST_CASE("TI-95: the calculator", "[ti74][local]") {
  TestMachine machine("ti74", "ti95");
  check_controls(machine);
  machine.run(150);
  CHECK(shown(machine).find("MEMORY CLEARED") != std::string::npos);
  type(machine, "{Key CLEAR}~30 6*7=", 400);
  INFO(shown(machine));
  CHECK(shown(machine).find("42.") != std::string::npos);
}

TEST_CASE("TI-74: a BASIC program is there when the machine is next switched on", "[ti74][local]") {
  TestMachine first("ti74", "ti74");
  first.run(150);
  type(first, "\n~60{Key 1}0 PRINT 6*7\n", 400);
  type(first, "{Key OFF}", 60);
  auto* battery = first.session().core().service<emu::SaveRam>();
  REQUIRE(battery != nullptr);
  CHECK(battery->save_ram_name() == "TI-74");

  TestMachine later("ti74", "ti74");
  later.session().load_save_ram(battery->save_ram());
  later.run(150);
  INFO(shown(later));
  CHECK(shown(later).find("Initialized") == std::string::npos);
  type(later, "LIST\n", 200);
  INFO(shown(later));
  CHECK(shown(later).find("10 PRINT 6*7") != std::string::npos);
}

TEST_CASE("TI-95: its memory is as it was left when it is next switched on", "[ti74][local]") {
  TestMachine first("ti74", "ti95");
  first.run(150);
  type(first, "{Key OFF}", 60);
  TestMachine later("ti74", "ti95");
  later.session().load_save_ram(first.session().core().service<emu::SaveRam>()->save_ram());
  later.run(150);
  INFO(shown(later));
  CHECK(shown(later).find("CLEARED") == std::string::npos);
  CHECK(shown(later).find("PROCALC") != std::string::npos);
}

TEST_CASE("TI-74: debugger services, trace and disassembly", "[ti74][debugger][local]") {
  TestMachine machine("ti74", "ti74");
  auto& core = machine.session().core();
  REQUIRE(core.service<emu::Debuggable>() != nullptr);
  REQUIRE(core.service<emu::Disassembler>() != nullptr);
  REQUIRE(core.service<emu::Tracer>() != nullptr);
  REQUIRE(core.service<emu::ExecHooks>() != nullptr);

  auto* debug = core.service<emu::Debuggable>();
  REQUIRE(debug->set_register("A", 0x55));
  const auto registers = debug->registers();
  CHECK(std::find_if(registers.begin(), registers.end(), [](const emu::RegisterValue& r) { return r.name == "PC"; }) !=
        registers.end());

  auto* trace = core.service<emu::Tracer>();
  int trace_lines = 0;
  int executed = 0;
  trace->set_trace_sink([&](const emu::TraceLine& line) {
    if (!line.registers.empty()) {
      ++trace_lines;
    }
  });
  core.service<emu::ExecHooks>()->set_exec_hook([&](std::uint64_t) { ++executed; });
  machine.run(1);
  core.service<emu::ExecHooks>()->set_exec_hook({});
  CHECK(trace_lines == executed);
  CHECK(trace_lines > 0);
  trace->set_trace_sink({});

  auto* disassembler = core.service<emu::Disassembler>();
  const auto instruction = disassembler->disassemble(0xF800);
  CHECK(instruction.length >= 1);
  CHECK(!instruction.text.empty());
}
