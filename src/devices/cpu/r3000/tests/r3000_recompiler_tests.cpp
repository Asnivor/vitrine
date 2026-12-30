// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/r3000/r3000.h"
#include "devices/cpu/r3000/r3000_recompiler.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <random>
#include <vector>

using namespace vitrine;

namespace {

constexpr std::uint32_t kWords = 0x8000;

struct Geometry {
  std::array<std::uint32_t, 64> registers{};

  std::uint32_t read(unsigned index) const { return registers[index]; }
  void write(unsigned index, std::uint32_t value) { registers[index] = value; }
  unsigned command(std::uint32_t word) {
    registers[word & 63] = registers[word & 63] * 5 + word;
    return 1 + (word >> 6 & 31);
  }
};

// 128K of memory, again and again up to 800000h, the scratchpad, and above that a register, whose writes set the
// interrupt line. The line also changes by itself now and then.
struct Board {
  std::vector<std::uint32_t> ram = std::vector<std::uint32_t>(kWords);
  std::array<std::uint32_t, 256> scratchpad{};
  devices::R3000 cpu;
  Geometry geometry;
  std::uint64_t seen = 0, wake = 300, until = 0, free = 0;
  bool line = false;
  std::unique_ptr<devices::R3000Recompiler<Board, Geometry>> recompiler;

  std::uint32_t& word(std::uint32_t address) {
    const std::uint32_t physical = address & 0x1fffffff;
    return physical >= 0x1f800000 && physical < 0x1f800400 ? scratchpad[(physical & 0x3ff) / 4]
                                                           : ram[physical / 4 % kWords];
  }
  static bool registers(std::uint32_t address) { return (address & 0x1fffffff) >= 0x1f801000; }

  bool fast(std::uint32_t address) const { // the scratchpad, when it is on
    return (address & 0x1fffffff) >= 0x1f800000 && (cpu.cache_control() & 0x88) == 0x88;
  }

  std::uint32_t fetch(std::uint32_t address, bool more, std::uint64_t& clock) {
    seen = seen * 31 + clock;
    clock += more ? 1 : 4;
    return ram[(address & 0x1fffffff) / 4 % kWords];
  }
  std::uint32_t read(std::uint32_t address, unsigned bytes, std::uint64_t& clock) {
    const std::uint32_t mask = 0xffffffffu >> (32 - bytes * 8);
    if (registers(address)) {
      seen = seen * 31 + clock;
      clock += 7;
      return static_cast<std::uint32_t>(seen) & mask;
    }
    if (!fast(address)) {
      clock = std::max(clock, free) + 4;
    }
    return word(address) >> ((address & 3) * 8) & mask;
  }
  void write(std::uint32_t address, std::uint32_t value, std::uint32_t mask, std::uint64_t& clock) {
    if (registers(address)) {
      seen = seen * 31 + clock;
      line = (value & 7) == 0;
      wake = clock + (value >> 3 & 63);
      return;
    }
    if (!fast(address)) {
      free = clock + 3;
    }
    std::uint32_t& to = word(address);
    to = (to & ~mask) | (value & mask);
  }

  std::uint64_t limit() const {
    return line != ((cpu.control(devices::R3000::kCause) & 0x400) != 0) ? 0 : std::min(wake, until);
  }
  std::uint64_t memory_free() const { return free; }
  devices::R3000Memory memory() { return {.ram = ram.data(), .mask = kWords * 4 - 1, .scratchpad = scratchpad.data()}; }
  static bool has_code(std::uint32_t address) { return (address & 0x1fffffff) < 0x800000; }
  std::uint32_t peek(std::uint32_t address) const { return ram[(address & 0x1fffffff) / 4 % kWords]; }

  void run(std::uint64_t to) {
    until = to;
    while (cpu.clock() < until) {
      if (cpu.clock() >= wake) {
        seen = seen * 31 + cpu.clock();
        line = !line;
        wake = cpu.clock() + (line ? 20 : 100 + seen % 700);
      }
      cpu.interrupt(line);
      if (recompiler != nullptr) {
        recompiler->run();
      } else {
        cpu.step(*this, geometry);
      }
    }
  }
  std::vector<std::byte> state() {
    std::vector<std::byte> bytes;
    auto writer = emu::StateArchive::writer(bytes);
    cpu.sync_state(writer);
    return bytes;
  }
};

// Programs of made-up instructions, most of which do something. Registers 24, 25, 28 and 29 hold addresses, 30 one of
// code, 22 and 23 two values for the status register; 26 and 27 are the exception handler's.
class Programs {
public:
  explicit Programs(std::uint32_t seed) : random_(seed) {}

