// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The recompiler against the interpreter: two processors with the same made-up programs, stopped at the same times, must
// have the same state and the same memory.

#include "devices/cpu/ppc603/ppc603.h"
#include "devices/cpu/ppc603/ppc_disassembler.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <memory>
#include <random>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

constexpr std::uint32_t kCode = 0x10000;
constexpr std::uint32_t kCodeBytes = 0x3000;
constexpr std::uint32_t kData = 0x40000;

struct Board {
  std::vector<std::uint8_t> memory = std::vector<std::uint8_t>(0x100000);
  std::uint32_t reg = 1;
  devices::Ppc603<Board> cpu{*this};

  std::uint8_t* write_page(std::uint32_t address) {
    return address < 0x100000 || address >= 0xFFF00000 ? &memory[address & 0xFFFFF] : nullptr;
  }
  const std::uint8_t* read_page(std::uint32_t address) { return write_page(address); }
  std::uint64_t io_read(std::uint32_t address, int /*size*/) {
    reg = reg * 1664525 + 1013904223 + address;
    if ((reg & 0x300) == 0) {
      cpu.end_run(cpu.clocks() + (reg & 63)); // as a device that has something to do sooner
    }
    return reg;
  }
  void io_write(std::uint32_t address, int /*size*/, std::uint64_t value) {
    reg ^= static_cast<std::uint32_t>(value) + address;
  }
  void word(std::uint32_t address, std::uint32_t value) {
    devices::ppc::write_big<std::uint32_t>(&memory[address], value);
  }
  [[nodiscard]] std::vector<std::byte> state() {
    std::vector<std::byte> bytes;
    auto writer = emu::StateArchive::writer(bytes);
    cpu.sync_state(writer);
    return bytes;
  }
};

class Maker {
public:
  explicit Maker(std::uint32_t seed) : random_(seed) {}
  std::uint32_t below(std::uint32_t end) { return static_cast<std::uint32_t>(random_() % end); }
  std::uint32_t number() { return static_cast<std::uint32_t>(random_()); }

