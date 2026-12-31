// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The PC-1500 with Sharp's ROM: its first question, BASIC's arithmetic, the memory that each module gives, a program
// stopped by the ON key, the power keys, and a replay from a state.

#include "cores/shared/tests/test_machine.h"
#include "host/typing/loading.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::check_controls;
using cores::testing::TestMachine;

// The line on the display, as the system keeps it in characters: an answer is at 7A10, a line being edited or listed
// begins at 7A08. The bytes round it are not text.
std::string shown(TestMachine& machine) {
  std::string text;
  for (std::uint16_t at = 0x7A00; at < 0x7A60; ++at) {
    const auto byte = machine.peek(at, "RAM");
    text += byte >= 0x20 && byte < 0x7F ? static_cast<char>(byte) : '.';
  }
  return text;
}

void type(TestMachine& machine, std::string_view script, int frames) {
  auto& session = machine.session();
  host::Typist typist(session.core(), "pc1500");
  typist.type(script);
  for (int frame = 0; frame < frames; ++frame) {
    auto input = session.make_input();
    typist.fill(input);
    session.run_frame(input);
  }
}

// The machine asks "NEW0? :CHECK" when its memory is new: CL and NEW0 answer it.
void start(TestMachine& machine) {
  machine.run(100);
  type(machine, "{Key CL}NEW{Key 0}\n", 130);
}

} // namespace

TEST_CASE("PC-1500: the first question, and BASIC's arithmetic", "[pc1500][local]") {
  TestMachine machine("pc1500", "", {{"ce150", false}});
  check_controls(machine);
  machine.run(100);
  CHECK(shown(machine).find("NEW0? :CHECK") != std::string::npos);
  CHECK(machine.lit_pixels() > 100);
  type(machine, "{Key CL}NEW{Key 0}\n", 130);
  type(machine, "PRINT 355/113\n", 400);
  INFO(shown(machine));
  CHECK(shown(machine).find("3.14159292") != std::string::npos);
  // the marks that SHIFT gives, in the line being typed (the system keeps it at 7BB0): a shifted mark is two keys,
  // and each key takes twenty frames
  type(machine, "A$=\"X;Y\":?<>,@^", 700);
  std::string line;
  for (std::uint16_t at = 0x7BB0; at < 0x7BC0; ++at) {
    line += static_cast<char>(machine.peek(at, "RAM"));
  }
  INFO(line);
  CHECK(line.find("A$=\"X;Y\":?<>,@^") == 0);
}

TEST_CASE("PC-1500: each module's memory", "[pc1500][local]") {
  const std::pair<const char*, const char*> kModules[] = {
      {"none", "1850"}, {"ce151", "5946"}, {"ce155", "10042"}, {"ce161", "18234"}};
  for (const auto& [module, bytes] : kModules) {
    TestMachine machine("pc1500", "", {{"memory", module}, {"ce150", false}});
    start(machine);
    type(machine, "MEM\n", 150);
    INFO(module << ": " << shown(machine));
    CHECK(shown(machine).find(bytes) != std::string::npos);
  }
}

TEST_CASE("PC-1500: a program sounds and counts until ON breaks it; OFF and ON keep it", "[pc1500][local]") {
  TestMachine machine("pc1500", "", {{"ce150", false}});
  start(machine);
  type(machine, "10 BEEP 1:FOR I=1 TO 9999:NEXT I\n{Key MODE}RUN\n", 1100);
  machine.press({"Key ON"}, 10, 40);
  // the loop would run for minutes: an answer now says that ON stopped it
  type(machine, "{Key CL}PRINT 6*7\n", 400);
  INFO(shown(machine));
  CHECK(shown(machine).find("42") != std::string::npos);
  const int lit = machine.lit_pixels();
  CHECK(lit > 0);
  machine.press({"Key OFF"}, 10, 40);
  CHECK(machine.lit_pixels() < lit); // the glass is blank
  machine.press({"Key ON"}, 10, 60);
  type(machine, "{Key MODE}LIST\n", 200);
  INFO(shown(machine));
  CHECK(shown(machine).find("10:BEEP 1") != std::string::npos);
}

TEST_CASE("PC-1500: a replay from a state", "[pc1500][local]") {
  TestMachine machine("pc1500", "");
  start(machine);
  cores::testing::check_replay(machine, 200, [](int frame) {
    return frame >= 20 && frame < 40 ? std::vector<std::string>{"Key A"} : std::vector<std::string>{};
  });
}

TEST_CASE("PC-1500: debugger services, trace and LH5801 disassembly", "[pc1500][debugger][local]") {
  TestMachine machine("pc1500", "", {{"ce150", false}});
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
  CHECK(std::find_if(registers.begin(), registers.end(), [](const emu::RegisterValue& r) { return r.name == "P"; }) !=
        registers.end());
  const auto instruction = core.service<emu::Disassembler>()->disassemble(0xC000);
  CHECK(instruction.length >= 1);
  CHECK(!instruction.text.empty());
}

TEST_CASE("PC-1500: a program saved on tape through the CE-150 loads again", "[pc1500][local]") {
  TestMachine writer("pc1500", "");
  auto* deck = writer.session().core().service<emu::TapeDeckStatus>();
  if (deck == nullptr) {
    SKIP("the CE-150's ROM is not to hand");
  }
  writer.run(250); // the CE-150 tries its pens first
  type(writer, "{Key CL}NEW{Key 0}\n10 PRINT \"HELLO\"\n", 700);
  const auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  writer.insert("tape", blank->image, "blank.csw");
  writer.press({"Record Tape"});
  type(writer, "CSAVE \"A\"\n", 1800);
  writer.press({"Stop Tape"});
  writer.run(30);
  const auto written = writer.session().core().service<emu::MediaBay>()->written(writer.slot("tape"), 0);
  REQUIRE(written.has_value());
  CHECK(written->image.size() > 1000);

  TestMachine reader("pc1500", "");
  reader.run(250);
  type(reader, "{Key CL}NEW{Key 0}\n", 200);
  reader.insert("tape", written->image, "saved.csw");
  reader.press({"Play Tape"});
  type(reader, "CLOAD \"A\"\n", 2600);
  type(reader, "LIST\n", 400);
  INFO(shown(reader));
  CHECK(shown(reader).find("10:PRINT \"HELLO\"") != std::string::npos);
}

TEST_CASE("PC-1500: a listing is typed in and run", "[pc1500][local]") {
  const std::string listing = "10 A=6*7\r\n20 PRINT A\r\n";
  const std::vector<std::uint8_t> file(listing.begin(), listing.end());
  TestMachine machine("pc1500", "");
  machine.insert("listing", file, "sum.bas");
  const auto& session = machine.session();
  type(machine, host::loading_script(session.factory(), session.sync_settings(), "sum.bas", file), 1500);
  INFO(shown(machine));
  CHECK(shown(machine).find(" 42") != std::string::npos);
}
