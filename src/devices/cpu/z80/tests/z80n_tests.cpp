// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The ZX Spectrum Next's Z80N: what each of its own instructions does and how many T-states it takes (the Next's wiki,
// "Extended Z80 instruction set"), and that a plain Z80 still takes them for the ED prefix's NOPs.

#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_disassembler.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <initializer_list>
#include <utility>
#include <vector>

namespace {

struct Bus {
  std::array<std::uint8_t, 0x10000> memory{};
  std::uint8_t input = 0xFF;
  int fetches = 0;
  int returns = 0;
  std::vector<std::pair<int, int>> registers;
  std::vector<std::pair<int, int>> outputs;
};

struct Link {
  Bus* bus;
  std::uint8_t FetchMemory(std::uint16_t address) { return bus->memory[address]; }
  std::uint8_t ReadMemory(std::uint16_t address) { return bus->memory[address]; }
  void WriteMemory(std::uint16_t address, std::uint8_t value) { bus->memory[address] = value; }
  std::uint8_t ReadHardware(std::uint16_t) { return bus->input; }
  void WriteHardware(std::uint16_t port, std::uint8_t value) { bus->outputs.emplace_back(port, value); }
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t) { ++bus->fetches; }
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
  void WriteNextRegister(std::uint8_t number, std::uint8_t value) { bus->registers.emplace_back(number, value); }
  void OnRetn() { ++bus->returns; }
};

constexpr std::uint16_t kProgram = 0x9000;
constexpr std::uint16_t kStack = 0x8000;

template <bool kNext>
struct Machine {
  using Cpu = vitrine::devices::Z80<Link, kNext>;
  Bus bus;
  Cpu cpu{Link{&bus}};

  explicit Machine(std::initializer_list<int> program) {
    std::ranges::transform(program, bus.memory.begin() + kProgram, [](int byte) { return static_cast<std::uint8_t>(byte); });
    cpu.Reset();
    cpu.DiscardResetSequence();
    pc(kProgram);
    cpu.set_reg16(Cpu::SPl, Cpu::SPh, kStack);
    until_fetch();
  }
  void pc(std::uint16_t address) { cpu.set_reg16(Cpu::PCl, Cpu::PCh, address); }
  void a(int value) { cpu.Regs[Cpu::A] = static_cast<std::uint16_t>(value); }
  void bc(int value) { cpu.set_reg16(Cpu::C, Cpu::B, static_cast<std::uint16_t>(value)); }
  void de(int value) { cpu.set_reg16(Cpu::E, Cpu::D, static_cast<std::uint16_t>(value)); }
  void hl(int value) { cpu.set_reg16(Cpu::L, Cpu::H, static_cast<std::uint16_t>(value)); }
  [[nodiscard]] int a() const { return cpu.Regs[Cpu::A]; }
  [[nodiscard]] int f() const { return cpu.Regs[Cpu::F]; }
  [[nodiscard]] int bc() const { return cpu.reg16(Cpu::C, Cpu::B); }
  [[nodiscard]] int de() const { return cpu.reg16(Cpu::E, Cpu::D); }
  [[nodiscard]] int hl() const { return cpu.reg16(Cpu::L, Cpu::H); }
  [[nodiscard]] int sp() const { return cpu.reg16(Cpu::SPl, Cpu::SPh); }

  // Runs until an opcode has been fetched, and says how many T-states that took: from one fetch to the next, an
  // instruction's length.
  int until_fetch() {
    const int before = bus.fetches;
    int cycles = 0;
    while (bus.fetches == before) {
      cpu.ExecuteOne();
      ++cycles;
    }
    return cycles;
  }
  // The program counter of the instruction that has just been fetched.
  [[nodiscard]] int at() const { return cpu.reg16(Cpu::PCl, Cpu::PCh) - 1; }
};

using Next = Machine<true>;

} // namespace

TEST_CASE("Z80N: A's own instructions", "[z80][z80n]") {
  {
    Next m({0xED, 0x23});
    m.a(0x5C);
    CHECK(m.until_fetch() == 8);
    CHECK(m.a() == 0xC5);
  }
  {
    Next m({0xED, 0x24});
    m.a(0x13);
    CHECK(m.until_fetch() == 8);
    CHECK(m.a() == 0xC8);
  }
  {
    Next m({0xED, 0x27, 0x0F});
    m.a(0xF0);
    CHECK(m.until_fetch() == 11);
    CHECK(m.a() == 0xF0);
    CHECK((m.f() & 0x40) != 0);
    CHECK(m.at() == kProgram + 3);
  }
  {
    Next m({0xED, 0x95});
    m.de(0x0003);
    CHECK(m.until_fetch() == 8);
    CHECK(m.a() == 0x10);
  }
}

