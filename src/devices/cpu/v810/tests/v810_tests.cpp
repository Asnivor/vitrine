// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/v810/v810.h"
#include "devices/cpu/v810/v810_disassembler.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <span>
#include <vector>

namespace {

using vitrine::devices::v810_disassemble;
using vitrine::devices::V810Access;
using vitrine::devices::V810Float;
using vitrine::devices::V810Kind;

constexpr std::uint32_t kStart = 0x1000;
constexpr std::uint32_t kOne = 0x3F800000; // 1.0

// Two registers, or a register and five bits.
constexpr std::uint16_t code(unsigned operation, unsigned target, unsigned low) {
  return static_cast<std::uint16_t>(operation << 10 | target << 5 | (low & 31));
}

// 64K again and again, without waits unless `wait` says so.
template <V810Kind kKind = V810Kind::Nvc>
struct Board {
  using Cpu = vitrine::devices::V810<Board, kKind>;

  explicit Board(std::initializer_list<std::uint16_t> program) {
    std::uint32_t address = kStart;
    for (const std::uint16_t half : program) {
      v810_write(address, half, 2);
      address += 2;
    }
    cpu.power_on();
    cpu.set_psw(0);
    cpu.set_pc(kStart);
  }

  std::uint32_t v810_read(std::uint32_t address, int bytes) {
    std::uint32_t value = 0;
    for (int index = bytes; index-- > 0;) {
      value = value << 8 | memory[(address + static_cast<std::uint32_t>(index)) & 0xFFFF];
    }
    return value;
  }
  void v810_write(std::uint32_t address, std::uint32_t value, int bytes) {
    for (int index = 0; index < bytes; ++index) {
      memory[(address + static_cast<std::uint32_t>(index)) & 0xFFFF] = static_cast<std::uint8_t>(value >> (index * 8));
    }
  }
  std::uint32_t v810_read_port(std::uint32_t /*address*/, int /*bytes*/) { return 0x80; }
  void v810_write_port(std::uint32_t address, std::uint32_t value, int /*bytes*/) {
    port = address << 16 | (value & 0xFFFF);
  }
  std::uint32_t v810_fetch(std::uint32_t address) {
    ++fetches;
    return v810_read(address, 2);
  }
  int v810_wait(std::uint32_t /*address*/, int /*bytes*/, V810Access access) {
    return access == V810Access::Fetch ? 0 : wait;
  }

  int run(int steps) {
    int clocks = 0;
    for (int count = 0; count < steps; ++count) {
      clocks += cpu.step();
    }
    return clocks;
  }

  std::vector<std::uint8_t> memory = std::vector<std::uint8_t>(0x10000);
  std::uint32_t port = 0;
  int wait = 0;
  int fetches = 0;
  Cpu cpu{*this};
};

using Nvc = Board<>;

} // namespace

TEST_CASE("V810 sums set the flags", "[v810]") {
  using Cpu = Nvc::Cpu;
  Nvc board{code(0x01, 2, 1), code(0x03, 2, 3), code(0x15, 4, 1), code(0x17, 5, 4)};
  board.cpu.set_reg(1, 0x7FFFFFFF);
  board.cpu.set_reg(2, 1);
  board.cpu.set_reg(4, 3);
  board.cpu.set_reg(5, 0x80000008);
  board.cpu.step(); // add r1, r2
  CHECK(board.cpu.reg(2) == 0x80000000);
  CHECK(board.cpu.psw() == (Cpu::kNegative | Cpu::kOverflow));
  board.cpu.set_reg(3, 0x90000000);
  board.cpu.step(); // cmp r3, r2: less, and a borrow
  CHECK(board.cpu.psw() == (Cpu::kNegative | Cpu::kCarry));
  board.cpu.step(); // shr 1, r4
  CHECK(board.cpu.reg(4) == 1);
  CHECK(board.cpu.psw() == Cpu::kCarry);
  board.cpu.step(); // sar 4, r5
  CHECK(board.cpu.reg(5) == 0xF8000000);
  CHECK(board.cpu.psw() == (Cpu::kNegative | Cpu::kCarry));
}

