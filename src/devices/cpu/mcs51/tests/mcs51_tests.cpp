// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/mcs51/mcs51.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <vector>

namespace {

struct Outside {
  std::array<std::uint8_t, 4> pins{0xFF, 0xFF, 0xFF, 0xFF};
  std::array<std::uint8_t, 0x100> memory{};
  std::vector<int> sent;
};

struct Link {
  Outside* outside;
  std::uint8_t port_in(int port) { return outside->pins[static_cast<std::size_t>(port)]; }
  void port_out(int, std::uint8_t) {}
  std::uint8_t external_read(std::uint16_t address) { return outside->memory[address & 0xFF]; }
  void external_write(std::uint16_t address, std::uint8_t value) { outside->memory[address & 0xFF] = value; }
  void serial_out(std::uint8_t value, bool ninth) { outside->sent.push_back(value | (ninth ? 0x100 : 0)); }
};

struct Bench {
  Outside outside;
  std::vector<std::uint8_t> rom = std::vector<std::uint8_t>(0x1000, 0);
  vitrine::devices::Mcs51<Link> cpu{Link{&outside}, rom};

  Bench() { cpu.reset(); }
  void place(std::size_t at, std::initializer_list<int> bytes) {
    for (const int byte : bytes) {
      rom[at++] = static_cast<std::uint8_t>(byte);
    }
  }
  // Runs until the program reaches an address; the machine cycles it took.
  int run_to(std::uint16_t address, int most = 100'000) {
    int cycles = 0;
    while (cpu.pc() != address && cycles < most) {
      cycles += cpu.step();
    }
    REQUIRE(cpu.pc() == address);
    return cycles;
  }
};

constexpr std::uint8_t kCarry = 0x80;
constexpr std::uint8_t kAuxiliary = 0x40;
constexpr std::uint8_t kOverflow = 0x04;
constexpr std::uint8_t kParity = 0x01;

} // namespace

TEST_CASE("MCS-51: additions and subtractions with their flags", "[mcs51]") {
  Bench bench;
  // The data book's examples.
  bench.place(0, {0x74, 0xC3, 0x24, 0xAA}); // MOV A,#C3; ADD A,#AA
  bench.run_to(4);
  CHECK(bench.cpu.a() == 0x6D);
  CHECK(bench.cpu.psw() == (kCarry | kOverflow | kParity));
  bench.place(4, {0x74, 0xC9, 0xD3, 0x94, 0x54}); // MOV A,#C9; SETB C; SUBB A,#54
  bench.run_to(9);
  CHECK(bench.cpu.a() == 0x74);
  CHECK(bench.cpu.psw() == kOverflow);
  bench.place(9, {0x74, 0x56, 0xD3, 0x34, 0x67, 0xD4}); // 56 + 67 + 1, decimal
  bench.run_to(15);
  CHECK(bench.cpu.a() == 0x24);
  CHECK((bench.cpu.psw() & kCarry) != 0);
}

TEST_CASE("MCS-51: a product and a quotient", "[mcs51]") {
  Bench bench;
  bench.place(0, {0x74, 80, 0x75, 0xF0, 160, 0xA4}); // 80 x 160 = 3200h
  bench.place(6, {0x74, 251, 0x75, 0xF0, 18, 0x84}); // 251 / 18 = 13, 17 left
  CHECK(bench.run_to(6) == 1 + 2 + 4);
  CHECK(bench.cpu.a() == 0x00);
  CHECK(bench.cpu.b() == 0x32);
  CHECK((bench.cpu.psw() & kOverflow) != 0);
  bench.run_to(12);
  CHECK(bench.cpu.a() == 13);
  CHECK(bench.cpu.b() == 17);
  CHECK((bench.cpu.psw() & (kOverflow | kCarry | kAuxiliary)) == 0);
}

TEST_CASE("MCS-51: register banks, memory through R0 and bits", "[mcs51]") {
  Bench bench;
  bench.place(0, {0x75, 0xD0, 0x08});  // MOV PSW,#08: bank 1
  bench.place(3, {0x78, 0x2F});        // MOV R0,#2F
  bench.place(5, {0x76, 0x00});        // MOV @R0,#00
  bench.place(7, {0xD2, 0x7F});        // SETB 7F, the last bit of 2F
  bench.place(9, {0x20, 0x7F, 0x02});  // JB 7F,+2
  bench.place(14, {0x86, 0x30});       // MOV 30,@R0
  bench.place(16, {0x85, 0x30, 0x31}); // MOV 31,30
  bench.run_to(19);
  CHECK(bench.cpu.ram()[0x08] == 0x2F);
  CHECK(bench.cpu.ram()[0x2F] == 0x80);
  CHECK(bench.cpu.ram()[0x31] == 0x80);
}