  std::uint32_t number(std::uint32_t below) { return static_cast<std::uint32_t>(random_()) % below; }
  std::uint32_t word() {
    const std::uint32_t s = number(22);
    const std::uint32_t t = number(22);
    const std::uint32_t d = number(22);
    const std::uint32_t imm = number(0x10000);
    const std::uint32_t base = std::array<std::uint32_t, 4>{24, 25, 28, 29}[number(4)];
    const auto small = [&](std::uint32_t align) { return number(0x400) & ~(align - 1); };
    if (number(80) == 0) { // anything at all
      return number(0xFFFFFFFF);
    }
    switch (number(20)) {
    case 0:
    case 1:
    case 2:
    case 3:
      return (0x08 + number(8)) << 26 | s << 21 | t << 16 | imm;
    case 4:
    case 5:
    case 6:
    case 7: {
      static constexpr std::array<std::uint32_t, 24> kFunctions{0x00, 0x02, 0x03, 0x04, 0x06, 0x07, 0x10, 0x11,
                                                                0x12, 0x13, 0x18, 0x19, 0x1A, 0x1B, 0x20, 0x21,
                                                                0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x2A, 0x2B};
      return s << 21 | (number(6) == 0 ? 0 : t) << 16 | d << 11 | number(32) << 6 | kFunctions[number(24)];
    }
    case 8:
    case 9:
    case 10:
    case 11: { // loads
      static constexpr std::array<std::uint32_t, 8> kOps{0x20, 0x21, 0x23, 0x24, 0x25, 0x23, 0x22, 0x26};
      static constexpr std::array<std::uint32_t, 8> kAlign{1, 2, 4, 1, 2, 4, 1, 1};
      const std::uint32_t which = number(8);
      return kOps[which] << 26 | base << 21 | t << 16 | small(number(60) == 0 ? 1 : kAlign[which]);
    }
    case 12:
    case 13: { // stores
      static constexpr std::array<std::uint32_t, 6> kOps{0x28, 0x29, 0x2B, 0x2B, 0x2A, 0x2E};
      static constexpr std::array<std::uint32_t, 6> kAlign{1, 2, 4, 4, 1, 1};
      const std::uint32_t which = number(6);
      return kOps[which] << 26 | base << 21 | t << 16 | small(number(60) == 0 ? 1 : kAlign[which]);
    }
    case 14: // coprocessor 2: its registers, its memory, its commands
      switch (number(4)) {
      case 0:
        return 0x12u << 26 | number(4) * 2 << 21 | t << 16 | number(32) << 11;
      case 1:
        return 0x32u << 26 | base << 21 | number(32) << 16 | small(4);
      case 2:
        return 0x3Au << 26 | base << 21 | number(32) << 16 | small(4);
      default:
        return 0x4A000000u | number(0x10000);
      }
    case 15:
      switch (number(12)) {
      case 0:
        return number(2) == 0 ? 0x0000000Cu : 0x0000000Du; // SYSCALL, BREAK
      case 1:
      case 2:
        return 0x40806000u | (number(3) == 0 ? 23u : 22u) << 16; // the status register
      default:
        return 0x40000000u | t << 16 | std::array<std::uint32_t, 4>{12, 13, 14, 8}[number(4)] << 11;
      }
    default:
      return branch(s, t);
    }
  }
  std::uint32_t branch(std::uint32_t s, std::uint32_t t) {
    const std::uint32_t to = (number(3) == 0 ? 0u - 1 - number(12) : 1 + number(12)) & 0xFFFF;
    switch (number(12)) {
    case 0:
      return (2 + number(2)) << 26 | (0x400 + number(0x1000));
    case 1:
      return 30u << 21 | t << 11 | (number(2) == 0 ? 0x08u : 0x09u);
    case 2:
    case 3:
      return 0x01u << 26 | s << 21 | std::array<std::uint32_t, 4>{0, 1, 16, 17}[number(4)] << 16 | to;
    default:
      return (0x04 + number(4)) << 26 | s << 21 | (number(2) == 0 ? t : 0) << 16 | to;
    }
  }

private:
  std::mt19937 random_;
};

} // namespace

