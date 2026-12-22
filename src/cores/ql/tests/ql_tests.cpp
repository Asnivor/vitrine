// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ql/ql.h"
#include "cores/ql/tests/ql_machine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

namespace vitrine::cores {
namespace {

using ql::QlMachine;

constexpr std::string_view kModels[] = {"ql", "ql_us", "ql_de", "ql_es", "ql_it", "ql_gr"};
constexpr std::uint32_t kCode = 0x38000; // free memory once SuperBASIC is running

// The 68008's cycles for each pass of a loop of `body` closed by DBRA D0, code in the QL's own RAM, interrupts off:
// the mean over 100 frames of loops of 64 passes, without each loop's last.
double cycles_per_pass(QlMachine& ql, const std::vector<std::uint16_t>& body) {
  std::vector<std::uint16_t> code{0x41f9, 0x0003, 0x0000, // LEA $30000,A0
                                  0x43f9, 0x0003, 0x4000, // LEA $34000,A1
                                  0x703f};                // MOVEQ #63,D0
  const auto address = [&] { return static_cast<std::uint32_t>(kCode + code.size() * 2); };
  const auto loop = address();
  code.insert(code.end(), body.begin(), body.end());
  const auto back = static_cast<std::uint16_t>(loop - (address() + 2));
  code.insert(code.end(), {0x51c8, back}); // DBRA D0,loop
  const auto end = address();
  code.insert(code.end(), {0x6000, static_cast<std::uint16_t>(kCode - (end + 2))}); // BRA start
  auto* bus = ql.memory("System Bus");
  for (std::size_t i = 0; i < code.size(); ++i) {
    bus->poke(kCode + i * 2, static_cast<std::uint8_t>(code[i] >> 8));
    bus->poke(kCode + i * 2 + 1, static_cast<std::uint8_t>(code[i]));
  }
  auto* debug = ql.service<emu::Debuggable>();
  std::uint64_t first = 0;
  std::uint64_t last = 0;
  std::uint64_t cycles = 0;
  int passes = 0;
  ql.service<emu::ExecHooks>()->set_exec_hook([&](std::uint64_t at) {
    if (at == loop) {
      last = debug->total_cycles();
      first = first == 0 ? last : first;
    } else if (at == end && first != 0) {
      cycles += last - first;
      passes += 63;
      first = 0;
    }
  });
  debug->set_register("SR", 0x2700);
  debug->set_register("PC", kCode);
  ql.run(100);
  ql.service<emu::ExecHooks>()->set_exec_hook({});
  REQUIRE(passes > 0);
  return static_cast<double>(cycles) / passes;
}

} // namespace

TEST_CASE("QL: every model starts SuperBASIC and obeys a typed line (local)", "[ql]") {
  const auto model = GENERATE(from_range(std::begin(kModels), std::end(kModels)));
  CAPTURE(model);
  QlMachine ql({{"model", std::string(model)}});
  if (!ql.ready()) {
    SKIP("The QL's ROMs are not in tests/data/local/firmware/ql");
  }
  ql.start_basic();
  ql.type("POKE 229376,77\n");
  ql.run(20);
  CHECK(ql.peek(229376) == 77);
}

TEST_CASE("QL: every system ROM starts SuperBASIC (local)", "[ql]") {
  const auto [model, setting, rom] = GENERATE(table<std::string, std::string, std::string>({{"ql", "rom", "js"},
                                                                                            {"ql", "rom", "jm"},
                                                                                            {"ql", "rom", "ah"},
                                                                                            {"ql", "rom", "tb"},
                                                                                            {"ql", "rom", "minerva"},
                                                                                            {"ql_de", "rom_de", "mf"},
                                                                                            {"ql_de", "rom_de", "minerva"}}));
  CAPTURE(model, rom);
  QlMachine ql({{"model", model}, {setting, rom}});
  if (!ql.ready()) {
    SKIP("The QL's ROMs are not in tests/data/local/firmware/ql");
  }
  ql.start_basic();
  ql.type("POKE 229376,77\n");
  ql.run(20);
  CHECK(ql.peek(229376) == 77);
}

TEST_CASE("QL: loops in its own RAM run at a real QL's speed (local)", "[ql]") {
  // Measured on a real QL as counts of 64 passes in 500 frames (docs/ql.md §2); each count has about 210 cycles
  // of the program's own.
  struct Loop {
    const char* name;
    std::vector<std::uint16_t> body;
    double count;
  };
  const Loop loop = GENERATE(Loop{"DBRA", {}, 33251}, Loop{"MOVE.B (A0)+,(A1)+", {0x12d8}, 17625},
                             Loop{"MOVE.B D4,(A1)+", {0x12c4}, 19867}, Loop{"MOVE.B (A0)+,D4", {0x1818}, 20316},
                             Loop{"MOVE.W (A0)+,(A1)+", {0x32d8}, 14231}, Loop{"MOVE.W D4,(A0)+", {0x30c4}, 17443});
  CAPTURE(loop.name);
  QlMachine ql({});
  if (!ql.ready()) {
    SKIP("The QL's ROMs are not in tests/data/local/firmware/ql");
  }
  ql.start_basic();
  constexpr double kFiveHundredFrames = 500 * 149760.0;
  const double measured = (kFiveHundredFrames / loop.count - 210) / 64;
  CHECK(cycles_per_pass(ql, loop.body) == Catch::Approx(measured).epsilon(0.005));
}

} // namespace vitrine::cores
