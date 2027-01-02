// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/vr4300/vr4300.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <random>
#include <span>
#include <vector>

using namespace vitrine;

namespace {

constexpr std::uint32_t kWords = 0x8000;
constexpr std::uint64_t kCached = 0xFFFFFFFF80000000u;

// 128K of memory, again and again up to 04000000h; above that a register, whose writes set the first interrupt pin.
struct Board {
  std::vector<std::uint32_t> memory = std::vector<std::uint32_t>(kWords);
  std::uint64_t seen = 0;
  devices::Vr4300<Board> cpu{*this};

  bool peek_line(std::uint32_t address, std::span<std::uint32_t> words) {
    if (address >= 0x04000000) {
      return false;
    }
    for (std::size_t i = 0; i < words.size(); ++i) {
      words[i] = memory[(address / 4 + i) % kWords];
    }
    return true;
  }
  bool read_line(std::uint32_t address, std::span<std::uint32_t> words) {
    seen = seen * 31 + cpu.clocks();
    return peek_line(address, words);
  }
  void write_line(std::uint32_t address, std::span<const std::uint32_t> words) {
    seen = seen * 31 + cpu.clocks();
    for (std::size_t i = 0; i < words.size(); ++i) {
      memory[(address / 4 + i) % kWords] = words[i];
    }
  }
  std::uint64_t read(std::uint32_t address, int size) {
    seen = seen * 31 + cpu.clocks();
    cpu.stall(address >= 0x04000000 ? 20 : 30);
    if (address >= 0x04000000) {
      return seen & 0xFF;
    }
    if (size == 8) {
      return std::uint64_t{memory[address / 4 % kWords]} << 32 | memory[(address / 4 + 1) % kWords];
    }
    const std::uint32_t shift = (4 - (address & 3) - static_cast<std::uint32_t>(size)) * 8;
    return memory[address / 4 % kWords] >> shift & (size == 4 ? ~0u : (1u << (size * 8)) - 1);
  }
  void write(std::uint32_t address, int size, std::uint64_t value) {
    seen = seen * 31 + cpu.clocks();
    cpu.stall(10);
    if (address >= 0x04000000) {
      cpu.set_interrupt(0, (value & 7) == 0);
      cpu.end_run(cpu.clocks() + (value & 63));
    } else if (size == 8) {
      memory[address / 4 % kWords] = static_cast<std::uint32_t>(value >> 32);
      memory[(address / 4 + 1) % kWords] = static_cast<std::uint32_t>(value);
    } else {
      const std::uint32_t shift = (4 - (address & 3) - static_cast<std::uint32_t>(size)) * 8;
      const std::uint32_t mask = (size == 4 ? ~0u : (1u << (size * 8)) - 1) << shift;
      std::uint32_t& word = memory[address / 4 % kWords];
      word = (word & ~mask) | (static_cast<std::uint32_t>(value) << shift & mask);
    }
  }
  std::vector<std::byte> state() {
    std::vector<std::byte> bytes;
    auto writer = emu::StateArchive::writer(bytes);
    cpu.sync_state(writer);
    return bytes;
  }
};

// Programs of made-up instructions, most of which do something. Registers 24 to 27 hold addresses.
class Programs {
public:
  explicit Programs(std::uint32_t seed) : random_(seed) {}