TEST_CASE("MCS-51: calls, the stack and tables", "[mcs51]") {
  Bench bench;
  bench.place(0, {0x12, 0x01, 0x00, 0x80, 0xFE});                 // LCALL 0100; SJMP $
  bench.place(0x100, {0x90, 0x02, 0x00, 0x74, 0x03, 0x93, 0x22}); // MOVC A,@A+DPTR; RET
  bench.place(0x200, {1, 2, 3, 4});
  bench.run_to(0x100);
  CHECK(bench.cpu.sp() == 9);
  CHECK(bench.cpu.ram()[8] == 3);
  bench.run_to(3);
  CHECK(bench.cpu.a() == 4);
  CHECK(bench.cpu.sp() == 7);
}

TEST_CASE("MCS-51: DJNZ and CJNE", "[mcs51]") {
  Bench bench;
  bench.place(0, {0x7F, 10, 0x04, 0xDF, 0xFD}); // MOV R7,#10; INC A; DJNZ R7,-3
  CHECK(bench.run_to(5) == 1 + 10 * 3);
  CHECK(bench.cpu.a() == 10);
  bench.place(5, {0xB4, 0x20, 0x10}); // CJNE A,#20,+10: less, so the carry is set
  bench.run_to(0x18);
  CHECK((bench.cpu.psw() & kCarry) != 0);
}

TEST_CASE("MCS-51: a port's latch and its pins", "[mcs51]") {
  Bench bench;
  bench.outside.pins[1] = 0x0F;
  bench.place(0, {0xE5, 0x90, 0xD2, 0x90, 0xF5, 0x30}); // MOV A,P1; SETB P1.0; MOV 30,A
  bench.run_to(6);
  CHECK(bench.cpu.ram()[0x30] == 0x0F);
  CHECK(bench.cpu.port(1) == 0xFF); // SETB read the latch
}

TEST_CASE("MCS-51: timer 0 interrupts, and RETI goes back", "[mcs51]") {
  Bench bench;
  bench.place(0, {0x02, 0x00, 0x40});
  bench.place(0x0B, {0x05, 0x30, 0x32});                                     // INC 30; RETI
  bench.place(0x40, {0x75, 0x89, 0x02, 0x75, 0x8C, 0x9C, 0x75, 0x8A, 0x9C}); // mode 2, 100 counts
  bench.place(0x49, {0x75, 0xA8, 0x82, 0xD2, 0x8C, 0x80, 0xFE});             // IE; TR0; SJMP $
  bench.run_to(0x4E);
  int cycles = 0;
  while (cycles < 1000) {
    cycles += bench.cpu.step();
  }
  CHECK(bench.cpu.ram()[0x30] >= 9);
  CHECK(bench.cpu.ram()[0x30] <= 10);
  CHECK(bench.cpu.sp() <= 9);
}

TEST_CASE("MCS-51: the serial port sends at timer 1's rate and receives", "[mcs51]") {
  Bench bench;
  bench.place(0, {0x75, 0x89, 0x20, 0x75, 0x8D, 0xFD, 0x75, 0x8B, 0xFD}); // 9600 baud at 11.0592 MHz
  bench.place(9, {0xD2, 0x8E, 0x75, 0x98, 0x50, 0x75, 0x99, 0x41});       // TR1; mode 1, REN; SBUF
  bench.place(17, {0x30, 0x99, 0xFD});                                    // JNB TI,$
  bench.run_to(17);
  const int cycles = bench.run_to(20);
  CHECK(cycles > 940); // ten bits of 96 machine cycles
  CHECK(cycles < 970);
  REQUIRE(bench.outside.sent.size() == 1);
  CHECK((bench.outside.sent[0] & 0xFF) == 0x41);
  bench.cpu.receive(0x55, true);
  bench.cpu.receive(0x66, true); // lost: the first is still there
  CHECK(bench.cpu.special(0x99) == 0x55);
  CHECK((bench.cpu.special(0x98) & 1) != 0);
}