TEST_CASE("Z80N: the barrel shifts and the multiplication", "[z80][z80n]") {
  struct Shift {
    int opcode, b, before, after;
  };
  for (const auto& shift : std::initializer_list<Shift>{{0x28, 4, 0x8123, 0x1230},  {0x28, 16, 0xFFFF, 0x0000},
                                                        {0x29, 4, 0x8123, 0xF812},  {0x29, 31, 0x8000, 0xFFFF},
                                                        {0x29, 4, 0x7123, 0x0712},  {0x2A, 4, 0x8123, 0x0812},
                                                        {0x2B, 4, 0x0123, 0xF012},  {0x2B, 16, 0x0123, 0xFFFF},
                                                        {0x2C, 4, 0x8123, 0x1238},  {0x2C, 0, 0x8123, 0x8123},
                                                        {0x2A, 32, 0x8123, 0x8123}, {0x30, 0, 0xFFFE, 0xFD02}}) {
    INFO("opcode " << shift.opcode << ", B " << shift.b << ", DE " << shift.before);
    Next m({0xED, shift.opcode});
    m.bc(shift.b << 8);
    m.de(shift.before);
    CHECK(m.until_fetch() == 8);
    CHECK(m.de() == shift.after);
  }
}

TEST_CASE("Z80N: additions, PUSH nn and NEXTREG", "[z80][z80n]") {
  {
    Next m({0xED, 0x31, 0xED, 0x32, 0xED, 0x33, 0xED, 0x34, 0x34, 0x12, 0xED, 0x35, 0xFF, 0xFF, 0xED, 0x36, 1, 0});
    m.a(0x80);
    m.hl(0x10C0);
    m.de(0xFFFF);
    m.bc(0x0001);
    CHECK(m.until_fetch() == 8);
    CHECK(m.hl() == 0x1140);
    CHECK(m.until_fetch() == 8);
    CHECK(m.de() == 0x007F);
    CHECK(m.until_fetch() == 8);
    CHECK(m.bc() == 0x0081);
    CHECK(m.until_fetch() == 16);
    CHECK(m.hl() == 0x2374);
    CHECK(m.until_fetch() == 16);
    CHECK(m.de() == 0x007E);
    CHECK(m.until_fetch() == 16);
    CHECK(m.bc() == 0x0082);
  }
  {
    Next m({0xED, 0x8A, 0x12, 0x34});
    CHECK(m.until_fetch() == 23);
    CHECK(m.sp() == kStack - 2);
    CHECK(m.bus.memory[kStack - 2] == 0x34);
    CHECK(m.bus.memory[kStack - 1] == 0x12);
  }
  {
    Next m({0xED, 0x91, 0x07, 0x03, 0xED, 0x92, 0x14});
    m.a(0xE3);
    CHECK(m.until_fetch() == 20);
    CHECK(m.until_fetch() == 17);
    CHECK(m.bus.registers == std::vector<std::pair<int, int>>{{0x07, 0x03}, {0x14, 0xE3}});
    CHECK(m.at() == kProgram + 7);
  }
}

TEST_CASE("Z80N: the screen's addresses", "[z80][z80n]") {
  Next address({0xED, 0x94});
  address.de(0xBF17); // 23 across, 191 down
  CHECK(address.until_fetch() == 8);
  CHECK(address.hl() == 0x57E2);
  for (const auto& [before, after] :
       std::initializer_list<std::pair<int, int>>{{0x4000, 0x4100}, {0x4700, 0x4020}, {0x47E5, 0x4805}}) {
    Next m({0xED, 0x93});
    m.hl(before);
    CHECK(m.until_fetch() == 8);
    CHECK(m.hl() == after);
  }
}

TEST_CASE("Z80N: OUTINB and JP (C)", "[z80][z80n]") {
  {
    Next m({0xED, 0x90});
    m.bus.memory[0xA000] = 0x77;
    m.hl(0xA000);
    m.bc(0x123B);
    CHECK(m.until_fetch() == 16);
    CHECK(m.bus.outputs == std::vector<std::pair<int, int>>{{0x123B, 0x77}});
    CHECK(m.hl() == 0xA001);
    CHECK(m.bc() == 0x123B);
  }
  {
    Next m({0xED, 0x98});
    m.bus.input = 0x05;
    CHECK(m.until_fetch() == 13);
    CHECK(m.at() == (kProgram & 0xC000) + 5 * 64);
  }
}

