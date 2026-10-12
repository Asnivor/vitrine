// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The long Z80 exercisers - zexdoc/zexall and Patrik Rak's z80test suite - run on the bare CPU
// from their ZX Spectrum tapes. The few ROM routines they use are stubbed: RST 10 (print a
// character) is captured, CHAN-OPEN and CLS just return. The test passes when the output has no
// failure and the program ran to its end.
//
// Each takes billions of T-states (zexall over 40 billion), so these are hidden: run them in a
// Release build with
//   vitrine_tests "[z80-exerciser]"            all of them
//   vitrine_tests "zexdoc"                     one
// The tapes are not part of the repository: put them in tests/data/local/z80tests/ or point
// VITRINE_Z80TESTS at a folder holding them. A missing tape skips its test.

#include "devices/cpu/z80/z80.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

namespace {

struct Link;

struct Bus {
  std::array<std::uint8_t, 0x10000> mem{};
  std::string output;
  int pending_params = 0;  // RST 10 control codes take parameters (AT y,x; INK n ...)
  bool finished = false;
  std::uint16_t stray_rom_call = 0;
  vitrine::devices::Z80<Link>* cpu = nullptr;
};

struct Link {
  Bus* bus;
  std::uint8_t FetchMemory(std::uint16_t a) { return bus->mem[a]; }
  std::uint8_t ReadMemory(std::uint16_t a) { return bus->mem[a]; }
  void WriteMemory(std::uint16_t a, std::uint8_t v) {
    if (a >= 0x4000) {
      bus->mem[a] = v;
    }
  }
  std::uint8_t ReadHardware(std::uint16_t) { return 0xBF; }  // no keys pressed, EAR low
  void WriteHardware(std::uint16_t, std::uint8_t) {}
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t pc);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};

using Cpu = vitrine::devices::Z80<Link>;

constexpr std::uint16_t kPrint = 0x0010;
constexpr std::uint16_t kChanOpen = 0x1601;
constexpr std::uint16_t kCls = 0x0D6B;

void Link::OnExecFetch(std::uint16_t pc) {
  if (pc >= 0x4000) {
    return;
  }
  if (pc == kPrint) {
    const auto ch = static_cast<char>(bus->cpu->Regs[Cpu::A]);
    if (bus->pending_params > 0) {
      --bus->pending_params;
    } else if (ch == 13) {
      bus->output += '\n';
    } else if (ch >= 16 && ch <= 21) {
      bus->pending_params = 1;  // INK, PAPER, FLASH, BRIGHT, INVERSE, OVER
    } else if (ch == 22) {
      bus->pending_params = 2;  // AT
    } else if (ch == 23) {
      bus->pending_params = 2;  // TAB
    } else if (ch >= 32 && ch < 127) {
      bus->output += ch;
    }
  } else if (pc != kChanOpen && pc != kCls) {
    // Back into the ROM: the program has finished (returned to BASIC, or JP 0).
    bus->finished = true;
    if (pc != 0x0000) {
      bus->stray_rom_call = pc;
    }
  }
}