TEST_CASE("R3000: the recompiler does what the interpreter does", "[r3000][recompiler]") {
  for (std::uint32_t seed = 1; seed <= 300; ++seed) {
    INFO("program " << seed);
    Programs programs(seed);
    std::array<std::unique_ptr<Board>, 2> boards{std::make_unique<Board>(), std::make_unique<Board>()};
    boards[1]->recompiler =
        std::make_unique<devices::R3000Recompiler<Board, Geometry>>(boards[1]->cpu, *boards[1], boards[1]->geometry);
    if (!boards[1]->recompiler->available()) {
      SKIP("no code generator for this machine");
    }
    std::vector<std::uint32_t> memory(kWords);
    for (std::uint32_t& word : memory) {
      word = programs.word();
    }
    // Exceptions go back to the instruction after, somewhere in the first 64K.
    static constexpr std::array<std::uint32_t, 8> kHandler{0x401A7000,  // MFC0 k0, EPC
                                                           0x3C1B8000,  // LUI k1, 8000h
                                                           0x275A0004,  // ADDIU k0, k0, 4
                                                           0x335AFFFC,  // ANDI k0, k0, FFFCh
                                                           0x035BD025,  // OR k0, k0, k1
                                                           0x03400008,  // JR k0
                                                           0x42000010}; // RFE
    std::copy(kHandler.begin(), kHandler.end(), memory.begin() + 0x40 / 4);
    std::copy(kHandler.begin(), kHandler.end(), memory.begin() + 0x80 / 4);
    // The cache goes on, the scratchpad too as a rule, and one in six programs has breakpoints.
    const std::array<std::uint32_t, 13> start{0x3C01FFFE,                                      // LUI r1, FFFEh
                                              0x34020000u | (seed % 7 == 0 ? 0x800u : 0x888u), // ORI r2, r0
                                              0xAC220130,                                      // SW r2, 130h(r1)
                                              0x40972800,                                      // MTC0 r23, BDA
                                              0x3C010001,                                      // LUI r1, 1
                                              0x34210040,                                      // ORI r1, r1, 40h
                                              0x40812800,                                      // MTC0 r1, BDA
                                              0x40814800,                                      // MTC0 r1, BDAM
                                              0x34211300,                                      // ORI r1, r1, 1300h
                                              0x40811800,                                      // MTC0 r1, BPC
                                              0x40815800,                                      // MTC0 r1, BPCM
                                              0x3C010000u | (seed % 6 == 0   ? 0xEF80u         // LUI r1
                                                             : seed % 6 == 1 ? 0xE180u
                                                                             : 0u),
                                              0x40813800}; // MTC0 r1, DCIC
    std::copy(start.begin(), start.end(), memory.begin() + 0x1000 / 4);
    for (auto& board : boards) {
      auto& cpu = board->cpu;
      board->ram = memory;
      Programs values(seed + 1000);
      for (unsigned index = 1; index < 22; ++index) {
        cpu.set_register(index, values.number(3) == 0 ? values.number(100) : values.number(0xFFFFFFFF));
      }
      const std::uint32_t status = seed % 5 == 0 ? 0x401 : 0x40000401;
      cpu.set_register(22, status);
      cpu.set_register(23, status | 0x10000); // the cache is on its own
      cpu.set_register(24, 0x80010000);
      cpu.set_register(25, seed % 4 == 0 ? 0xBF801000 : 0xA0012000);
      cpu.set_register(28, seed % 3 == 0 ? 0x00010000 : 0x1F800000);
      cpu.set_register(29, seed % 2 == 0 ? 0x80002000 : 0x80010200); // code that changes
      cpu.set_register(30, seed % 5 == 1 ? 0x00003000 : 0x80003000); // the same line by another address
      cpu.set_pc(0x80001000);
    }
    for (int stretch = 0; stretch < 150; ++stretch) {
      const std::uint64_t until = boards[0]->cpu.clock() + 1 + programs.number(stretch % 3 == 0 ? 40 : 3000);
      for (auto& board : boards) {
        board->run(until);
      }
      INFO("stretch " << stretch);
      REQUIRE(boards[1]->cpu.pc() == boards[0]->cpu.pc());
      REQUIRE(boards[1]->cpu.clock() == boards[0]->cpu.clock());
      for (unsigned index = 0; index < 32; ++index) {
        INFO("register " << index);
        REQUIRE(boards[1]->cpu.reg(index) == boards[0]->cpu.reg(index));
        REQUIRE(boards[1]->cpu.control(index) == boards[0]->cpu.control(index));
      }
      const bool same = boards[1]->state() == boards[0]->state();
      REQUIRE(same);
      REQUIRE(boards[1]->seen == boards[0]->seen);
      if (stretch % 40 == 39) { // other code, which the cache doesn't know yet
        const std::uint32_t at = 0x420 + programs.number(0x800);
        const std::uint32_t word = programs.word();
        for (auto& board : boards) {
          board->ram[at] = word;
        }
      }
    }
    const bool same = boards[1]->ram == boards[0]->ram && boards[1]->scratchpad == boards[0]->scratchpad &&
                      boards[1]->geometry.registers == boards[0]->geometry.registers;
    REQUIRE(same);
  }
}
