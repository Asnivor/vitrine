// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The SingleStepTests SPC700 set (github.com/SingleStepTests/spc700, MIT): 1000 random cases for each opcode with the
// state before and after and every cycle on the bus. The whole set is local, in tests/data/local/spc700/v1; two cases
// of each file are committed in tests/data/spc700 under the set's licence.

#include "devices/cpu/spc700/spc700.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace {

using vitrine::devices::Spc700;

const std::filesystem::path kData = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data";
constexpr int kNothing = -1; // the set's null

struct Cycle {
  int address = kNothing;
  int value = kNothing;
  std::string kind;
};
struct State {
  int pc = 0, a = 0, x = 0, y = 0, sp = 0, psw = 0;
  std::vector<std::pair<int, int>> ram;
};
struct Case {
  std::string name;
  State before, after;
  std::vector<Cycle> cycles;
};

// For the files' fixed shape: separators are passed over.
class Reader {
public:
  explicit Reader(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    text_.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    accept('[');
  }

  bool next_case(Case& test) {
    if (!accept('{')) {
      return false;
    }
    test = {};
    while (!accept('}')) {
      const std::string key = word();
      if (key == "name") {
        test.name = word();
      } else if (key == "initial") {
        state(test.before);
      } else if (key == "final") {
        state(test.after);
      } else {
        accept('[');
        while (accept('[')) {
          Cycle cycle;
          cycle.address = number();
          cycle.value = number();
          cycle.kind = word();
          accept(']');
          test.cycles.push_back(std::move(cycle));
        }
        accept(']');
      }
    }
    return true;
  }

private:
  bool accept(char wanted) {
    while (at_ < text_.size() &&
           (std::isspace(static_cast<unsigned char>(text_[at_])) != 0 || text_[at_] == ',' || text_[at_] == ':')) {
      ++at_;
    }
    if (at_ >= text_.size() || text_[at_] != wanted) {
      return false;
    }
    ++at_;
    return true;
  }
  std::string word() {
    accept('"');
    const auto end = std::min(text_.find('"', at_), text_.size());
    std::string found = text_.substr(at_, end - at_);
    at_ = std::min(end + 1, text_.size());
    return found;
  }
  int number() {
    if (accept('n')) {
      at_ += 3; // null
      return kNothing;
    }
    int value = 0;
    while (at_ < text_.size() && std::isdigit(static_cast<unsigned char>(text_[at_])) != 0) {
      value = value * 10 + (text_[at_++] - '0');
    }
    return value;
  }
  void state(State& state) {
    accept('{');
    while (!accept('}')) {
      const std::string key = word();
      if (key == "ram") {
        accept('[');
        while (accept('[')) {
          const int address = number();
          state.ram.emplace_back(address, number());
          accept(']');
        }
        accept(']');
        continue;
      }
      const int value = number();
      (key == "pc"   ? state.pc
       : key == "a"  ? state.a
       : key == "x"  ? state.x
       : key == "y"  ? state.y
       : key == "sp" ? state.sp
                     : state.psw) = value;
    }
  }

  std::string text_;
  std::size_t at_ = 0;
};