TEST_CASE("V810 products and quotients leave the rest in r30", "[v810]") {
  using Cpu = Nvc::Cpu;
  Nvc board{code(0x08, 2, 1), code(0x0A, 3, 1), code(0x09, 4, 5), code(0x09, 6, 7), code(0x0B, 8, 0)};
  board.cpu.set_reg(1, 0xFFFFFFFF);
  board.cpu.set_reg(2, 5);
  board.cpu.set_reg(3, 5);
  board.cpu.set_reg(4, 0U - 7);
  board.cpu.set_reg(5, 2);
  board.cpu.set_reg(6, 0x80000000);
  board.cpu.set_reg(7, 0xFFFFFFFF);
  CHECK(board.cpu.step() == 13);
  CHECK(board.cpu.reg(2) == 0U - 5);
  CHECK(board.cpu.reg(30) == 0xFFFFFFFF);
  CHECK((board.cpu.psw() & Cpu::kOverflow) == 0);
  board.cpu.step(); // without a sign
  CHECK(board.cpu.reg(3) == 0U - 5);
  CHECK(board.cpu.reg(30) == 4);
  CHECK((board.cpu.psw() & Cpu::kOverflow) != 0);
  CHECK(board.cpu.step() == 38);
  CHECK(board.cpu.reg(4) == 0U - 3);
  CHECK(board.cpu.reg(30) == 0U - 1);
  board.cpu.step();
  CHECK(board.cpu.reg(6) == 0x80000000);
  CHECK(board.cpu.reg(30) == 0);
  CHECK((board.cpu.psw() & Cpu::kOverflow) != 0);
  board.cpu.step(); // by zero
  CHECK(board.cpu.pc() == 0xFFFFFF80);
  CHECK(board.cpu.system_register(Cpu::kEipc) == kStart + 8);
  CHECK(board.cpu.system_register(Cpu::kEcr) == 0xFF80);
}

TEST_CASE("V810 loads extend the sign, and ports don't", "[v810]") {
  Nvc board{code(0x30, 2, 1), 0x0001,           code(0x31, 3, 1), 0x0003,           code(0x38, 4, 0),
            0x0010,           code(0x34, 3, 1), 0x0004,           code(0x3D, 3, 0), 0x0020};
  board.cpu.set_reg(1, 0x2000);
  board.v810_write(0x2000, 0x8001FF00, 4);
  board.wait = 1;
  CHECK(board.cpu.step() == 2 + 3 + 1); // the second half of the instruction, the load, the wait
  CHECK(board.cpu.reg(2) == 0xFFFFFFFF);
  CHECK(board.cpu.step() == 2 + 2 + 1); // a load after a load
  CHECK(board.cpu.reg(3) == 0xFFFF8001);
  board.cpu.step();
  CHECK(board.cpu.reg(4) == 0x80);
  CHECK(board.cpu.step() == 2 + 1 + 1);
  CHECK(board.v810_read(0x2004, 4) == 0x01);
  board.cpu.step();
  CHECK(board.port == 0x00208001);
}

TEST_CASE("V810 branches count from their own address", "[v810]") {
  Nvc board{code(0x13, 1, 1), static_cast<std::uint16_t>(0x8000 | 2U << 9 | 0x010),
            static_cast<std::uint16_t>(0x8000 | 5U << 9 | 0x1FE), code(0x2B, 31, 31), 0xFFF0};
  board.run(1);                 // cmp 1, r1
  CHECK(board.cpu.step() == 1); // be: no
  CHECK(board.cpu.step() == 3); // br -2
  CHECK(board.cpu.pc() == kStart + 2);
  board.cpu.set_pc(kStart + 6);
  CHECK(board.cpu.step() == 2 + 3); // jal -16
  CHECK(board.cpu.pc() == kStart + 6 - 16);
  CHECK(board.cpu.reg(31) == kStart + 10);
}

