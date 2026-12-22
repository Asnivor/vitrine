// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// How fast each CPU runs here, in emulated MHz: vitrine_tests "[x86-speed]", in a release build. It checks nothing.

#include "devices/cpu/i8086/i8086.h"
#include "devices/cpu/v30/v30.h"
#include "devices/cpu/x86/tests/board_808x.h"
#include "devices/cpu/x86/tests/flat_bench.h"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <initializer_list>

namespace {

using vitrine::devices::X86Model;

// Loads, stores, arithmetic, branches, a call with a stack frame, a multiplication and a repeated move, for ever.
constexpr std::initializer_list<int> kProgram = {
    0xBE, 0x00, 0x10,       // MOV SI,1000h
    0xBF, 0x00, 0x20,       // MOV DI,2000h
    0xB9, 0x20, 0x00,       // MOV CX,20h
    0x8B, 0x04, 0x03, 0xC1, // MOV AX,[SI]; ADD AX,CX
    0x89, 0x05,             // MOV [DI],AX
    0x83, 0xC6, 0x02,       // ADD SI,2
    0x83, 0xC7, 0x02,       // ADD DI,2
    0x50, 0x33, 0xD2,       // PUSH AX; XOR DX,DX
    0xD1, 0xE0, 0x73, 0x01, // SHL AX,1; JNC +1
    0x42, 0x5B, 0x3B, 0xC3, // INC DX; POP BX; CMP AX,BX
    0x74, 0x02, 0x2B, 0xC3, // JZ +2; SUB AX,BX
    0xE8, 0x09, 0x00,       // CALL
    0xE2, 0xDF,             // LOOP
    0xB9, 0x10, 0x00,       // MOV CX,10h
    0xF3, 0xA5, 0xEB, 0xD0, // REP MOVSW; JMP to the start
    0x55, 0x8B, 0xEC,       // PUSH BP; MOV BP,SP
    0x8B, 0x46, 0x02,       // MOV AX,[BP+2]
    0xF7, 0xE1, 0x5D, 0xC3, // MUL CX; POP BP; RET
};

template <class Cpu>
void measure(const char* name, Cpu& cpu) {
  using Clock = std::chrono::steady_clock;
  const std::uint64_t first = cpu.cycles();
  const auto start = Clock::now();
  std::uint64_t instructions = 0;
  double seconds = 0;
  while (seconds < 1.0) {
    for (int i = 0; i < 20000; ++i) {
      cpu.step();
    }
    instructions += 20000;
    seconds = std::chrono::duration<double>(Clock::now() - start).count();
  }
  std::printf("%-8s %6.1f MHz, %5.1f million instructions a second\n", name,
              static_cast<double>(cpu.cycles() - first) / seconds / 1e6,
              static_cast<double>(instructions) / seconds / 1e6);
}

template <template <class> class Cpu>
void measure_808x(const char* name) {
  vitrine::x86_tests::Board808x<Cpu> board;
  board.load(0x10500, kProgram);
  board.start(0x1000, 0x500);
  board.cpu.regs[4] = 0x4000;
  measure(name, board.cpu);
}

template <X86Model kModel>
void measure_core(const char* name) {
  vitrine::x86_tests::FlatBench<kModel> bench;
  bench.place(0x500, kProgram);
  for (int segment = 0; segment < 4; ++segment) {
    bench.cpu.set_real_segment(segment, 0);
  }
  bench.cpu.regs[4] = 0x4000;
  bench.cpu.set_ip(0x500);
  measure(name, bench.cpu);
}

} // namespace

TEST_CASE("x86 speed", "[.][x86-speed]") {
  measure_808x<vitrine::devices::I8088>("8088");
  measure_808x<vitrine::devices::I8086>("8086");
  measure_808x<vitrine::devices::V20>("V20");
  measure_808x<vitrine::devices::V30>("V30");
  measure_core<X86Model::k80186>("80186");
  measure_core<X86Model::k80286>("80286");
  measure_core<X86Model::k80386Sx>("80386SX");
  measure_core<X86Model::k80386Dx>("80386DX");
  measure_core<X86Model::k80486>("80486");
}
