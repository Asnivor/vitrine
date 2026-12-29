// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/ppc603/ppc603.h"
#include "devices/cpu/ppc603/ppc_disassembler.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <bit>
#include <initializer_list>
#include <memory>
#include <vector>

using namespace vitrine;

namespace {

// A megabyte of memory from zero, the vectors at FFF00000h in the same, and one register at 80000000h.
struct Board {
  std::vector<std::uint8_t> memory = std::vector<std::uint8_t>(0x100000);
  std::uint32_t reg = 0;
  int reads = 0;
  devices::Ppc603<Board> cpu{*this};

  std::uint8_t* write_page(std::uint32_t address) {
    return address < 0x100000 || address >= 0xFFF00000 ? &memory[address & 0xFFFFF] : nullptr;
  }
  const std::uint8_t* read_page(std::uint32_t address) { return write_page(address); }
  std::uint64_t io_read(std::uint32_t /*address*/, int /*size*/) {
    ++reads;
    return reg;
  }
  void io_write(std::uint32_t /*address*/, int /*size*/, std::uint64_t value) {
    reg = static_cast<std::uint32_t>(value);
  }

  void word(std::uint32_t address, std::uint32_t value) {
    devices::ppc::write_big<std::uint32_t>(&memory[address], value);
  }
  [[nodiscard]] std::uint32_t word(std::uint32_t address) const {
    return devices::ppc::read_big<std::uint32_t>(&memory[address]);
  }
  void code(std::uint32_t address, std::initializer_list<std::uint32_t> words) {
    for (const std::uint32_t w : words) {
      word(address, w);
      address += 4;
    }
  }
  // Runs from an address until a "branch to itself".
  void go(std::uint32_t address) {
    cpu.set_pc(address);
    for (int i = 0; i < 10000; ++i) {
      std::uint32_t next = 0;
      if (cpu.peek(cpu.pc(), true, next) && next == kStop) {
        return;
      }
      cpu.run(cpu.clocks() + 1);
    }
    FAIL("didn't stop");
  }
  static constexpr std::uint32_t kStop = 0x48000000;
};

constexpr std::uint32_t d_form(unsigned op, unsigned d, unsigned a, unsigned imm) {
  return op << 26 | d << 21 | a << 16 | (imm & 0xFFFF);
}
constexpr std::uint32_t x_form(unsigned d, unsigned a, unsigned b, unsigned xo, unsigned rc = 0) {
  return 31u << 26 | d << 21 | a << 16 | b << 11 | xo << 1 | rc;
}
constexpr std::uint32_t li(unsigned d, unsigned imm) { return d_form(14, d, 0, imm); }
constexpr std::uint32_t lis(unsigned d, unsigned imm) { return d_form(15, d, 0, imm); }
constexpr std::uint32_t ori(unsigned a, unsigned s, unsigned imm) { return d_form(24, s, a, imm); }
constexpr std::uint32_t mtspr(unsigned number, unsigned s) { return x_form(s, number & 31, number >> 5, 467); }
constexpr std::uint32_t mfspr(unsigned d, unsigned number) { return x_form(d, number & 31, number >> 5, 339); }
constexpr std::uint32_t mtmsr(unsigned s) { return x_form(s, 0, 0, 146); }
constexpr std::uint32_t fp(unsigned d, unsigned a, unsigned b, unsigned c, unsigned xo, bool single = false) {
  return (single ? 59u : 63u) << 26 | d << 21 | a << 16 | b << 11 | c << 6 | xo << 1;
}
constexpr std::uint32_t kRfi = 19u << 26 | 50 << 1;

std::uint64_t bits(double value) { return std::bit_cast<std::uint64_t>(value); }

} // namespace