TEST_CASE("V810 interrupts, and exceptions within exceptions", "[v810]") {
  using Cpu = Nvc::Cpu;
  Nvc board{code(0x1A, 0, 0), code(0x00, 0, 0)};
  board.cpu.step(); // halt
  CHECK(board.cpu.halted());
  board.cpu.set_psw(5U << 16);
  board.cpu.set_interrupt(4);
  board.cpu.step();
  CHECK(board.cpu.halted()); // too low
  board.cpu.set_psw(4U << 16);
  board.cpu.step();
  CHECK(board.cpu.interrupted());
  CHECK(board.cpu.pc() == 0xFFFFFE40);
  CHECK(board.cpu.system_register(Cpu::kEipc) == kStart + 2);
  CHECK(board.cpu.system_register(Cpu::kEipsw) == 4U << 16);
  CHECK(board.cpu.psw() == (5U << 16 | Cpu::kInException | Cpu::kMasksInterrupts));

  board.v810_write(0xFE40, code(0x18, 0, 17), 2); // trap 17
  board.v810_write(0xFFD0, code(0x18, 0, 2), 2);
  board.cpu.step();
  CHECK(board.cpu.pc() == 0xFFFFFFD0);
  CHECK(board.cpu.system_register(Cpu::kEcr) == 0xFFB1FE40);
  CHECK(board.cpu.system_register(Cpu::kFepc) == 0xFFFFFE42);
  board.cpu.step();
  CHECK(board.cpu.halted()); // for good
  CHECK(board.v810_read(0, 4) == 0xFFFFFFA2);
  CHECK(board.v810_read(8, 4) == 0xFFFFFFD2);
}

TEST_CASE("V810 strings of bits go word by word", "[v810]") {
  Nvc board{code(0x1F, 0, 11), code(0x1F, 0, 2)};
  board.v810_write(0x2000, 0xFFFFFFFF, 4);
  board.v810_write(0x2004, 0xFFFFFFFF, 4);
  board.cpu.set_reg(30, 0x2003); // the low two bits don't count
  board.cpu.set_reg(27, 28);
  board.cpu.set_reg(29, 0x3000);
  board.cpu.set_reg(26, 30);
  board.cpu.set_reg(28, 10);
  board.cpu.step();
  CHECK(board.cpu.pc() == kStart);
  CHECK_FALSE(board.cpu.at_instruction());
  CHECK(board.cpu.reg(28) == 8);
  board.cpu.step();
  CHECK(board.cpu.pc() == kStart + 2);
  CHECK(board.v810_read(0x3000, 4) == 0xC0000000);
  CHECK(board.v810_read(0x3004, 4) == 0xFF);
  CHECK(board.cpu.reg(26) == 8);
  CHECK(board.cpu.reg(27) == 6);
  CHECK(board.cpu.reg(29) == 0x3004);
  CHECK(board.cpu.reg(30) == 0x2004);

  // The first one of 3000h, from bit 1 on.
  board.cpu.set_reg(30, 0x3000);
  board.cpu.set_reg(27, 1);
  board.cpu.set_reg(28, 64);
  board.cpu.set_reg(29, 0);
  board.cpu.step();
  CHECK(board.cpu.pc() == kStart + 4);
  CHECK(board.cpu.reg(29) == 29); // passed over
  CHECK(board.cpu.reg(27) == 29); // the bit before the one found
  CHECK(board.cpu.reg(28) == 64 - 29);
  CHECK((board.cpu.psw() & 1) == 0);
}