  // Registers 1 and 2 lead to data, 3 is an index, 28 and 29 lead to code, 30 to a device, 31 is the handler's.
  std::uint32_t instruction() {
    const std::uint32_t d = 4 + below(12);
    const std::uint32_t a = below(16);
    const std::uint32_t b = below(16);
    const std::uint32_t rc = below(3) == 0 ? 1 : 0;
    const std::uint32_t kind = below(100);
    if (kind < 22) {
      constexpr std::array<std::uint32_t, 13> kOps = {7, 8, 10, 11, 12, 13, 14, 15, 24, 25, 26, 27, 28};
      const std::uint32_t op = kOps[below(13)];
      if (op == 10 || op == 11) {
        return op << 26 | below(8) << 23 | a << 16 | (number() & 0xFFFF);
      }
      return op >= 24 ? op << 26 | a << 21 | d << 16 | (number() & 0xFFFF)
                      : op << 26 | d << 21 | a << 16 | (number() & 0xFFFF);
    }
    if (kind < 32) {
      const std::uint32_t op = below(4) == 0 ? 29 : 20 + (below(3) == 2 ? 3 : below(2));
      return op << 26 | a << 21 | d << 16 | b << 11 | (number() & 0x7FE) | (op == 29 ? 0 : rc);
    }
    if (kind < 44) { // with the result in rD
      constexpr std::array<std::uint32_t, 16> kOps = {8,   40,  104, 136, 200, 232, 10, 138,
                                                      202, 234, 266, 11,  75,  235, 459, 491};
      return form(d, a, b, kOps[below(16)] | (below(8) == 0 ? 512 : 0), rc);
    }
    if (kind < 58) { // in rA
      constexpr std::array<std::uint32_t, 15> kOps = {24,  26,  28,  60,  124, 284, 316, 412,
                                                      444, 476, 536, 792, 824, 922, 954};
      return form(a, d, b, kOps[below(15)], rc);
    }
    if (kind < 62) { // comparisons, and the system's
      constexpr std::array<std::uint32_t, 2> kOps = {0, 32};
      return form(below(8) << 2, a, b, kOps[below(2)], 0);
    }
    if (kind < 66) {
      constexpr std::array<std::uint32_t, 9> kOps = {0, 33, 129, 193, 225, 257, 289, 417, 449};
      const std::uint32_t op = kOps[below(9)];
      return op == 0 ? 19U << 26 | below(8) << 23 | below(8) << 18 : 19U << 26 | number() % 0x8000 << 11 | op << 1;
    }
    if (kind < 70) {
      switch (below(8)) {
      case 0:
        return form(d, 0, 0, 19, 0); // mfcr
      case 1:
        return form(a, 0, 0, 144, 0) | below(256) << 12; // mtcrf
      case 2:
        return special(d, 8 + below(2), 339);
      case 3:
        return special(28, 8, 467);
      case 4:
        return special(below(2) == 0 ? 28 : a, 9, 467);
      case 5:
        return special(d, 1, 339);
      case 6:
        return special(d, 268, 371); // mftb
      default:
        return special(a, 1, 467);
      }
    }
    if (kind < 88) {
      return memory(d, a, b);
    }
    // Branches, inside the code.
    const std::uint32_t to = (number() % 64 - 24) * 4;
    switch (below(12)) {
    case 0:
      return 18U << 26 | (to & 0x3FFFFFC) | below(2);
    case 1:
      return 19U << 26 | bo() << 21 | below(32) << 16 | 16 << 1 | below(2); // bclr
    case 2:
      return 19U << 26 | (bo() | 4) << 21 | below(32) << 16 | 528 << 1 | below(2); // bcctr
    default:
      return 16U << 26 | bo() << 21 | below(32) << 16 | (to & 0xFFFC) | (below(8) == 0 ? 1 : 0);
    }
  }

private:
  static std::uint32_t form(std::uint32_t d, std::uint32_t a, std::uint32_t b, std::uint32_t code, std::uint32_t rc) {
    return 31U << 26 | d << 21 | a << 16 | b << 11 | code << 1 | rc;
  }
  static std::uint32_t special(std::uint32_t d, std::uint32_t which, std::uint32_t code) {
    return form(d, which & 31, which >> 5, code, 0);
  }
  std::uint32_t bo() {
    constexpr std::array<std::uint32_t, 8> kKinds = {0, 2, 4, 8, 10, 12, 16, 18};
    return below(12) == 0 ? 20 : kKinds[below(8)];
  }
  std::uint32_t memory(std::uint32_t d, std::uint32_t a, std::uint32_t b) {
    static_cast<void>(a);
    static_cast<void>(b);
    const std::uint32_t where = below(40);
    const std::uint32_t base = where == 0 ? 30 : where == 1 ? 29 : 1 + below(2);
    const std::uint32_t distance = below(4) == 0 ? number() & 0x3FFF : number() & 0x7FC;
    if (below(3) == 0) {
      constexpr std::array<std::uint32_t, 24> kOps = {23,  55,  87,  119, 279, 311, 343, 375, 151, 183, 215, 247,
                                                      407, 439, 534, 662, 790, 918, 20,  150, 535, 599, 663, 727};
      return form(d, base, 3, kOps[below(24)], 0) | (below(24) == 0 ? 1 : 0);
    }
    const std::uint32_t op = below(30) == 0 ? 46 + below(2) : below(12) == 0 ? 48 + below(8) : 32 + below(14);
    if (op == 46) {
      return op << 26 | 20U << 21 | base << 16 | distance; // no pointers among them
    }
    const bool update = (op & 1) != 0;
    return op << 26 | d << 21 | base << 16 | (update ? distance & 0x1C : distance);
  }

  std::mt19937 random_;
};

struct Pair {
  std::array<std::unique_ptr<Board>, 2> boards{std::make_unique<Board>(), std::make_unique<Board>()};
  std::vector<std::uint32_t> trail;

  template <class Do>
  void each(Do what) {
    for (auto& board : boards) {
      what(*board);
    }
  }
  [[nodiscard]] bool same() {
    return boards[0]->state() == boards[1]->state() && boards[0]->memory == boards[1]->memory &&
           boards[0]->reg == boards[1]->reg;
  }
  [[nodiscard]] std::string difference() {
    std::string text;
    const auto number = [&](const std::string& name, std::uint64_t one, std::uint64_t other) {
      if (one != other) {
        text += name + " " + std::to_string(one) + " should be " + std::to_string(other) + "\n";
      }
    };
    auto& mine = boards[1]->cpu;
    auto& right = boards[0]->cpu;
    for (int index = 0; index < 32; ++index) {
      number("r" + std::to_string(index), mine.gpr(index), right.gpr(index));
      number("f" + std::to_string(index), mine.fpr(index), right.fpr(index));
    }
    number("pc", mine.pc(), right.pc());
    number("cr", mine.cr(), right.cr());
    number("lr", mine.lr(), right.lr());
    number("ctr", mine.ctr(), right.ctr());
    number("xer", mine.xer(), right.xer());
    number("clocks", mine.clocks(), right.clocks());
    return text;
  }
};

} // namespace