  std::uint32_t number(std::uint32_t below) { return random_() % below; }
  std::uint32_t word() {
    const std::uint32_t s = number(24);
    const std::uint32_t t = number(24);
    const std::uint32_t d = number(24);
    const std::uint32_t by = number(32);
    const std::uint32_t imm = random_() & 0xFFFF;
    const std::uint32_t base = 24 + number(4);
    const auto small = [&](std::uint32_t align) { return number(0x400) & ~(align - 1); };
    switch (number(22)) {
    case 0:
    case 1:
    case 2: { // arithmetic by a number
      static constexpr std::array<std::uint32_t, 10> kOps{0x08, 0x09, 0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x19};
      return kOps[number(10)] << 26 | s << 21 | t << 16 | imm;
    }
    case 3:
    case 4:
    case 5: {
      static constexpr std::array<std::uint32_t, 44> kFunctions{
          0x00, 0x02, 0x03, 0x04, 0x06, 0x07, 0x0F, 0x10, 0x11, 0x12, 0x13, 0x14, 0x16, 0x17, 0x18,
          0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F, 0x20, 0x21, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26,
          0x27, 0x2A, 0x2B, 0x2C, 0x2D, 0x2E, 0x2F, 0x38, 0x3A, 0x3B, 0x3C, 0x3E, 0x3F, 0x25};
      const std::uint32_t function = kFunctions[number(44)];
      return s << 21 | (number(6) == 0 ? 0 : t) << 16 | d << 11 | by << 6 | function;
    }
    case 6:
    case 7:
    case 8: { // loads
      static constexpr std::array<std::uint32_t, 8> kOps{0x20, 0x21, 0x23, 0x24, 0x25, 0x27, 0x37, 0x23};
      static constexpr std::array<std::uint32_t, 8> kAlign{1, 2, 4, 1, 2, 4, 8, 4};
      const std::uint32_t which = number(8);
      return kOps[which] << 26 | base << 21 | t << 16 | small(number(60) == 0 ? 1 : kAlign[which]);
    }
    case 9:
    case 10: { // stores
      static constexpr std::array<std::uint32_t, 5> kOps{0x28, 0x29, 0x2B, 0x3F, 0x2B};
      static constexpr std::array<std::uint32_t, 5> kAlign{1, 2, 4, 8, 4};
      const std::uint32_t which = number(5);
      return kOps[which] << 26 | base << 21 | t << 16 | small(kAlign[which]);
    }
    case 11: { // parts of words, linked ones
      static constexpr std::array<std::uint32_t, 12> kOps{0x1A, 0x1B, 0x22, 0x26, 0x2A, 0x2C,
                                                          0x2D, 0x2E, 0x30, 0x34, 0x38, 0x3C};
      const std::uint32_t op = kOps[number(12)];
      return op << 26 | base << 21 | t << 16 | small(op >= 0x30 ? 8 : 1);
    }
    case 12: // floating point's registers
      return 0x11u << 26 | std::array<std::uint32_t, 4>{0, 1, 4, 5}[number(4)] << 21 | t << 16 | d << 11;
    case 13: // and its memory
      return std::array<std::uint32_t, 4>{0x31, 0x35, 0x39, 0x3D}[number(4)] << 26 | base << 21 | t << 16 | small(8);
    case 14:
    case 15: { // its arithmetic
      static constexpr std::array<std::uint32_t, 14> kFunctions{0,    1,    2,    3,    5,    6,    7,
                                                                0x0D, 0x20, 0x21, 0x24, 0x32, 0x3C, 0x3E};
      return 0x11u << 26 | std::array<std::uint32_t, 4>{0x10, 0x11, 0x14, 0x10}[number(4)] << 21 | t << 16 | s << 11 |
             d << 6 | kFunctions[number(14)];
    }
    case 16: // traps that seldom come
      return s << 21 | t << 16 | (number(2) == 0 ? 0x34 : 0x30 + number(4));
    case 17: // coprocessor 0: read the count and others
      return 0x10u << 26 | t << 16 | std::array<std::uint32_t, 4>{9, 12, 13, 1}[number(4)] << 11;
    default:
      return branch(s, t);
    }
  }
  std::uint32_t branch(std::uint32_t s, std::uint32_t t) {
    const std::uint32_t to = (number(3) == 0 ? 0u - 1 - number(12) : 1 + number(12)) & 0xFFFF;
    switch (number(8)) {
    case 0:
      return 0x01u << 26 | s << 21 | std::array<std::uint32_t, 8>{0, 1, 2, 3, 16, 17, 18, 19}[number(8)] << 16 | to;
    case 1:
      return 0x11u << 26 | 8u << 21 | number(4) << 16 | to;
    case 2:
      return (0x14 + number(4)) << 26 | s << 21 | (number(2) == 0 ? t : 0) << 16 | to;
    default:
      return (0x04 + number(4)) << 26 | s << 21 | (number(2) == 0 ? t : 0) << 16 | to;
    }
  }

private:
  std::mt19937 random_;
};

} // namespace