TEST_CASE("Z80N: the copies leave out the byte that is in A", "[z80][z80n]") {
  constexpr std::array<std::uint8_t, 3> kPicture{0x11, 0xE3, 0x33};
  for (const bool down : {false, true}) {
    INFO("down " << down);
    Next m({0xED, down ? 0xBC : 0xB4});
    std::ranges::copy(kPicture, m.bus.memory.begin() + 0xA000);
    std::fill_n(m.bus.memory.begin() + 0xB000, 3, std::uint8_t{0x55});
    m.a(0xE3);
    m.hl(down ? 0xA002 : 0xA000);
    m.de(0xB000);
    m.bc(3);
    CHECK(m.until_fetch() == 21);
    CHECK(m.until_fetch() == 21);
    CHECK(m.until_fetch() == 16);
    CHECK(m.at() == kProgram + 2);
    CHECK(m.bus.memory[0xB000] == (down ? 0x33 : 0x11));
    CHECK(m.bus.memory[0xB001] == 0x55);
    CHECK(m.bus.memory[0xB002] == (down ? 0x11 : 0x33));
    CHECK(m.hl() == (down ? 0x9FFF : 0xA003));
    CHECK(m.de() == 0xB003);
    CHECK(m.bc() == 0);
  }
  {
    Next m({0xED, 0xB7}); // LDPIRX: the eight bytes round and round
    for (int i = 0; i < 8; ++i) {
      m.bus.memory[static_cast<std::size_t>(0xA008 + i)] = static_cast<std::uint8_t>(i);
    }
    m.a(0xFF);
    m.hl(0xA00B); // (its low three bits don't count)
    m.de(0xB006);
    m.bc(4);
    int cycles = 0;
    while (m.bc() != 0) {
      cycles += m.until_fetch();
    }
    CHECK(cycles == 3 * 21 + 16);
    CHECK(m.bus.memory[0xB006] == 6);
    CHECK(m.bus.memory[0xB007] == 7);
    CHECK(m.bus.memory[0xB008] == 0);
    CHECK(m.bus.memory[0xB009] == 1);
    CHECK(m.hl() == 0xA00B);
  }
  {
    Next m({0xED, 0xA5}); // LDWS
    m.bus.memory[0xA0FF] = 0x42;
    m.hl(0xA0FF);
    m.de(0xB010);
    CHECK(m.until_fetch() == 14);
    CHECK(m.bus.memory[0xB010] == 0x42);
    CHECK(m.hl() == 0xA000);
    CHECK(m.de() == 0xB110);
  }
}

TEST_CASE("Z80N: RETN is announced, and a plain Z80 has none of this", "[z80][z80n]") {
  Next next({0xED, 0x45});
  next.bus.memory[kStack] = 0x00;
  next.bus.memory[kStack + 1] = 0xA0;
  CHECK(next.until_fetch() == 14);
  CHECK(next.at() == 0xA000);
  CHECK(next.bus.returns == 1);

  Machine<false> plain({0xED, 0x24, 0xED, 0x31});
  plain.a(0x13);
  plain.hl(0x1000);
  CHECK(plain.until_fetch() == 8);
  CHECK(plain.until_fetch() == 8);
  CHECK(plain.a() == 0x13);
  CHECK(plain.hl() == 0x1000);
  CHECK(plain.bus.returns == 0);
}

TEST_CASE("Z80N: the disassembler", "[z80][z80n]") {
  const auto text = [](std::initializer_list<int> bytes) {
    return vitrine::devices::disassemble_z80n(0, [&](std::uint16_t address) {
      return address < bytes.size() ? static_cast<std::uint8_t>(bytes.begin()[address]) : std::uint8_t{0};
    });
  };
  CHECK(text({0xED, 0x91, 0x07, 0x03}).text == "NEXTREG 07h, 03h");
  CHECK(text({0xED, 0x91, 0x07, 0x03}).length == 4);
  CHECK(text({0xED, 0x8A, 0x12, 0x34}).text == "PUSH 1234h");
  CHECK(text({0xED, 0x34, 0x34, 0x12}).text == "ADD HL, 1234h");
  CHECK(text({0xED, 0xB0}).text == "LDIR");
  CHECK(text({0x3E, 0x05}).length == 2);
}
