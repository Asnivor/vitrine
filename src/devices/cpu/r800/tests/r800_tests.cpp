// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/r800/r800.h"
#include "devices/cpu/z80/z80.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <vector>

namespace {
using vitrine::devices::R800Memory;

struct Bus {
  std::vector<std::uint8_t> memory = std::vector<std::uint8_t>(0x10000);
  R800Memory speed = R800Memory::Fast;
  std::uint64_t writes = 0; // a hash of what was written and where
  void write(std::uint16_t address, std::uint8_t value) {
    memory[address] = value;
    note(address, value);
  }
  void note(int address, int value) {
    writes = (writes ^ static_cast<std::uint64_t>(address * 256 + value)) * 0x100000001B3ULL;
  }
};

struct FastLink {
  Bus* bus;
  R800Memory speed(std::uint16_t) const { return bus->speed; }
  std::uint8_t read(std::uint16_t address) const { return bus->memory[address]; }
  void write(std::uint16_t address, std::uint8_t value) const { bus->write(address, value); }
  std::uint8_t in(std::uint16_t port) const { return static_cast<std::uint8_t>(port * 7 + 3); }
  void out(std::uint16_t port, std::uint8_t value) const { bus->note(port, value); }
  std::uint8_t vector() const { return 0xFF; }
  void on_exec(std::uint16_t) const {}
};
using Fast = vitrine::devices::R800<FastLink>;

// The clocks from this instruction's first fetch to the next one's end, less a NOP's.
int time_of(std::initializer_list<int> code, R800Memory speed = R800Memory::Fast, int start = 0) {
  Bus bus;
  bus.speed = speed;
  Fast cpu(FastLink{&bus});
  cpu.reset();
  cpu.regs.pc = 0x4000;
  cpu.regs.hl = cpu.regs.ix = 0x8010;
  cpu.regs.de = 0x9010;
  cpu.regs.bc = 0x0302;
  cpu.regs.sp = 0xC010;
  cpu.regs.f = 0;
  bus.memory[0xC011] = 0x50; // RET's address
  cpu.step();                // a NOP, to open the page
  std::copy(code.begin(), code.end(), bus.memory.begin() + 0x4001);
  cpu.cycles = start;
  cpu.step();
  cpu.step(); // a NOP
  return static_cast<int>(cpu.cycles) - start - 1;
}

TEST_CASE("The R800's instructions take the MSX Assembly Page's times", "[r800]") {
  CHECK(time_of({0x00}) == 1);
  CHECK(time_of({0x09}) == 1);                   // ADD HL,BC
  CHECK(time_of({0x3E, 0x12}) == 2);             // LD A,n
  CHECK(time_of({0x7E}) == 4);                   // LD A,(HL)
  CHECK(time_of({0x34}) == 7);                   // INC (HL)
  CHECK(time_of({0xDD, 0x7E, 0x01}) == 7);       // LD A,(IX+1)
  CHECK(time_of({0xDD, 0x34, 0x01}) == 10);      // INC (IX+1)
  CHECK(time_of({0xDD, 0x36, 0x01, 0x02}) == 7); // LD (IX+1),n
  CHECK(time_of({0xDD, 0xCB, 0x01, 0x46}) == 7); // BIT 0,(IX+1)
  CHECK(time_of({0xDD, 0xCB, 0x01, 0xC6}) == 10);
  CHECK(time_of({0xCB, 0x46}) == 5);
  CHECK(time_of({0xCB, 0xC6}) == 8);
  CHECK(time_of({0x22, 0x10, 0x80}) == 7); // LD (nn),HL
  CHECK(time_of({0x32, 0x10, 0x80}) == 6);
  CHECK(time_of({0xC3, 0x00, 0x50}) == 5);
  CHECK(time_of({0xE9}) == 3);
  CHECK(time_of({0x18, 0x02}) == 3);
  CHECK(time_of({0x28, 0x02}) == 2); // JR Z, not taken
  CHECK(time_of({0xCD, 0x00, 0x50}) == 8);
  CHECK(time_of({0xC9}) == 5);
  CHECK(time_of({0xF5}) == 6);
  CHECK(time_of({0xF1}) == 5);
  CHECK(time_of({0xE3}) == 7);
  CHECK(time_of({0xED, 0xA0}) == 7);  // LDI
  CHECK(time_of({0xED, 0xA1}) == 6);  // CPI
  CHECK(time_of({0xED, 0x6F}) == 8);  // RLD
  CHECK(time_of({0xED, 0xC1}) == 14); // MULUB A,B
  CHECK(time_of({0xED, 0xC3}) == 36); // MULUW HL,BC
  CHECK(time_of({0xD3, 0x00}) == 9);  // OUT (n),A on an even clock
  CHECK(time_of({0xD3, 0x00}, R800Memory::Fast, 1) == 10);
  CHECK(time_of({0xED, 0xA3}) == 11); // OUTI
}

TEST_CASE("The R800 waits for a new page, for slow memory and for the refresh", "[r800]") {
  Bus bus;
  Fast cpu(FastLink{&bus});
  cpu.reset();
  cpu.regs.pc = 0x40FE;
  cpu.step();
  const auto start = cpu.cycles;
  cpu.step();
  CHECK(cpu.cycles - start == 1);
  cpu.step();
  CHECK(cpu.cycles - start == 3); // 4100 is in another page
  bus.speed = R800Memory::Rom;
  cpu.step();
  CHECK(cpu.cycles - start == 7);

  bus.speed = R800Memory::Fast;
  cpu.reset();
  const auto begun = cpu.cycles;
  int instructions = 0;
  while (cpu.cycles - begun < 100'000) {
    cpu.step();
    ++instructions;
  }
  // 28 clocks of every 215 (and the page breaks) go missing.
  CHECK(instructions > 85'000);
  CHECK(instructions < 89'000);
}

TEST_CASE("The R800 multiplies", "[r800]") {
  Bus bus;
  Fast cpu(FastLink{&bus});
  cpu.reset();
  bus.memory[0] = 0xED;
  bus.memory[1] = 0xC9; // MULUB A,C
  bus.memory[2] = 0xED;
  bus.memory[3] = 0xF3; // MULUW HL,SP
  cpu.regs.a = 200;
  cpu.regs.bc = 100;
  cpu.regs.f = 0xFF;
  cpu.step();
  CHECK(cpu.regs.hl == 20000);
  CHECK(cpu.regs.f == (Fast::kHalf | Fast::kSubtract | Fast::kCarry));
  cpu.regs.sp = 50000;
  cpu.step();
  CHECK(cpu.regs.de == 1'000'000'000 >> 16);
  CHECK(cpu.regs.hl == (1'000'000'000 & 0xFFFF));
  CHECK((cpu.regs.f & Fast::kCarry) != 0);
}

TEST_CASE("The R800 takes interrupts, one instruction after EI", "[r800]") {
  Bus bus;
  Fast cpu(FastLink{&bus});
  cpu.reset();
  bus.memory[0] = 0xFB; // EI
  cpu.regs.mode = 1;
  cpu.regs.sp = 0x9000;
  cpu.irq = true;
  cpu.step();
  cpu.step(); // NOP
  CHECK(cpu.regs.pc == 2);
  cpu.step();
  CHECK(cpu.regs.pc == 0x38);
  CHECK(bus.memory[0x8FFE] == 2);
  CHECK_FALSE(cpu.regs.iff1);
}

struct SlowLink;
using Slow = vitrine::devices::Z80<SlowLink>;
struct SlowLink {
  Bus* bus;
  std::function<void()>* before; // each instruction, with the last one's results in place
  std::uint8_t FetchMemory(std::uint16_t address) const { return bus->memory[address]; }
  std::uint8_t ReadMemory(std::uint16_t address) const { return bus->memory[address]; }
  void WriteMemory(std::uint16_t address, std::uint8_t value) const { bus->write(address, value); }
  std::uint8_t ReadHardware(std::uint16_t port) const { return static_cast<std::uint8_t>(port * 7 + 3); }
  void WriteHardware(std::uint16_t port, std::uint8_t value) const { bus->note(port, value); }
  std::uint8_t FetchDB() const { return 0xFF; }
  void OnExecFetch(std::uint16_t) const { (*before)(); }
  void IRQCallback() const {}
  void NMICallback() const {}
  void IRQACKCallback() const {}
};

// What the two processors do differently, or what this test can't line up: HALT, the opcode that shifts a one in, the
// multiplications, R, and a prefix before another.
bool differs(const std::vector<std::uint8_t>& memory, std::uint16_t pc) {
  const auto at = [&](int offset) { return memory[static_cast<std::uint16_t>(pc + offset)]; };
  const bool prefixed = at(0) == 0xDD || at(0) == 0xFD;
  const int next = prefixed ? at(1) : at(0);
  if (prefixed && (next == 0xDD || next == 0xFD || next == 0xED)) {
    return true;
  }
  if (next == 0xCB) {
    const int operation = prefixed ? at(3) : at(1);
    return (operation & 0xF8) == 0x30;
  }
  if (next == 0xED) {
    return at(1) >= 0xC0 || at(1) == 0x5F;
  }
  return next == 0x76;
}

TEST_CASE("The R800 computes what a Z80 does", "[r800]") {
  std::uint32_t seed = 12345;
  const auto random = [&seed](std::uint32_t range) {
    seed = seed * 1664525 + 1013904223;
    return (seed >> 8) % range;
  };
  Bus fast_bus;
  for (auto& byte : fast_bus.memory) {
    byte = static_cast<std::uint8_t>(random(256));
  }
  Bus slow_bus = fast_bus;
  Fast fast(FastLink{&fast_bus});
  std::function<void()> before;
  Slow slow(SlowLink{&slow_bus, &before});
  slow.DiscardResetSequence();
  fast.reset();

  constexpr int kDocumented = 0xFF & ~(Fast::kBit3 | Fast::kBit5);
  int count = 0;
  bool started = false, failed = false, repeating_port = false;
  std::uint16_t last_pc = 0;
  const auto compare = [&] {
    const auto& r = fast.regs;
    const int slow_f = slow.Regs[Slow::F];
    const bool same = r.a == slow.Regs[Slow::A] && r.bc == slow.reg16(Slow::C, Slow::B) &&
                      r.de == slow.reg16(Slow::E, Slow::D) && r.hl == slow.reg16(Slow::L, Slow::H) &&
                      r.ix == slow.reg16(Slow::Ixl, Slow::Ixh) && r.iy == slow.reg16(Slow::Iyl, Slow::Iyh) &&
                      r.sp == slow.reg16(Slow::SPl, Slow::SPh) && r.pc == slow.reg16(Slow::PCl, Slow::PCh) &&
                      r.iff1 == slow.IFF1() && r.iff2 == slow.IFF2() && fast_bus.writes == slow_bus.writes &&
                      (((r.f ^ slow_f) & kDocumented) == 0 || (repeating_port && r.pc == last_pc));
    if (!same) {
      INFO("after " << count << " instructions, the last at " << std::hex << last_pc << ": "
                    << int{fast_bus.memory[last_pc]} << ' '
                    << int{fast_bus.memory[static_cast<std::uint16_t>(last_pc + 1)]} << ", F " << int{r.f} << " for "
                    << slow_f);
      CHECK(same);
      failed = true;
    }
    fast.regs.f = static_cast<std::uint8_t>(slow_f);
  };
  before = [&] {
    if (started) {
      compare();
    }
    if (!started || count % 32 == 0) {
      // Other registers now and then, so that the walk doesn't settle into a loop.
      auto& r = fast.regs;
      r = {};
      for (auto* pair : {&r.bc, &r.de, &r.hl, &r.ix, &r.iy, &r.sp, &r.pc, &r.af2, &r.bc2, &r.de2, &r.hl2}) {
        *pair = static_cast<std::uint16_t>(random(0x10000));
      }
      r.a = static_cast<std::uint8_t>(random(256));
      r.f = static_cast<std::uint8_t>(random(256));
      slow.set_reg16(Slow::F, Slow::A, static_cast<std::uint16_t>((r.a << 8) | r.f));
      slow.set_reg16(Slow::C, Slow::B, r.bc);
      slow.set_reg16(Slow::E, Slow::D, r.de);
      slow.set_reg16(Slow::L, Slow::H, r.hl);
      slow.set_reg16(Slow::Ixl, Slow::Ixh, r.ix);
      slow.set_reg16(Slow::Iyl, Slow::Iyh, r.iy);
      slow.set_reg16(Slow::SPl, Slow::SPh, r.sp);
      slow.set_reg16(Slow::PCl, Slow::PCh, r.pc);
      slow.set_reg16(Slow::F_s, Slow::A_s, r.af2);
      slow.set_reg16(Slow::C_s, Slow::B_s, r.bc2);
      slow.set_reg16(Slow::E_s, Slow::D_s, r.de2);
      slow.set_reg16(Slow::L_s, Slow::H_s, r.hl2);
      slow.Regs[Slow::I] = 0;
      slow.SetIFF1(false);
      slow.SetIFF2(false);
      started = true;
    }
    last_pc = fast.regs.pc;
    if (differs(fast_bus.memory, last_pc)) {
      fast_bus.memory[last_pc] = slow_bus.memory[last_pc] = 0;
    }
    const int second = fast_bus.memory[static_cast<std::uint16_t>(last_pc + 1)];
    // (the Z80 shows its half carry and parity unfinished between a repeated IN's or OUT's passes)
    repeating_port = fast_bus.memory[last_pc] == 0xED && (second & 0xF6) == 0xB2;
    ++count;
    fast.step();
  };
  while (count < 300'000 && !failed) {
    slow.ExecuteOne();
  }
  CHECK_FALSE(failed);
}

TEST_CASE("The R800 reset keeps A F and SP but clears machine state", "[r800]") {
  Bus bus;
  Fast cpu(FastLink{&bus});
  cpu.reset();
  cpu.regs.a = 0x12;
  cpu.regs.f = 0x34;
  cpu.regs.sp = 0xABCD;
  cpu.regs.bc = 0x5678;
  cpu.regs.pc = 0x4000;
  cpu.regs.halted = true;
  cpu.reset();

  CHECK(cpu.regs.a == 0x12);
  CHECK(cpu.regs.f == 0x34);
  CHECK(cpu.regs.sp == 0xABCD);
  CHECK(cpu.regs.bc == 0);
  CHECK(cpu.regs.pc == 0);
  CHECK(cpu.regs.i == 0);
  CHECK(cpu.regs.r == 0);
  CHECK_FALSE(cpu.irq);
  CHECK_FALSE(cpu.regs.halted);
  CHECK_FALSE(cpu.regs.iff1);
  CHECK_FALSE(cpu.regs.iff2);
}

TEST_CASE("The R800 addition and subtraction set carry sign and overflow", "[r800]") {
  Bus bus;
  Fast cpu(FastLink{&bus});
  cpu.reset();
  cpu.regs.a = 0x80;
  cpu.regs.bc = 0x8000;
  cpu.regs.f = 0;
  bus.memory[0] = 0x80; // ADD A,B
  cpu.step();
  // 0x80 + 0x80 = 0x100, with carry and signed overflow.
  CHECK(cpu.regs.a == 0);
  CHECK(cpu.regs.f == (Fast::kCarry | Fast::kZero | Fast::kParity));

  cpu.regs.a = 0;
  cpu.regs.bc = 0x0100;
  cpu.regs.f = 0;
  bus.memory[2] = 0x90; // SUB B
  cpu.regs.pc = 2;
  cpu.step();
  // 0 - 1 borrows, is negative, sets half carry and subtract.
  CHECK(cpu.regs.a == 0xFF);
  CHECK(cpu.regs.f == (Fast::kSign | Fast::kBit5 | Fast::kBit3 | Fast::kSubtract | Fast::kHalf | Fast::kCarry));
}

TEST_CASE("The R800 increment wraps and updates zero and half carry", "[r800]") {
  Bus bus;
  Fast cpu(FastLink{&bus});
  cpu.reset();
  cpu.regs.bc = 0xFF00;
  cpu.regs.f = 0;
  bus.memory[0] = 0x04; // INC B
  cpu.step();
  // 0xFF + 1 wraps B to zero. The carry flag is preserved.
  CHECK(cpu.regs.bc == 0);
  CHECK(cpu.regs.f == (Fast::kZero | Fast::kHalf));

  cpu.regs.bc = 0x7F00;
  cpu.regs.f = 0;
  cpu.regs.pc = 0;
  cpu.step();
  // 0x7F + 1 is 0x80: this is also the half and parity overflow case.
  CHECK(cpu.regs.bc == 0x8000);
  CHECK(cpu.regs.f == (Fast::kSign | Fast::kHalf | Fast::kParity));
}

TEST_CASE("The R800 rotate accumulator carries the last discarded bit", "[r800]") {
  Bus bus;
  Fast cpu(FastLink{&bus});
  cpu.reset();
  cpu.regs.a = 0x80;
  cpu.regs.f = 0;
  bus.memory[0] = 0x07; // RLCA
  cpu.step();
  CHECK(cpu.regs.a == 1);
  CHECK(cpu.regs.f == Fast::kCarry);

  cpu.reset();
  cpu.regs.a = 1;
  cpu.regs.f = 0;
  bus.memory[0] = 0x0F; // RRCA
  cpu.step();
  CHECK(cpu.regs.a == 0x80);
  CHECK(cpu.regs.f == Fast::kCarry);
}

TEST_CASE("The R800 repeated LDIR advances all block registers", "[r800]") {
  Bus bus;
  Fast cpu(FastLink{&bus});
  cpu.reset();
  bus.memory[0] = 0xED;
  bus.memory[1] = 0xB0;
  bus.memory[0x1000] = 0x5A;
  cpu.regs.hl = 0x1000;
  cpu.regs.de = 0x2000;
  cpu.regs.bc = 3;
  cpu.step();

  CHECK(bus.memory[0x2000] == 0x5A);
  CHECK(cpu.regs.hl == 0x1001);
  CHECK(cpu.regs.de == 0x2001);
  CHECK(cpu.regs.bc == 2);
  CHECK(cpu.regs.pc == 0);
  CHECK((cpu.regs.f & Fast::kParity) != 0);
}

TEST_CASE("The R800 savestate resumes a repeated block operation", "[r800]") {
  Bus first_bus;
  Fast first(FastLink{&first_bus});
  first.reset();
  first_bus.memory[0] = 0xED;
  first_bus.memory[1] = 0xB0;
  first_bus.memory[0x1000] = 0x5A;
  first_bus.memory[0x1001] = 0xA5;
  first_bus.memory[0x1002] = 0xC3;
  first.regs.hl = 0x1000;
  first.regs.de = 0x2000;
  first.regs.bc = 3;
  first.step();

  std::vector<std::byte> saved;
  auto writer = vitrine::emu::StateArchive::writer(saved);
  first.sync_state(writer);

  Bus second_bus = first_bus;
  Fast second(FastLink{&second_bus});
  auto reader = vitrine::emu::StateArchive::reader(saved);
  second.sync_state(reader);
  reader.finish();

  for (int pass = 0; pass < 2; ++pass) {
    first.step();
    second.step();
    CHECK(first.regs.hl == second.regs.hl);
    CHECK(first.regs.de == second.regs.de);
    CHECK(first.regs.bc == second.regs.bc);
    CHECK(first.regs.pc == second.regs.pc);
    CHECK(first.regs.f == second.regs.f);
    CHECK(first_bus.memory == second_bus.memory);
  }
}

TEST_CASE("The R800 mode 2 interrupt uses the I vector table", "[r800]") {
  Bus bus;
  Fast cpu(FastLink{&bus});
  cpu.reset();
  cpu.regs.i = 0x10;
  cpu.regs.mode = 2;
  cpu.regs.sp = 0x9000;
  cpu.regs.pc = 0x4000;
  cpu.regs.iff1 = true;
  cpu.irq = true;
  bus.memory[0x10FF] = 0x34;
  bus.memory[0x1100] = 0x12;

  cpu.step();
  CHECK(cpu.regs.pc == 0x1234);
  CHECK(cpu.regs.sp == 0x8FFE);
  CHECK(bus.memory[0x8FFE] == 0x00);
  CHECK(bus.memory[0x8FFF] == 0x40);
  CHECK_FALSE(cpu.regs.iff1);
  CHECK_FALSE(cpu.regs.iff2);
}
} // namespace