TEST_CASE("VR4300: the recompiler does what the interpreter does", "[vr4300][recompiler]") {
  for (std::uint32_t seed = 1; seed <= 300; ++seed) {
    INFO("program " << seed);
    Programs programs(seed);
    std::array<std::unique_ptr<Board>, 2> boards{std::make_unique<Board>(), std::make_unique<Board>()};
    boards[1]->cpu.use_recompiler(true);
    if (!boards[1]->cpu.has_recompiler()) {
      SKIP("no code generator for this machine");
    }
    std::vector<std::uint32_t> memory(kWords);
    for (std::uint32_t& word : memory) {
      word = programs.word();
    }
    // Exceptions count, move the return address on, and go back.
    static constexpr std::array<std::uint32_t, 10> kHandler{0x401A7000, // MFC0 k0, EPC
                                                            0x275A0004, // ADDIU k0, k0, 4
                                                            0x3C1B8000, // LUI k1, 8000h
                                                            0x377B0000, // ORI k1, k1, 0
                                                            0x335AFFFC, // ANDI k0, k0, FFFCh
                                                            0x035BD025, // OR k0, k0, k1
                                                            0x409A7000, // MTC0 k0, EPC
                                                            0x3C1B8001, // LUI k1, 8001h: as it was
                                                            0x42000018, // ERET
                                                            0x00000000};
    for (const std::uint32_t vector : {0x000u, 0x080u, 0x180u}) {
      std::copy(kHandler.begin(), kHandler.end(), memory.begin() + vector / 4);
    }
    for (auto& board : boards) {
      auto& cpu = board->cpu;
      board->memory = memory;
      Programs values(seed + 1000);
      for (int index = 1; index < 24; ++index) {
        cpu.set_gpr(index, values.number(3) == 0
                               ? values.number(100)
                               : static_cast<std::uint64_t>(static_cast<std::int32_t>(values.number(0xFFFFFFFF))));
        cpu.set_fpr(index, values.number(2) == 0 ? 0x3FF80000u + values.number(0x10000)
                                                 : std::uint64_t{0x3FF00000u + values.number(0x100000)} << 32);
      }
      cpu.set_gpr(24, kCached + 0x10000);
      cpu.set_gpr(25, kCached + 0x12000); // the same lines of the cache
      cpu.set_gpr(26, 0xFFFFFFFFA0018000u);
      cpu.set_gpr(27, kCached + 0x10000);
      if (seed % 4 == 0) {
        cpu.set_gpr(25, 0xFFFFFFFFA4000000u);
      }
      cpu.set_system(12, (seed % 3 == 0 ? 0x30000000u : 0x34000000u) | (seed % 5 == 0 ? 0u : 0x8401u) |
                             (seed % 2 == 0 ? 0x80u : 0u));
      cpu.set_system(11, 500);
      cpu.set_pc(kCached + 0x1000);
    }
    std::uint64_t until = 0;
    for (int stretch = 0; stretch < 150; ++stretch) {
      until = boards[0]->cpu.clocks() + 1 + programs.number(stretch % 3 == 0 ? 40 : 3000);
      for (auto& board : boards) {
        board->cpu.run(until);
      }
      INFO("stretch " << stretch);
      REQUIRE(boards[1]->cpu.pc() == boards[0]->cpu.pc());
      REQUIRE(boards[1]->cpu.clocks() == boards[0]->cpu.clocks());
      for (int index = 0; index < 32; ++index) {
        INFO("register " << index);
        REQUIRE(boards[1]->cpu.gpr(index) == boards[0]->cpu.gpr(index));
        REQUIRE(boards[1]->cpu.fpr(index) == boards[0]->cpu.fpr(index));
      }
      const bool same = boards[1]->state() == boards[0]->state();
      REQUIRE(same);
      REQUIRE(boards[1]->seen == boards[0]->seen);
      if (stretch % 40 == 39) { // other code, which the caches don't know yet
        const std::uint32_t at = 0x400 + programs.number(0x800);
        const std::uint32_t word = programs.word();
        for (auto& board : boards) {
          board->memory[at] = word;
        }
      }
    }
    const bool same = boards[1]->memory == boards[0]->memory;
    REQUIRE(same);
  }
}

TEST_CASE("VR4300: the recompiler waits for an interrupt as the interpreter does", "[vr4300][recompiler]") {
  for (const std::uint32_t at : {0x1000u, 0x1004u, 0x101Cu}) { // the last has its delay slot in the next line
    for (const bool jump : {false, true}) {
      INFO("loop at " << at << ", jump " << jump);
      std::array<std::unique_ptr<Board>, 2> boards{std::make_unique<Board>(), std::make_unique<Board>()};
      boards[1]->cpu.use_recompiler(true);
      if (!boards[1]->cpu.has_recompiler()) {
        SKIP("no code generator for this machine");
      }
      for (auto& board : boards) {
        board->memory[at / 4] = jump ? 2u << 26 | at / 4 : 0x1000FFFFu;
        // The timer's interrupt sets itself up again, some clocks on.
        static constexpr std::array<std::uint32_t, 6> kHandler{0x401A4800,  // MFC0 k0, Count
                                                               0x275A0159,  // ADDIU k0, k0, 159h
                                                               0x409A5800,  // MTC0 k0, Compare
                                                               0x23BD0001,  // ADDI sp, sp, 1
                                                               0x42000018}; // ERET
        std::copy(kHandler.begin(), kHandler.end(), board->memory.begin() + 0x180 / 4);
        board->cpu.set_gpr(29, 0);
        board->cpu.set_system(12, 0x34008001);
        board->cpu.set_system(11, 500);
        board->cpu.set_pc(kCached + at);
      }
      for (std::uint64_t until = 1; until < 200000; until += 1 + until % 977) {
        for (auto& board : boards) {
          board->cpu.run(until);
        }
        REQUIRE(boards[1]->cpu.clocks() == boards[0]->cpu.clocks());
        REQUIRE(boards[1]->cpu.pc() == boards[0]->cpu.pc());
        REQUIRE((boards[1]->state() == boards[0]->state()));
      }
      CHECK(boards[0]->cpu.gpr(29) > 100);
      // So many turns one by one would take minutes.
      auto& cpu = boards[1]->cpu;
      cpu.set_system(12, 0x34000000);
      cpu.run(cpu.clocks() + 1'000'000'000'000);
      CHECK(cpu.pc() - (kCached + at) <= 4);
    }
  }
}
