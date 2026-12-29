// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/arm/arm7tdmi.h"

#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <vector>

using namespace vitrine;

namespace {

constexpr std::uint32_t kStop = 0xEAFFFFFE; // B to itself

// Memory of 256M whose eight top bits don't count but for FFxxxxxxh, where nobody answers. Its pages come as they are used.
struct Board {
  using Cpu = devices::Arm7Tdmi<Board>;

  std::vector<std::unique_ptr<std::vector<std::uint8_t>>> pages{4096};
  Cpu cpu{*this};
  int cycles = 0;
  std::uint32_t lines = 0; // a count that goes on, for programs that wait for the display's line

  std::uint8_t& at(std::uint32_t address) {
    auto& page = pages[address >> 16 & 0xFFF];
    if (!page) {
      page = std::make_unique<std::vector<std::uint8_t>>(0x10000);
    }
    return (*page)[address & 0xFFFF];
  }
  std::uint32_t peek(std::uint32_t address, unsigned bytes) {
    std::uint32_t value = 0;
    for (unsigned i = 0; i < bytes; ++i) {
      value |= std::uint32_t{at(address + i)} << (i * 8);
    }
    return value;
  }
  void poke(std::uint32_t address, std::uint32_t value, unsigned bytes) {
    for (unsigned i = 0; i < bytes; ++i) {
      at(address + i) = static_cast<std::uint8_t>(value >> (i * 8));
    }
  }

  std::uint32_t arm7_fetch(std::uint32_t address, bool thumb, bool /*sequential*/) {
    ++cycles;
    if (address >> 24 == 0xFF) {
      cpu.abort();
    }
    return peek(address, thumb ? 2 : 4);
  }
  std::uint32_t arm7_read(std::uint32_t address, unsigned bytes, bool /*sequential*/) {
    ++cycles;
    if (address >> 24 == 0xFF) {
      cpu.abort();
      return 0xDEADBEEF;
    }
    if ((address & 0xFFFFFFFC) == 0x04000004) { // the display's status and line, as the GBA has them
      ++lines;
      return ((lines & 0xFF) << 16 | (lines & 1)) >> (address & 3) * 8;
    }
    return peek(address, bytes);
  }
  void arm7_write(std::uint32_t address, std::uint32_t value, unsigned bytes, bool /*sequential*/) {
    ++cycles;
    if (address >> 24 == 0xFF) {
      cpu.abort();
      return;
    }
    poke(address, value, bytes);
  }
  void arm7_idle(int count) { cycles += count; }

  void code(std::uint32_t address, std::initializer_list<std::uint32_t> words) {
    for (const std::uint32_t word : words) {
      poke(address, word, 4);
      address += 4;
    }
  }
  void thumb_code(std::uint32_t address, std::initializer_list<std::uint32_t> halves) {
    for (const std::uint32_t half : halves) {
      poke(address, half, 2);
      address += 2;
    }
  }
  // As far as an instruction that goes to itself.
  bool go(std::uint32_t address, int most = 100000) {
    cpu.set_register(15, address);
    return on(most);
  }
  bool on(int most = 100000) {
    for (int i = 0; i < most; ++i) {
      const std::uint32_t before = cpu.pc();
      cpu.step();
      if (cpu.pc() == before) {
        return true;
      }
    }
    return false;
  }
};

} // namespace

TEST_CASE("ARM7TDMI: into Thumb and back, with a long branch", "[arm7tdmi]") {
  auto board = std::make_unique<Board>();
  board->cpu.reset();
  board->code(0x1000, {
                          0xE3A00005, // MOV R0, #5
                          0xE28F1009, // ADD R1, PC, #9: 1015h
                          0xE12FFF11, // BX R1
                          0, 0,
                      });
  board->thumb_code(0x1014, {
                                0x3003,         // ADD R0, #3
                                0xF000, 0xF805, // BL 1024h
                                0x4778,         // BX PC: ARM at 1020h... which is the next word
                                0x46C0, 0x46C0,
                            });
  board->code(0x1020, {kStop});
  board->thumb_code(0x1024, {0x0080, 0x4770}); // LSL R0, #2; BX LR
  REQUIRE(board->go(0x1000));
  CHECK(board->cpu.reg(0) == 32);
  CHECK(board->cpu.reg(14) == 0x101B);
  CHECK_FALSE(board->cpu.thumb());
  CHECK(board->cpu.pc() == 0x1020);
}

TEST_CASE("ARM7TDMI: halfwords, signs and long products", "[arm7tdmi]") {
  auto board = std::make_unique<Board>();
  board->cpu.reset();
  board->poke(0x2000, 0x8180F234, 4);
  board->code(0x1000, {
                          0xE3A01A02, // MOV R1, #2000h
                          0xE1D120B0, // LDRH R2, [R1]
                          0xE1D130F2, // LDRSH R3, [R1, #2]
                          0xE1D140D1, // LDRSB R4, [R1, #1]
                          0xE1D150B1, // LDRH R5, [R1, #1]: turned round
                          0xE1C120B8, // STRH R2, [R1, #8]
                          0xE0876392, // UMULL R6, R7, R2, R3
                          0xE0C98493, // SMULL R8, R9, R3, R4
                          kStop,
                      });
  REQUIRE(board->go(0x1000));
  const auto& cpu = board->cpu;
  CHECK(cpu.reg(2) == 0xF234);
  CHECK(cpu.reg(3) == 0xFFFF8180);
  CHECK(cpu.reg(4) == 0xFFFFFFF2);
  CHECK(cpu.reg(5) == 0x340000F2);
  CHECK(board->peek(0x2008, 4) == 0xF234);
  const std::uint64_t product = std::uint64_t{0xF234} * 0xFFFF8180;
  CHECK((std::uint64_t{cpu.reg(7)} << 32 | cpu.reg(6)) == product);
  CHECK((std::uint64_t{cpu.reg(9)} << 32 | cpu.reg(8)) == static_cast<std::uint64_t>(std::int64_t{-0x7E80} * -14));
}