TEST_CASE("PowerPC 603: integers, carries and conditions", "[ppc603]") {
  auto board = std::make_unique<Board>();
  auto& cpu = board->cpu;
  cpu.set_gpr(3, 0xFFFFFFFF);
  cpu.set_gpr(4, 1);
  cpu.set_gpr(5, 0x80000000);
  board->code(0x1000, {
                          x_form(6, 3, 4, 10),                                           // addc r6,r3,r4 = 0, carry
                          x_form(7, 4, 4, 138),                                          // adde r7,r4,r4 = 3
                          x_form(8, 4, 3, 8, 1),                                         // subfc. r8,r4,r3 = r3 - r4
                          x_form(9, 5, 5, 266 | 512, 1),                                 // addo. r9,r5,r5 = 0, overflow
                          x_form(5, 10, 4, 824),                                         // srawi r10,r5,4
                          21u << 26 | 3u << 21 | 11u << 16 | 8 << 11 | 24 << 6 | 7 << 1, // rlwinm r11,r3,8,24,7
                          x_form(5, 12, 0, 26),                                          // cntlzw r12,r5
                          x_form(13, 5, 4, 491),                                         // divw r13,r5,r4
                          x_form(14, 5, 5, 75),                                          // mulhw r14,r5,r5
                          d_form(11, 4, 3, 5),                                           // cmpwi cr1,r3,5
                          Board::kStop,
                      });
  board->go(0x1000);
  CHECK(cpu.gpr(6) == 0);
  CHECK(cpu.gpr(7) == 3);
  CHECK(cpu.gpr(8) == 0xFFFFFFFE);
  CHECK(cpu.gpr(9) == 0);
  CHECK(cpu.gpr(10) == 0xF8000000);
  CHECK(cpu.gpr(11) == 0xFF0000FF);
  CHECK(cpu.gpr(12) == 0);
  CHECK(cpu.gpr(13) == 0x80000000);
  CHECK(cpu.gpr(14) == 0x40000000);
  CHECK((cpu.xer() & 0xC0000000) == 0xC0000000);
  CHECK(cpu.cr() >> 28 == 3);        // equal, and the overflow that stays
  CHECK((cpu.cr() >> 24 & 15) == 9); // less
}

TEST_CASE("PowerPC 603: memory, in its order and turned, and strings", "[ppc603]") {
  auto board = std::make_unique<Board>();
  auto& cpu = board->cpu;
  board->word(0x2000, 0x11223344);
  board->word(0x2004, 0x55667788);
  cpu.set_gpr(3, 0x2000);
  cpu.set_gpr(4, 0x80000000);
  board->code(0x1000, {
                          d_form(32, 5, 3, 1),     // lwz r5,1(r3)
                          d_form(42, 6, 3, 6),     // lha r6,6(r3)
                          x_form(7, 0, 3, 534),    // lwbrx r7,0,r3
                          d_form(37, 5, 3, 16),    // stwu r5,16(r3)
                          x_form(20, 3, 7, 597),   // lswi r20,r3,7
                          d_form(36, 5, 4, 0),     // stw r5,0(r4), a register
                          d_form(32, 8, 4, 0),     // lwz r8,0(r4)
                          x_form(9, 0, 3, 20),     // lwarx r9,0,r3
                          x_form(7, 0, 3, 150, 1), // stwcx. r7,0,r3
                          x_form(10, 0, 0, 19),    // mfcr r10
                          x_form(5, 0, 3, 150, 1), // again, in vain
                          Board::kStop,
                      });
  board->go(0x1000);
  CHECK(cpu.gpr(5) == 0x22334455);
  CHECK(cpu.gpr(6) == 0x7788);
  CHECK(cpu.gpr(7) == 0x44332211);
  CHECK(cpu.gpr(3) == 0x2010);
  CHECK(cpu.gpr(20) == 0x22334455);
  CHECK(cpu.gpr(21) == 0);
  CHECK(cpu.gpr(8) == 0x22334455);
  CHECK(board->reads == 1);
  CHECK(cpu.gpr(9) == 0x22334455);
  CHECK(cpu.gpr(10) >> 28 == 2);
  CHECK(cpu.cr() >> 28 == 0);
  CHECK(board->word(0x2010) == 0x44332211);
}

