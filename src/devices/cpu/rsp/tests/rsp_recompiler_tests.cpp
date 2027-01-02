// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/rsp/rsp_recompiler.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <random>
#include <string>
#include <vector>

namespace vitrine::devices::rsp {
namespace {

// What the program asked for, and when.
struct Log {
  const Processor* cpu = nullptr;
  std::uint64_t sum = 0, clock = 0;
  bool broke = false;
  void add(std::uint64_t value) { sum = (sum ^ value) * 0x100000001b3u + (sum >> 32); }
  std::uint32_t rsp_read(unsigned index) {
    add(index << 1 | std::uint64_t{cpu->elapsed()} << 8);
    return static_cast<std::uint32_t>(sum);
  }
  void rsp_write(unsigned index, std::uint32_t value) {
    add(index | std::uint64_t{cpu->elapsed()} << 8 | std::uint64_t{value} << 32);
  }
  void rsp_break() {
    add(99);
    broke = true;
  }
};

std::string difference(const State& a, const State& b) {
  for (std::size_t n = 0; n < 32; ++n) {
    if (a.r[n] != b.r[n]) {
      return "r" + std::to_string(n);
    }
    if (a.v[n] != b.v[n]) {
      return "v" + std::to_string(n);
    }
  }
  return a.pc != b.pc || a.next != b.next                                                         ? "pc"
         : !(a.pipeline == b.pipeline)                                                            ? "pipeline"
         : a.accumulator != b.accumulator                                                         ? "accumulator"
         : a.vco != b.vco || a.vcc != b.vcc || a.vce != b.vce                                     ? "flags"
         : a.input != b.input || a.output != b.output || a.double_precision != b.double_precision ? "division"
         : a.data != b.data                                                                       ? "data"
         : a.code != b.code                                                                       ? "code"
                                                                                                  : "";
}

void put(Processor& cpu, unsigned address, std::uint32_t value) {
  for (unsigned i = 0; i < 4; ++i) {
    cpu.write_byte(address + i, static_cast<std::uint8_t>(value >> (24 - 8 * i)));
  }
}

// An instruction that a program could have; jumps lead not far.
std::uint32_t some_instruction(std::mt19937& random) {
  const auto number = [&](unsigned below) { return static_cast<std::uint32_t>(random() % below); };
  const auto few = [&] { return number(4) == 0 ? number(32) : number(6); }; // mostly registers that others use
  const auto fields = few() << 21 | few() << 16 | few() << 11;
  switch (number(12)) {
  case 0:
  case 1: {
    constexpr std::array<std::uint32_t, 19> kFunctions{0,  2,  3,  4,  6,  7,  32, 33, 34, 35,
                                                       36, 37, 38, 39, 42, 43, 0,  33, 37};
    return fields | number(32) << 6 | kFunctions[number(19)];
  }
  case 2:
  case 3:
    return (8 + number(8)) << 26 | fields << 0 >> 16 << 16 | number(65536);
  case 4: { // jumps
    const auto offset = (number(24) - 12) & 0xffff;
    switch (number(8)) {
    case 0:
      return (2 + number(2)) << 26 | number(1024);
    case 1:
      return few() << 21 | few() << 11 | (8 + number(2));
    case 2:
      return 1U << 26 | few() << 21 | std::array{0U, 1U, 16U, 17U, 5U}[number(5)] << 16 | offset;
    default:
      return (4 + number(4)) << 26 | (fields & 0x3ff0000) | offset;
    }
  }
  case 5:
    return std::array{32U, 33U, 35U, 36U, 37U, 39U}[number(6)] << 26 | (fields & 0x3ff0000) | number(65536);
  case 6:
    return std::array{40U, 41U, 43U}[number(3)] << 26 | (fields & 0x3ff0000) | number(65536);
  case 7:
    return (number(2) == 0 ? 50U : 58U) << 26 | (fields & 0x3ff0000) | number(13) << 11 | number(2048);
  case 8: // moves between the units
    return 18U << 26 | std::array{0U, 2U, 4U, 6U}[number(4)] << 21 | (fields & 0x1ff800) | number(16) << 7;
  case 9:
    return number(6) != 0 ? 0 : number(8) == 0 ? 13 : 16U << 26 | number(2) << 23 | few() << 16 | number(16) << 11;
  default:
    return 37U << 25 | number(16) << 21 | (fields & 0x1ff800) | few() << 6 | number(64);
  }
}

} // namespace

TEST_CASE("The RSP's recompiler leaves what its interpreter leaves, after any number of cycles", "[rsp][recompiler]") {
  auto log = std::make_unique<Log>();
  auto translated = std::make_unique<Processor>();
  auto recompiler = std::make_unique<Recompiler<Log>>(*translated, *log);
  if (!recompiler->available()) {
    SKIP("no code generator here");
  }
  auto reference = std::make_unique<Processor>();
  auto expected = std::make_unique<Log>();
  log->cpu = translated.get();
  expected->cpu = reference.get();
  for (unsigned program = 1; program <= 150; ++program) {
    std::mt19937 random(program);
    std::array<Processor*, 2> both{translated.get(), reference.get()};
    for (auto* cpu : both) {
      cpu->power();
    }
    const auto write = [&](unsigned address, std::uint32_t value) {
      for (auto* cpu : both) {
        put(*cpu, address, value);
      }
    };
    std::array<std::vector<std::uint32_t>, 3> programs; // that take turns
    for (auto& words : programs) {
      for (unsigned index = 0; index < 1024; ++index) {
        words.push_back(some_instruction(random));
      }
    }
    for (unsigned index = 0; index < 1024; ++index) {
      write(4 * index, static_cast<std::uint32_t>(random()));
      write(4096 + 4 * index, programs[0][index]);
    }
    for (unsigned step = 0; step < 400; ++step) {
      const unsigned cycles = random() % 4 == 0 ? 1 + random() % 12 : 1 + random() % 400;
      const auto ran = recompiler->run(cycles);
      const auto wanted = reference->run(*expected, cycles);
      INFO("program " << program << ", step " << step << ", " << cycles << " cycles");
      REQUIRE(ran == wanted);
      REQUIRE(difference(translated->state(), reference->state()).empty());
      REQUIRE(log->sum == expected->sum);
      if (random() % 16 == 0) { // another program, or a part of it
        const auto& words = programs[random() % 3];
        const unsigned from = random() % 1024, count = random() % 8 == 0 ? 1024 : random() % 64;
        for (unsigned index = from; index < std::min(1024U, from + count); ++index) {
          write(4096 + 4 * index, words[index]);
        }
      }
      if (random() % 16 == 0) {
        const auto pc = static_cast<std::uint32_t>(random());
        for (auto* cpu : both) {
          cpu->set_pc(pc);
        }
      }
    }
  }
}

} // namespace vitrine::devices::rsp
