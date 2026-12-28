// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Whole programs on the 6502: Klaus Dormann's functional and decimal-mode tests (GPL-3.0, assembled as
// b2 ships them; kept local in tests/data/local/cpu6502/dormann), and the interrupt lines.

#include "devices/cpu/m6502/m6502.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

namespace {

using vitrine::devices::M6502;
using vitrine::devices::M6502Variant;

struct Ram {
  std::array<std::uint8_t, 65536> mem{};
  bool ff00_written = false;
  std::uint8_t read(std::uint16_t a) { return mem[a]; }
  void write(std::uint16_t a, std::uint8_t v) {
    mem[a] = v;
    ff00_written = ff00_written || a == 0xFF00;
  }
};

std::vector<std::uint8_t> load(const char* name) {
  const auto path = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/cpu6502/dormann" / name;
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// Runs from `start` until the program stops: an instruction that jumps to itself (Dormann's traps) or a
// write to &FF00 (the end of the decimal test). Returns the address it stopped at.
std::uint16_t run(M6502<Ram>& cpu, Ram& ram, std::uint16_t start, std::uint64_t max_cycles) {
  cpu.jump(start, ram.mem[start]);
  std::uint16_t last_pc = 0xFFFF;
  int same = 0;
  for (std::uint64_t i = 0; i < max_cycles && !ram.ff00_written; ++i) {
    cpu.tick();
    if (cpu.sync()) {
      const std::uint16_t pc = cpu.address();
      same = pc == last_pc ? same + 1 : 0;
      if (same >= 2) {
        return pc;
      }
      last_pc = pc;
    }
  }
  return cpu.instruction_pc();
}

} // namespace

TEST_CASE("M6502: Klaus Dormann's functional test, NMOS", "[m6502]") {
  const auto bin = load("6502.bin");
  if (bin.size() != 65536) {
    SKIP("Dormann's 6502.bin is not in tests/data/local/cpu6502/dormann");
  }
  Ram ram;
  std::copy(bin.begin(), bin.end(), ram.mem.begin());
  M6502<Ram> cpu(ram, M6502Variant::Nmos6502);
  const auto stop = run(cpu, ram, 0x0400, 200'000'000);
  // the success trap (6502.lst): lda #0, sta $ff00, jmp *
  CHECK(ram.ff00_written);
  CHECK(cpu.A == 0);
  CHECK(stop >= 0x3443);
}

TEST_CASE("M6502: Klaus Dormann's functional and extended-opcode tests, 65C12", "[m6502]") {
  const auto bin = load("65c02.bin");
  if (bin.size() != 65536) {
    SKIP("Dormann's 65c02.bin is not in tests/data/local/cpu6502/dormann");
  }
  Ram ram;
  std::copy(bin.begin(), bin.end(), ram.mem.begin());
  M6502<Ram> cpu(ram, M6502Variant::Cmos65C12);
  run(cpu, ram, 0x0400, 200'000'000);
  CHECK(ram.ff00_written);
  CHECK(cpu.A == 0);
}

TEST_CASE("M6502: Bruce Clark's decimal mode test (Dormann's build), NMOS and 65C12", "[m6502]") {
  for (const auto& [name, variant] : {std::pair{"d0.bin", M6502Variant::Nmos6502}, std::pair{"d1.bin", M6502Variant::Cmos65C12}}) {
    const auto bin = load(name);
    if (bin.empty()) {
      SKIP("Dormann's decimal tests are not in tests/data/local/cpu6502/dormann");
    }
    Ram ram;
    std::copy(bin.begin(), bin.end(), ram.mem.begin() + 0x200);
    M6502<Ram> cpu(ram, variant);
    run(cpu, ram, 0x0200, 100'000'000);
    INFO(name);
    CHECK(ram.ff00_written);
    CHECK(ram.mem[0x0B] == 0);  // ERROR
  }
}

TEST_CASE("M6502: the 2A03 adds in binary whatever the flag says", "[m6502]") {
  for (const auto variant : {M6502Variant::Nmos6502, M6502Variant::Ricoh2A03}) {
    Ram ram;
    const std::array<std::uint8_t, 14> program = {0xF8, 0x18, 0xA9, 0x19, 0x69, 0x28, 0x85, 0x10, // SED; CLC; 19 + 28
                                                  0x38, 0xE9, 0x09, 0x4C, 0x0B, 0x02};            // SEC; less 09
    std::copy(program.begin(), program.end(), ram.mem.begin() + 0x200);
    ram.mem[0xFFFC] = 0x00;
    ram.mem[0xFFFD] = 0x02;
    M6502<Ram> cpu(ram, variant);
    for (int cycle = 0; cycle < 50; ++cycle) {
      cpu.tick();
    }
    const bool decimal = variant == M6502Variant::Nmos6502;
    CHECK(ram.mem[0x10] == (decimal ? 0x47 : 0x41));
    CHECK(cpu.A == 0x38);
    CHECK((cpu.P & 0x08) != 0);
  }
}

TEST_CASE("M6502: reset, IRQ and NMI", "[m6502]") {
  for (const auto variant : {M6502Variant::Nmos6502, M6502Variant::Cmos65C12}) {
    Ram ram;
    // reset to &0200: CLI, then a loop; IRQ to &0300 (RTI), NMI to &0400 (RTI)
    ram.mem[0xFFFC] = 0x00;
    ram.mem[0xFFFD] = 0x02;
    ram.mem[0xFFFE] = 0x00;
    ram.mem[0xFFFF] = 0x03;
    ram.mem[0xFFFA] = 0x00;
    ram.mem[0xFFFB] = 0x04;
    const std::array<std::uint8_t, 6> main = {0xF8, 0x58, 0xE8, 0x4C, 0x02, 0x02};  // SED; CLI; loop: INX; JMP loop
    std::copy(main.begin(), main.end(), ram.mem.begin() + 0x200);
    ram.mem[0x300] = 0xC8;  // INY
    ram.mem[0x301] = 0x40;  // RTI
    ram.mem[0x400] = 0xE6;  // INC &10
    ram.mem[0x401] = 0x10;
    ram.mem[0x402] = 0x40;  // RTI
    M6502<Ram> cpu(ram, variant);
    for (int i = 0; i < 50; ++i) {
      cpu.tick();
    }
    CHECK(cpu.X > 0);  // reset ran into the loop
    CHECK((cpu.P & 0x04) == 0);
    // an IRQ, held until taken
    cpu.set_irq(true);
    for (int i = 0; i < 20 && cpu.Y == 0; ++i) {
      cpu.tick();
    }
    cpu.set_irq(false);
    CHECK(cpu.Y == 1);
    for (int i = 0; i < 20; ++i) {
      cpu.tick();
    }
    CHECK(cpu.Y == 1);
    // an NMI on an edge only: held high, taken once
    cpu.set_nmi(true);
    for (int i = 0; i < 100; ++i) {
      cpu.tick();
    }
    CHECK(ram.mem[0x10] == 1);
    cpu.set_nmi(false);
    // the 65C12 clears D when it takes an interrupt; the NMOS part leaves it (RTI restores it either way)
    cpu.set_irq(true);
    bool saw_d_clear = false;
    for (int i = 0; i < 30; ++i) {
      cpu.tick();
      if (cpu.instruction_pc() == 0x0300) {
        saw_d_clear = (cpu.P & 0x08) == 0;
        break;
      }
    }
    cpu.set_irq(false);
    CHECK(saw_d_clear == (variant == M6502Variant::Cmos65C12));
  }
}