std::optional<std::filesystem::path> find_tape(const std::string& name) {
  std::vector<std::filesystem::path> dirs;
  if (const char* env = std::getenv("VITRINE_Z80TESTS")) {
    dirs.emplace_back(env);
  }
  dirs.push_back(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/z80tests");
  for (const auto& d : dirs) {
    const auto p = d / name;
    std::error_code ec;
    if (std::filesystem::exists(p, ec)) {
      return p;
    }
  }
  return std::nullopt;
}

struct CodeBlock {
  std::uint16_t start = 0;
  std::vector<std::uint8_t> data;
};

// The first CODE block of a .tap: its header gives the load address.
CodeBlock read_code_block(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  const std::vector<std::uint8_t> tap((std::istreambuf_iterator<char>(in)), {});
  std::size_t i = 0;
  std::optional<std::uint16_t> start;
  while (i + 2 <= tap.size()) {
    const std::size_t n = tap[i] | (tap[i + 1] << 8);
    const auto* blk = tap.data() + i + 2;
    if (blk[0] == 0x00 && n >= 19 && blk[1] == 3) {
      start = static_cast<std::uint16_t>(blk[14] | (blk[15] << 8));
    } else if (blk[0] == 0xFF && start) {
      return {*start, std::vector<std::uint8_t>(blk + 1, blk + n - 1)};  // minus flag and checksum
    }
    i += 2 + n;
  }
  throw std::runtime_error("no CODE block in " + path.string());
}

// Loads the code, sets the stubs and runs from the load address until the program returns to the
// ROM or `max_tstates` pass. Returns the printed output.
std::string run_exerciser(const std::string& tape_name, std::int64_t max_tstates, const std::string& done_marker,
                          bool& finished) {
  const auto path = find_tape(tape_name);
  if (!path) {
    SKIP(tape_name + " not found (see the comment at the top of this file)");
  }
  const auto code = read_code_block(*path);
  Bus bus;
  for (std::size_t k = 0; k < code.data.size(); ++k) {
    bus.mem[(code.start + k) & 0xFFFF] = code.data[k];
  }
  for (const auto stub : {kPrint, kChanOpen, kCls}) {
    bus.mem[stub] = 0xC9;  // RET
  }
  // The system variables a program may read: none of these exercisers depends on them.
  Cpu cpu(Link{&bus});
  bus.cpu = &cpu;
  cpu.Regs[Cpu::IRQ_V] = 0x38;
  for (int k = 0; k < 3; ++k) {
    cpu.ExecuteOne();
  }
  cpu.set_reg16(Cpu::PCl, Cpu::PCh, code.start);
  cpu.set_reg16(Cpu::SPl, Cpu::SPh, 0xFF00);
  // A return to BASIC lands here.
  bus.mem[0xFF00] = 0x00;
  bus.mem[0xFF01] = 0x00;
  cpu.SetInterruptMode(1);
  // zexdoc/zexall loop forever once done, so their completion message ends the run too.
  std::size_t checked = 0;
  while (!bus.finished && cpu.TotalExecutedCycles < max_tstates) {
    cpu.ExecuteOne();
    if (bus.output.size() != checked) {
      checked = bus.output.size();
      if (bus.output.find(done_marker) != std::string::npos) {
        bus.finished = true;
      }
    }
  }
  finished = bus.finished;
  if (bus.stray_rom_call != 0) {
    bus.output += "\n[returned to the ROM at " + std::to_string(bus.stray_rom_call) + "]";
  }
  return bus.output;
}

// zex prints "ERROR" against a failing group and "Tests complete" at the end; z80test ends with
// "Result: all tests passed." or "Result: N of M tests failed.".
void check_exerciser(const std::string& tape, const std::string& must_not_contain, const std::string& must_contain) {
  bool finished = false;
  std::int64_t budget = 200'000'000'000LL;
  if (const char* env = std::getenv("VITRINE_Z80TESTS_BUDGET")) {
    budget = std::atoll(env);
  }
  const auto output = run_exerciser(tape, budget, must_contain, finished);
  INFO(output);
  CHECK(finished);
  CHECK(output.find(must_not_contain) == std::string::npos);
  CHECK(output.find(must_contain) != std::string::npos);
}

} // namespace

TEST_CASE("zexdoc", "[.][z80-exerciser]") { check_exerciser("zexdoc.tap", "ERROR", "Tests complete"); }
TEST_CASE("zexall", "[.][z80-exerciser]") { check_exerciser("zexall.tap", "ERROR", "Tests complete"); }
TEST_CASE("z80doc", "[.][z80-exerciser]") { check_exerciser("z80doc.tap", "failed", "all tests passed"); }
TEST_CASE("z80full", "[.][z80-exerciser]") { check_exerciser("z80full.tap", "failed", "all tests passed"); }
TEST_CASE("z80flags", "[.][z80-exerciser]") { check_exerciser("z80flags.tap", "failed", "all tests passed"); }
TEST_CASE("z80ccf", "[.][z80-exerciser]") { check_exerciser("z80ccf.tap", "failed", "all tests passed"); }
TEST_CASE("z80memptr", "[.][z80-exerciser]") { check_exerciser("z80memptr.tap", "failed", "all tests passed"); }