// What went wrong, or nothing.
std::string run_case(const Case& test) {
  static std::vector<std::uint8_t> memory(0x10000);
  const auto byte = [](int value) { return static_cast<std::uint8_t>(value); };
  for (const auto& [address, value] : test.before.ram) {
    memory[static_cast<std::size_t>(address)] = byte(value);
  }
  Spc700 cpu;
  cpu.reset(static_cast<std::uint16_t>(test.before.pc));
  cpu.a = byte(test.before.a);
  cpu.x = byte(test.before.x);
  cpu.y = byte(test.before.y);
  cpu.s = byte(test.before.sp);
  cpu.psw = byte(test.before.psw);
  for (std::size_t index = 0; index < test.cycles.size(); ++index) {
    const Cycle& wanted = test.cycles[index];
    const Spc700::Cycle now = cpu.cycle();
    const char* kind = now.bus == Spc700::Bus::Idle ? "wait" : now.bus == Spc700::Bus::Read ? "read" : "write";
    if (wanted.kind != kind || (now.bus != Spc700::Bus::Idle && wanted.address != now.address) ||
        (now.bus == Spc700::Bus::Write && wanted.value != now.value)) {
      return std::format("cycle {}: {} {:04X} {:02X}, not {} {:04X} {:02X}", index, kind, now.address, now.value,
                         wanted.kind, wanted.address, wanted.value);
    }
    if (now.bus == Spc700::Bus::Write) {
      memory[now.address] = now.value;
    }
    cpu.complete(now.bus == Spc700::Bus::Read ? memory[now.address] : std::uint8_t{0});
  }
  const State& after = test.after;
  if (cpu.a != after.a || cpu.x != after.x || cpu.y != after.y || cpu.s != after.sp || cpu.psw != after.psw ||
      cpu.pc != after.pc) {
    return std::format(
        "A {:02X} X {:02X} Y {:02X} S {:02X} P {:02X} PC {:04X}, not {:02X} {:02X} {:02X} {:02X} {:02X} {:04X}", cpu.a,
        cpu.x, cpu.y, cpu.s, cpu.psw, cpu.pc, after.a, after.x, after.y, after.sp, after.psw, after.pc);
  }
  for (const auto& [address, value] : after.ram) {
    if (memory[static_cast<std::size_t>(address)] != value) {
      return std::format("{:04X} holds {:02X}, not {:02X}", address, memory[static_cast<std::size_t>(address)], value);
    }
  }
  return {};
}

// The first fault of a file, and how many there are.
void run_file(const std::filesystem::path& path) {
  Reader reader(path);
  Case test;
  int faults = 0;
  int cases = 0;
  std::string first;
  while (reader.next_case(test)) {
    ++cases;
    const std::string fault = run_case(test);
    if (!fault.empty() && faults++ == 0) {
      first = test.name + ": " + fault;
    }
  }
  INFO(path.filename().string() << ", " << cases << " cases; " << first);
  CHECK(cases > 0);
  CHECK(faults == 0);
}

} // namespace

TEST_CASE("SPC700: every instruction's cycles and results", "[spc700]") {
  run_file(kData / "spc700/single_step_sample.json");
}

TEST_CASE("SPC700: the whole set of single steps", "[spc700]") {
  const auto folder = kData / "local/spc700/v1";
  if (!std::filesystem::exists(folder)) {
    SKIP("Local data is missing: " << folder.string());
  }
  for (int opcode = 0; opcode < 0x100; ++opcode) {
    run_file(folder / std::format("{:02x}.json", opcode));
  }
}

TEST_CASE("SPC700: a listing", "[spc700]") {
  const auto line = [](std::array<std::uint8_t, 3> bytes) {
    const std::uint8_t raw[3] = {bytes[0], bytes[1], bytes[2]};
    const auto found = vitrine::devices::disassemble_spc700(0xFFC0, raw);
    return found.text + "/" + std::to_string(found.length);
  };
  CHECK(line({0xCD, 0xEF, 0}) == "MOV X,#$EF/2");
  CHECK(line({0x8F, 0xAA, 0xF4}) == "MOV $F4,#$AA/3");
  CHECK(line({0xFA, 0x12, 0x34}) == "MOV $34,$12/3");
  CHECK(line({0xD0, 0xFB, 0}) == "BNE $FFBD/2");
  CHECK(line({0x73, 0x20, 0xFD}) == "BBC $20.3,$FFC0/3");
  CHECK(line({0xAA, 0x34, 0x72}) == "MOV1 C,$1234.3/3");
  CHECK(line({0x9C, 0, 0}) == "DEC A/1");
  CHECK(line({0xF1, 0, 0}) == "TCALL 15/1");
}