TEST_CASE("V810 an interrupt within a string comes back to it", "[v810]") {
  Nvc board{code(0x1F, 0, 11), code(0x00, 0, 0)};
  board.cpu.set_reg(30, 0x2000);
  board.cpu.set_reg(29, 0x3000);
  board.cpu.set_reg(28, 96);
  board.cpu.step();
  board.cpu.set_interrupt(1);
  board.cpu.step();
  CHECK(board.cpu.system_register(Nvc::Cpu::kEipc) == kStart);
  board.cpu.set_interrupt(Nvc::Cpu::kNoInterrupt);
  board.v810_write(0xFE10, code(0x19, 0, 0), 2); // reti
  board.run(3);
  CHECK(board.cpu.reg(28) == 0);
  CHECK(board.cpu.pc() == kStart + 2);
}

TEST_CASE("V810 the cache keeps what it has read", "[v810]") {
  // ldsr r1, chcw; then a loop over two instructions
  Nvc board{code(0x1C, 1, 24), code(0x00, 0, 0), code(0x11, 2, 1),
            static_cast<std::uint16_t>(0x8000 | 5U << 9 | 0x1FE)};
  board.cpu.set_reg(1, 2);
  board.run(3);
  const int fetches = board.fetches;
  board.run(10);
  CHECK(board.fetches == fetches);
  CHECK(board.cpu.reg(2) == 6);

  // Another instruction in memory isn't seen until the line is cleared.
  board.v810_write(kStart + 4, code(0x11, 2, 5), 2);
  board.cpu.set_pc(kStart + 4);
  board.cpu.step();
  CHECK(board.cpu.reg(2) == 7);
}

TEST_CASE("V810 floating point", "[v810]") {
  using vitrine::devices::v810_add;
  using vitrine::devices::v810_compare;
  using vitrine::devices::v810_divide;
  using vitrine::devices::v810_from_integer;
  using vitrine::devices::v810_multiply;
  using vitrine::devices::v810_subtract;
  using vitrine::devices::v810_to_integer;
  constexpr std::uint32_t kMinus = 0x80000000;

  CHECK(v810_add(kOne, kOne).bits == 0x40000000);
  CHECK(v810_subtract(kOne, kOne).bits == 0);
  CHECK(v810_add(kMinus, kMinus).bits == kMinus);
  CHECK(v810_add(kOne, 0x33800000).bits == kOne); // half of the last place: to the even one
  CHECK(v810_add(kOne, 0x33800001).bits == kOne + 1);
  CHECK(v810_subtract(kOne, 0x33000000).bits == kOne); // half of the place below
  CHECK(v810_subtract(kOne, 0x33000001).bits == kOne - 1);
  CHECK(v810_add(kOne, 0x33800000).inexact);
  CHECK(v810_multiply(0x40400000, 0xC0000000).bits == 0xC0C00000); // 3 * -2
  CHECK(v810_divide(kOne, 0x40400000).bits == 0x3EAAAAAB);         // 1 / 3
  CHECK_FALSE(v810_divide(0x40C00000, 0x40400000).inexact);        // 6 / 3

  const V810Float large = v810_multiply(0x7F000000, 0x40800000); // 2^127 * 4
  CHECK(large.overflow);
  CHECK(large.bits == (129U + 127 - 192) << 23);
  const V810Float small = v810_multiply(0x00800000, 0xBF000000); // -2^-127
  CHECK(small.underflow);
  CHECK(small.bits == kMinus);

  CHECK(v810_from_integer(0U - 3).bits == 0xC0400000);
  CHECK(v810_from_integer(0x01000001).bits == 0x4B800000);
  CHECK(v810_to_integer(0x40200000, false)->value == 2); // 2.5
  CHECK(v810_to_integer(0x40600000, false)->value == 4); // 3.5
  CHECK(v810_to_integer(0x40600000, true)->value == 3);
  CHECK(v810_to_integer(0xBF400000, false)->value == 0U - 1); // -0.75
  CHECK(v810_to_integer(0xCF000000, false)->value == kMinus);
  CHECK_FALSE(v810_to_integer(0x4F000000, false).has_value());
  CHECK(v810_compare(0, kMinus) == 0);
  CHECK(v810_compare(0xC0000000, kOne) < 0);
}