TEST_CASE("MCS-51: reset restores the public reset values", "[mcs51]") {
  Bench bench;
  bench.cpu.set_a(0x12);
  bench.cpu.set_pc(0x234);
  bench.cpu.ram()[0x30] = 0x56;
  bench.place(0, {0x75, 0x81, 0x12});
  bench.run_to(3);

  bench.cpu.reset();

  // Reset clears the accumulator and special registers, but leaves the user's internal RAM intact.
  CHECK(bench.cpu.pc() == 0);
  CHECK(bench.cpu.a() == 0);
  CHECK(bench.cpu.b() == 0);
  CHECK(bench.cpu.psw() == 0);
  CHECK(bench.cpu.sp() == 7);
  CHECK(bench.cpu.dptr() == 0);
  CHECK(bench.cpu.port(0) == 0xFF);
  CHECK(bench.cpu.port(1) == 0xFF);
  CHECK(bench.cpu.port(2) == 0xFF);
  CHECK(bench.cpu.port(3) == 0xFF);
  CHECK(bench.cpu.special(0x88) == 0);
  CHECK(bench.cpu.special(0x89) == 0);
  CHECK(bench.cpu.special(0x8A) == 0);
  CHECK(bench.cpu.special(0x8D) == 0);
  CHECK(bench.cpu.ram()[0x30] == 0x56);
}

TEST_CASE("MCS-51: timer 1 mode 2 reloads and sets overflow", "[mcs51]") {
  Bench bench;
  bench.place(0, {0x75, 0x89, 0x20, 0x75, 0x8D, 0xFE, 0x75, 0x8B, 0xFF, 0xD2, 0x8E, 0x80, 0xFE});

  bench.run_to(11);

  // FF in TL1 advances to zero, reloads FE into TL1, and sets TF1 in TCON.
  CHECK(bench.cpu.special(0x89) == 0x20);
  CHECK(bench.cpu.special(0x8D) == 0xFE);
  CHECK(bench.cpu.special(0x8B) == 0xFE);
  CHECK((bench.cpu.special(0x88) & 0xC0) == 0xC0);
}

TEST_CASE("MCS-51: level-zero INT0 is taken and RETI returns", "[mcs51]") {
  Bench bench;
  bench.place(0, {0x02, 0x00, 0x40});
  bench.place(3, {0x32}); // RETI
  bench.place(0x40, {0x75, 0xA8, 0x81, 0x75, 0x88, 0x01, 0x80, 0xFE});

  bench.run_to(0x46);
  bench.outside.pins[3] = 0xFB; // P3.2 is low
  bench.cpu.step();

  // INT0 is vector 0003h. The two-byte return address is pushed high first, then low.
  CHECK(bench.cpu.pc() == 3);
  CHECK(bench.cpu.sp() == 9);
  CHECK(bench.cpu.ram()[8] == 0x46);
  CHECK(bench.cpu.ram()[9] == 0);

  bench.cpu.step();

  CHECK(bench.cpu.pc() == 0x46);
  CHECK(bench.cpu.sp() == 7);
}

TEST_CASE("MCS-51: serial mode 1 address filtering ignores data and keeps RI busy", "[mcs51]") {
  Bench bench;
  bench.place(0, {0x75, 0x98, 0x70}); // mode 1, SM2, REN
  bench.run_to(3);

  bench.cpu.receive(0x55, false);
  CHECK(bench.cpu.special(0x99) == 0);
  CHECK((bench.cpu.special(0x98) & 0x01) == 0);

  bench.cpu.receive(0x55, true);
  CHECK(bench.cpu.special(0x99) == 0x55);
  CHECK((bench.cpu.special(0x98) & 0x05) == 0x05);

  bench.cpu.receive(0x66, true);
  CHECK(bench.cpu.special(0x99) == 0x55);
}

TEST_CASE("MCS-51: serial sending continues alike after a half-operation savestate", "[mcs51]") {
  Bench first;
  first.place(0, {0x75, 0x89, 0x20, 0x75, 0x8D, 0xFD, 0x75, 0x8B, 0xFD});
  first.place(9, {0xD2, 0x8E, 0x75, 0x98, 0x50, 0x75, 0x99, 0x41});
  first.place(17, {0x30, 0x99, 0xFD});
  first.run_to(17);

  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  first.cpu.sync_state(writer);

  Bench second;
  second.place(0, {0x75, 0x89, 0x20, 0x75, 0x8D, 0xFD, 0x75, 0x8B, 0xFD});
  second.place(9, {0xD2, 0x8E, 0x75, 0x98, 0x50, 0x75, 0x99, 0x41});
  second.place(17, {0x30, 0x99, 0xFD});
  second.run_to(17);

  auto reader = vitrine::emu::StateArchive::reader(state);
  second.cpu.sync_state(reader);
  reader.finish();

  const int first_cycles = first.run_to(20);
  const int second_cycles = second.run_to(20);

  CHECK(first_cycles == second_cycles);
  CHECK(first.cpu.pc() == 20);
  CHECK(second.cpu.pc() == 20);
  REQUIRE(first.outside.sent.size() == 1);
  REQUIRE(second.outside.sent.size() == 1);
  CHECK((first.outside.sent[0] & 0xFF) == 0x41);
  CHECK(second.outside.sent == first.outside.sent);
}