TEST_CASE("PowerPC 603: floating point and what it says of itself", "[ppc603]") {
  auto board = std::make_unique<Board>();
  auto& cpu = board->cpu;
  const double third = 1.0 / 3.0;
  cpu.set_fpr(1, bits(1.0));
  cpu.set_fpr(2, bits(3.0));
  cpu.set_fpr(3, bits(-2.5));
  cpu.set_fpr(4, bits(0.0));
  cpu.set_gpr(3, 0x2000);
  board->code(0x1000, {
                          ori(9, 31, 0),
                          lis(4, 0),
                          ori(4, 4, 0x3040),
                          mtmsr(4),
                          fp(5, 1, 2, 0, 18),                        // fdiv f5 = 1/3
                          fp(6, 1, 2, 0, 18, true),                  // fdivs
                          fp(7, 1, 3, 2, 29),                        // fmadd f7 = 1*3 - 2.5
                          fp(8, 0, 3, 0, 14),                        // fctiw: to even, -2
                          fp(9, 0, 3, 0, 15),                        // fctiwz: -2
                          fp(10, 1, 4, 0, 18),                       // 1/0
                          fp(11, 4, 4, 0, 18),                       // 0/0
                          63u << 26 | 7u << 23 | 1u << 16 | 2 << 11, // fcmpu cr7,f1,f2
                          fp(12, 0, 0, 0, 583),                      // mffs
                          d_form(52, 6, 3, 0),                       // stfs f6
                          d_form(48, 13, 3, 0),                      // lfs f13
                          Board::kStop,
                      });
  board->go(0x1000);
  CHECK(cpu.fpr(5) == bits(third));
  CHECK(cpu.fpr(6) == bits(static_cast<double>(static_cast<float>(third))));
  CHECK(cpu.fpr(7) == bits(0.5));
  CHECK((cpu.fpr(8) & 0xFFFFFFFF) == 0xFFFFFFFE);
  CHECK((cpu.fpr(9) & 0xFFFFFFFF) == 0xFFFFFFFE);
  CHECK(cpu.fpr(10) == devices::ppc::kInfinity);
  CHECK(cpu.fpr(11) == devices::ppc::kDefaultNan);
  CHECK(cpu.fpr(13) == cpu.fpr(6));
  CHECK((cpu.cr() & 15) == 8);
  using namespace devices::ppc::fpscr;
  CHECK((cpu.fpr(12) & (kFx | kVx | kZx | kXx | kVxZdz)) == (kFx | kVx | kZx | kXx | kVxZdz));
  CHECK((cpu.fpr(12) >> 12 & 15) == 8); // less than
}

TEST_CASE("PowerPC 603: exceptions, and the way back", "[ppc603]") {
  auto board = std::make_unique<Board>();
  auto& cpu = board->cpu;
  // Floating point that isn't there, a call and a trap: each handler counts in r30 and goes on after it.
  for (const std::uint32_t vector : {0x700u, 0x800u, 0xC00u}) {
    board->code(vector, {d_form(14, 30, 30, 1), mfspr(29, 26), d_form(14, 29, 29, vector == 0xC00 ? 0 : 4),
                         mtspr(26, 29), mfspr(28, 27), kRfi});
  }
  board->code(0x1000, {fp(1, 1, 1, 0, 21), 17u << 26 | 2, d_form(3, 31, 0, 0), 0, Board::kStop});
  board->go(0x1000);
  CHECK(cpu.gpr(30) == 4);
  CHECK((cpu.gpr(28) & 0x00080000) != 0); // the last was no instruction at all
}

TEST_CASE("PowerPC 603: the decrementer and an interrupt", "[ppc603]") {
  auto board = std::make_unique<Board>();
  auto& cpu = board->cpu;
  board->code(0x900, {d_form(14, 30, 30, 1), kRfi});
  board->code(0x500, {d_form(14, 31, 31, 1), x_form(5, 0, 0, 146), kRfi});
  board->code(0x1000, {lis(4, 0), ori(4, 4, 0x8040), li(5, 100), mtspr(22, 5), mtmsr(4), Board::kStop});
  cpu.set_pc(0x1000);
  cpu.run(300);
  CHECK(cpu.gpr(30) == 0);
  cpu.run(600);
  CHECK(cpu.gpr(30) == 1);
  CHECK(cpu.pc() == 0x1014);
  cpu.set_interrupt(true);
  cpu.run(cpu.clocks() + 8);
  cpu.set_interrupt(false);
  cpu.run(cpu.clocks() + 50);
  CHECK(cpu.gpr(31) >= 1);
}