TEST_CASE("V810 floating point refuses what it can't take", "[v810]") {
  using Cpu = Nvc::Cpu;
  Nvc board{code(0x3E, 2, 1), 0x04U << 10};
  board.cpu.set_reg(1, 0x7F800000); // infinity
  board.cpu.set_reg(2, kOne);
  board.cpu.step();
  CHECK(board.cpu.pc() == 0xFFFFFF60);
  CHECK(board.cpu.reg(2) == kOne);
  CHECK((board.cpu.psw() & Cpu::kFloatReserved) != 0);
  CHECK(board.cpu.system_register(Cpu::kEipc) == kStart);
}

TEST_CASE("V810 the Virtual Boy's own instructions", "[v810]") {
  const std::initializer_list<std::uint16_t> program = {code(0x3E, 2, 0), 0x08U << 10, code(0x3E, 2, 0), 0x09U << 10,
                                                        code(0x3E, 3, 2), 0x0AU << 10, code(0x3E, 4, 5), 0x0CU << 10};
  Nvc board{program};
  board.cpu.set_reg(2, 0x12345678);
  board.cpu.step();
  CHECK(board.cpu.reg(2) == 0x12347856);
  board.cpu.step();
  CHECK(board.cpu.reg(2) == 0x78561234);
  board.cpu.step();
  CHECK(board.cpu.reg(3) == 0x2C486A1E);
  board.cpu.set_reg(4, 1000);
  board.cpu.set_reg(5, 0xFFFFFFFE);
  board.cpu.step();
  CHECK(board.cpu.reg(4) == 0U - 2000);

  Board<V810Kind::V810> plain{program};
  plain.cpu.step();
  CHECK(plain.cpu.pc() == 0xFFFFFF90);
  CHECK(plain.cpu.system_register(6) == 0x8100);
}

TEST_CASE("V810 goes on from its state", "[v810]") {
  Nvc board{code(0x1C, 1, 24), code(0x11, 2, 1), code(0x1F, 0, 11),
            static_cast<std::uint16_t>(0x8000 | 5U << 9 | 0x1FC)};
  board.cpu.set_reg(1, 2);
  board.cpu.set_reg(28, 1000);
  board.cpu.set_reg(29, 0x4000);
  board.cpu.set_reg(30, 0x3000);
  board.run(5);
  std::vector<std::byte> saved;
  auto writer = vitrine::emu::StateArchive::writer(saved);
  board.cpu.sync_state(writer);
  Nvc other{};
  other.memory = board.memory;
  auto reader = vitrine::emu::StateArchive::reader(saved);
  other.cpu.sync_state(reader);
  CHECK(board.run(100) == other.run(100));
  CHECK(board.cpu.reg(2) == other.cpu.reg(2));
  CHECK(board.cpu.pc() == other.cpu.pc());
}

TEST_CASE("V810 disassembler", "[v810]") {
  CHECK(v810_disassemble(0, code(0x01, 2, 3), 0, true).text == "add sp, r2");
  CHECK(v810_disassemble(0, code(0x2F, 1, 0), 0x0500, true).text == "movhi 0500h, r0, r1");
  CHECK(v810_disassemble(0, code(0x33, 6, 3), 0xFFFC, true).text == "ld.w -4[sp], r6");
  CHECK(v810_disassemble(0x100, 0x8000 | 10U << 9 | 0x1FE, 0, true).text == "bne 000000FEh");
  CHECK(v810_disassemble(0x100, code(0x2B, 0, 0), 0x20, true).text == "jal 00000120h");
  CHECK(v810_disassemble(0, code(0x16, 0, 0), 0, true).text == "cli");
  CHECK(v810_disassemble(0, code(0x16, 0, 0), 0, false).text == "???");
  CHECK(v810_disassemble(0, code(0x3E, 2, 1), 0x1000, true).length == 4);
}