TEST_CASE("MCS-51: a state comes back as it was", "[mcs51]") {
  Bench bench;
  bench.place(0, {0x04, 0x08, 0x80, 0xFC}); // INC A; INC R0; SJMP
  // whole turns of the loop, so that A and R0 agree
  for (int i = 0; i < 99; ++i) {
    (void)bench.cpu.step();
  }
  std::vector<std::byte> saved;
  auto writer = vitrine::emu::StateArchive::writer(saved);
  bench.cpu.sync_state(writer);
  const std::uint8_t a = bench.cpu.a();
  for (int i = 0; i < 30; ++i) {
    (void)bench.cpu.step();
  }
  auto reader = vitrine::emu::StateArchive::reader(saved);
  bench.cpu.sync_state(reader);
  CHECK(bench.cpu.a() == a);
  CHECK(bench.cpu.ram()[0] == a);
}

TEST_CASE("MCS-51: reset restores the visible reset values", "[mcs51]") {
  Bench bench;
  bench.place(0, {0x74, 0x42, 0x75, 0xD0, 0x18, 0x75, 0x81, 0x20, 0x90, 0x12, 0x34, 0x75, 0x90, 0x55});
  bench.run_to(14);
  bench.cpu.ram()[0x30] = 0x99;

  bench.cpu.reset();

  // Reset sets the working registers and ports to zero or 0xFF, but does not clear internal RAM.
  CHECK(bench.cpu.pc() == 0);
  CHECK(bench.cpu.a() == 0);
  CHECK(bench.cpu.b() == 0);
  CHECK(bench.cpu.psw() == 0);
  CHECK(bench.cpu.sp() == 7);
  CHECK(bench.cpu.dptr() == 0);
  CHECK(bench.cpu.port(0) == 0xFF);
  CHECK(bench.cpu.port(1) == 0xFF);
  CHECK(bench.cpu.port(2) == 0xFF);
  CHECK(bench.cpu.port(3) == 0xFF);
  CHECK(bench.cpu.special(0xA8) == 0); // IE
  CHECK(bench.cpu.special(0x88) == 0); // TCON
  CHECK(bench.cpu.special(0x98) == 0); // SCON
  CHECK(bench.cpu.ram()[0x30] == 0x99);
}

TEST_CASE("MCS-51: serial receive rejects occupied, ninth-bit, and address-only cases", "[mcs51]") {
  Bench bench;
  bench.place(0, {0x75, 0x98, 0x30}); // SM1, SM2 and REN
  bench.run_to(3);

  bench.cpu.receive(0x55, true);
  bench.cpu.receive(0x66, true);  // Lost while RI is still set
  bench.cpu.receive(0x77, false); // Lost by SM2 without the address ninth bit

  CHECK(bench.cpu.special(0x99) == 0x55);
  // RB8 is set, RI is set, and the receive keeps SM1, SM2 and REN.
  CHECK(bench.cpu.special(0x98) == 0x35);
}

TEST_CASE("MCS-51: a saved serial send continues from halfway", "[mcs51]") {
  Bench first;
  Bench second;
  for (Bench* bench : {&first, &second}) {
    bench->place(0, {0x75, 0x98, 0x00}); // Serial mode 0
    bench->place(3, {0x75, 0x99, 0x41}); // Start SBUF 41h
    bench->place(6, {0x80, 0xFE});       // SJMP $
    bench->run_to(6);
  }

  std::vector<std::byte> saved;
  auto writer = vitrine::emu::StateArchive::writer(saved);
  first.cpu.sync_state(writer);
  auto reader = vitrine::emu::StateArchive::reader(saved);
  second.cpu.sync_state(reader);

  for (Bench* bench : {&first, &second}) {
    bench->cpu.step();
    bench->cpu.step();
    bench->cpu.step();
  }

  // The saved send has six bits left after 24 clock units; three SJMP cycles send the remaining six.
  REQUIRE(first.outside.sent.size() == 1);
  REQUIRE(second.outside.sent.size() == 1);
  CHECK((first.outside.sent[0] & 0xFF) == 0x41);
  CHECK(second.outside.sent[0] == first.outside.sent[0]);
  CHECK((first.cpu.special(0x98) & 0x02) != 0); // TI
  CHECK((second.cpu.special(0x98) & 0x02) != 0);
}