TEST_CASE("PowerPC 603: the recompiler does what the interpreter does, with made-up programs",
          "[ppc603][recompiler]") {
  Pair pair;
  pair.boards[1]->cpu.use_recompiler(true);
  if (!pair.boards[1]->cpu.has_recompiler()) {
    SKIP("no code can be made at run time here");
  }
  constexpr std::uint32_t kHid0 = 1008;
  constexpr std::array<std::uint32_t, 4> kHandler = {
      31U << 26 | 31U << 21 | 26U << 16 | 0U << 11 | 339U << 1, // mfspr r31,srr0
      14U << 26 | 31U << 21 | 31U << 16 | 4U,                   // addi r31,r31,4
      31U << 26 | 31U << 21 | 26U << 16 | 0U << 11 | 467U << 1, // mtspr srr0,r31
      19U << 26 | 50U << 1,                                     // rfi
  };
  std::uint64_t clocks = 0;
  for (std::uint32_t seed = 0; seed < 400; ++seed) {
    Maker maker(seed);
    std::vector<std::uint32_t> code(kCodeBytes / 4);
    for (auto& word : code) {
      word = maker.instruction();
    }
    std::array<std::uint32_t, 32> registers{};
    for (auto& value : registers) {
      value = maker.below(4) == 0 ? maker.below(4) + 0x7FFFFFFE : maker.number() >> maker.below(32);
    }
    registers[1] = kData + 0x800;
    registers[2] = kData + 0x6000 + maker.below(4) * maker.below(2);
    registers[3] = maker.below(0x400) * (1 + 3 * maker.below(2));
    registers[28] = kCode + maker.below(kCodeBytes / 4) * 4;
    registers[29] = kCode;
    registers[30] = 0x80000000;
    const std::uint32_t caches = maker.below(4) == 0 ? maker.below(4) << 14 : 0xC000;
    const std::uint32_t start = maker.below(200) * 4;
    pair.each([&](Board& board) {
      // From the start, so that a program can be tried alone.
      board.cpu.reset();
      for (std::uint32_t vector = 0x100; vector < 0x1400; vector += 0x100) {
        for (std::uint32_t index = 0; index < kHandler.size(); ++index) {
          board.word(vector + index * 4, kHandler[index]);
        }
      }
      board.word(0x20, 31U << 26 | 4U << 21 | (kHid0 & 31) << 16 | kHid0 >> 5 << 11 | 467U << 1);
      board.word(0x24, 31U << 26 | 5U << 21 | 146U << 1); // mtmsr r5: floating point on
      board.cpu.set_gpr(4, caches);
      board.cpu.set_gpr(5, 0x2040);
      board.cpu.set_pc(0x20);
      board.cpu.memory_replaced();
      board.cpu.run(board.cpu.clocks() + 40);
      for (std::uint32_t index = 0; index < code.size(); ++index) {
        board.word(kCode + index * 4, code[index]);
      }
      board.cpu.memory_replaced();
      for (int index = 0; index < 32; ++index) {
        board.cpu.set_gpr(index, registers[static_cast<std::size_t>(index)]);
      }
      board.cpu.set_pc(kCode + start);
    });
    for (int slice = 0; slice < 60; ++slice) {
      const std::uint64_t until = pair.boards[0]->cpu.clocks() + 1 + maker.below(slice < 20 ? 60 : 3000);
      const bool interrupt = maker.below(8) == 0;
      const bool elsewhere = maker.below(4) == 0;
      const std::uint32_t next = kCode + maker.below(kCodeBytes / 4) * 4;
      const std::uint32_t from = pair.boards[0]->cpu.pc();
      pair.each([&](Board& board) {
        board.cpu.set_interrupt(interrupt);
        board.cpu.run(until);
      });
      if (!pair.same()) {
        std::string listing;
        for (std::uint32_t at = from; at < from + 160; at += 4) {
          std::uint32_t word = 0;
          if (pair.boards[0]->cpu.peek(at, true, word)) {
            listing += std::to_string(at) + "  " + devices::ppc_disassemble(at, word) + "\n";
          }
        }
        FAIL("program " << seed << ", slice " << slice << " to " << until << "\n"
                        << pair.difference() << "from " << from << ":\n"
                        << listing);
      }
      if (elsewhere) {
        pair.each([&](Board& board) {
          board.cpu.set_pc(next);
          board.cpu.set_gpr(1, kData + 0x800);
          board.cpu.set_gpr(2, kData + 0x6000);
        });
      }
    }
    clocks = pair.boards[0]->cpu.clocks();
  }
  CHECK(clocks > 1000000);
}