TEST_CASE("ARM7TDMI: interrupts, refused accesses and calls each have their mode", "[arm7tdmi]") {
  auto board = std::make_unique<Board>();
  auto& cpu = board->cpu;
  cpu.reset();
  board->code(0x04, {0xE1B0F00E}); // undefined: MOVS PC, LR
  board->code(0x08, {0xE2888001, 0xE1B0F00E}); // SWI: ADD R8, R8, #1
  board->code(0x10, {0xE2899001, 0xE25EF004}); // refused: ADD R9, R9, #1; SUBS PC, LR, #4
  board->code(0x18, {0xEA000008});             // IRQ: B 40h
  board->code(0x40, {0xE28AA001, 0xE25EF004});
  board->code(0x1C, {0xE2888010, 0xE25EF004}); // FIQ, with an R8 of its own
  board->code(0x1000, {
                          0xE3A08000, 0xE3A09000, 0xE3A0A000, // MOV R8 to R10, #0
                          0xE10F0000,                         // MRS R0, CPSR
                          0xE3C000DF, 0xE3800010,             // user mode, with both interrupts
                          0xE129F000,                         // MSR CPSR, R0
                          0xEF000000,                         // SWI
                          0xE3E01000,                         // MVN R1, #0
                          0xE5912000,                         // LDR R2, [R1]: refused
                          0xE6000010,                         // no instruction
                          kStop,
                      });
  REQUIRE(board->go(0x1000));
  CHECK((cpu.cpsr() & 0xFF) == 0x10);
  CHECK(cpu.reg(8) == 1);
  CHECK(cpu.reg(9) == 1);
  CHECK(cpu.reg(2) == 0);

  cpu.set_irq(true);
  cpu.step();
  cpu.set_irq(false);
  CHECK((cpu.cpsr() & 0xBF) == 0x92);
  CHECK(cpu.spsr() == 0x10 + (cpu.spsr() & 0xF0000000));
  cpu.set_fiq(true); // it may come in between
  cpu.step();
  cpu.set_fiq(false);
  CHECK((cpu.cpsr() & 0xFF) == 0xD1);

  // A state goes on as the machine itself does.
  std::vector<std::byte> state;
  {
    auto writer = emu::StateArchive::writer(state);
    cpu.sync_state(writer);
  }
  REQUIRE(board->on());
  CHECK(cpu.reg(8) == 1);
  CHECK(cpu.reg(10) == 1);
  auto reader = emu::StateArchive::reader(state);
  cpu.sync_state(reader);
  CHECK((cpu.cpsr() & 0xFF) == 0xD1);
  REQUIRE(board->on());
  CHECK(cpu.reg(10) == 1);
  CHECK((cpu.cpsr() & 0xFF) == 0x10);
}

TEST_CASE("ARM7TDMI: what instructions take", "[arm7tdmi]") {
  auto board = std::make_unique<Board>();
  auto& cpu = board->cpu;
  cpu.reset();
  board->code(0x1000, {
                          0xE1A00000, // MOV R0, R0: 1S
                          0xE1A00110, // MOV R0, R0, LSL R1: 1S and 1I
                          0xE5910000, // LDR R0, [R1]: 1S, 1N and 1I
                          0xE5810000, // STR R0, [R1]: 2N
                          0xE8910005, // LDMIA R1, {R0, R2}: 1S, 1N, 1S and 1I
                          0xE0000392, // MUL R0, R2, R3: 1S and 1I for a factor of a byte
                          0xEA000000, // B: 2S and 1N
                      });
  cpu.set_register(1, 0x2000);
  cpu.set_register(3, 0x7F);
  cpu.set_register(15, 0x1000);
  for (const int wanted : {1, 2, 3, 2, 4, 2, 3}) {
    const int before = board->cycles;
    cpu.step();
    CHECK(board->cycles - before == wanted);
  }
}

// Jsmolka's tests (MIT), made for the Game Boy Advance. They leave the number of the test that failed in R12, or in R7.
TEST_CASE("ARM7TDMI: jsmolka's tests of both instruction sets (local)", "[arm7tdmi]") {
  const std::filesystem::path folder = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/consoles/gba/tests/jsmolka";
  if (!std::filesystem::exists(folder / "arm.gba")) {
    SKIP("no tests/data/local/consoles/gba/tests/jsmolka");
  }
  struct Program {
    const char* file;
    unsigned result;
  };
  for (const Program program : {Program{"arm.gba", 12}, Program{"thumb.gba", 7}}) {
    CAPTURE(program.file);
    std::ifstream in(folder / program.file, std::ios::binary);
    const std::vector<char> rom{std::istreambuf_iterator<char>(in), {}};
    auto board = std::make_unique<Board>();
    std::uint32_t at = 0x08000000;
    for (const char byte : rom) {
      board->at(at++) = static_cast<std::uint8_t>(byte);
    }
    board->code(0x08, {0xE1B0F00E}); // calls of the BIOS come straight back
    board->cpu.reset();
    board->cpu.set_cpsr(0x1F);
    board->cpu.set_register(13, 0x03007F00);
    CHECK(board->go(0x08000000, 5'000'000));
    CHECK(board->cpu.pc() < 0x08002000); // it ended in the program
    CHECK(board->cpu.reg(program.result) == 0);
  }
}