// The table's program is the machine's: one that makes an entry by the address that was missed.
TEST_CASE("PowerPC 603: a program fills the translation table", "[ppc603]") {
  auto board = std::make_unique<Board>();
  auto& cpu = board->cpu;
  // r0 to r3 are another set here. Page 40000h and up is at 0 and up.
  const std::initializer_list<std::uint32_t> handler = {
      mfspr(0, 976),                                                 // the address
      21u << 26 | 0u << 21 | 1u << 16 | 0 << 11 | 14 << 6 | 19 << 1, // rlwinm r1,r0,0,14,19: its page
      ori(1, 1, 0x192),                                              // referenced, changed, memory, writable
      mtspr(982, 1),
      x_form(0, 0, 0, 978), // tlbld r0
      mfspr(2, 27),
      31u << 26 | 2u << 21 | 0x80u << 12 | 144 << 1, // the condition register back
      kRfi,
  };
  board->code(0x1100, handler);
  board->code(0x1200, handler);
  board->code(0x300, {li(31, 1), Board::kStop});
  // The first 128K stay where they are, by a block for data and code.
  board->code(0x1000, {
                          li(4, 3),
                          mtspr(528, 4),
                          mtspr(536, 4),
                          li(4, 2),
                          mtspr(529, 4),
                          mtspr(537, 4),
                          lis(4, 0x1234),
                          x_form(4, 0, 0, 210), // the segment
                          li(4, 0x70),
                          mtmsr(4),
                          lis(5, 4),
                          li(6, 77),
                          li(0, 5),
                          d_form(36, 6, 5, 0x2000), // stw r6,2000h(r5)
                          d_form(32, 7, 5, 0x2000),
                          d_form(32, 8, 5, 0x3000),
                          Board::kStop,
                      });
  board->word(0x3000, 0xCAFE);
  board->go(0x1000);
  CHECK(board->word(0x2000) == 77);
  CHECK(cpu.gpr(7) == 77);
  CHECK(cpu.gpr(8) == 0xCAFE);
  CHECK(cpu.gpr(0) == 5); // its own again
  CHECK(cpu.gpr(31) == 0);

  // A state goes on as the machine itself does.
  std::vector<std::byte> state;
  {
    auto writer = emu::StateArchive::writer(state);
    cpu.sync_state(writer);
  }
  const std::uint64_t clocks = cpu.clocks();
  cpu.set_gpr(7, 1);
  auto reader = emu::StateArchive::reader(state);
  cpu.sync_state(reader);
  CHECK(cpu.clocks() == clocks);
  CHECK(cpu.gpr(7) == 77);
}

TEST_CASE("PowerPC 603: instructions as text", "[ppc603]") {
  struct Line {
    std::uint32_t word;
    const char* text;
  };
  constexpr Line kLines[] = {
      {0x38600005, "li"},  {0x7C832378, "mr"},  {0x4E800020, "blr"},  {0x4182FFF8, "beq"},
      {0x48000101, "bl"},  {0x80670008, "lwz"}, {0x7C0802A6, "mflr"}, {0xFC22182A, "fadd"},
      {0x4C000064, "rfi"}, {0x44000002, "sc"},  {0x5463103A, "slwi"}, {0x7C0004AC, "sync"},
  };
  for (const Line& line : kLines) {
    const std::string text = devices::ppc_disassemble(0x1000, line.word);
    CAPTURE(line.text, text);
    CHECK(text.starts_with(line.text));
  }
  // a branch shows where it goes
  CHECK(devices::ppc_disassemble(0x1000, 0x4182FFF8).find("FF8") != std::string::npos);
  CHECK(devices::ppc_disassemble(0x1000, 0x48000101).find("1100") != std::string::npos);
}
