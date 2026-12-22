// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/i80386/i80386.h"
#include "devices/cpu/i8086/i8086.h"
#include "devices/cpu/v30/v30.h"
#include "devices/cpu/x86/tests/board_808x.h"
#include "devices/cpu/x86/tests/flat_bench.h"
#include "devices/cpu/x86/x86_trace.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <string>

using namespace vitrine;
using devices::X86Isa;

namespace {

std::uint64_t value_of(const std::vector<emu::RegisterValue>& registers, const std::string& name) {
  const auto found = std::ranges::find(registers, name, &emu::RegisterValue::name);
  return found == registers.end() ? ~std::uint64_t{0} : found->value;
}

} // namespace

TEST_CASE("x86 trace: an 8086", "[devices][x86][x86-trace]") {
  x86_tests::Board808x<devices::I8086> board;
  board.load(0x10100, {0xB8, 0x34, 0x12, 0x90}); // MOV AX,1234h
  board.start(0x1000, 0x100);
  const auto read = [&](std::uint32_t offset) { return board.memory[0x10000 + (offset & 0xFFFF)]; };
  CHECK(devices::x86_trace_disassembly(board.cpu, read, X86Isa::k8086).starts_with("1000:0100  B8 34 12 "));
  CHECK(devices::x86_trace_disassembly(board.cpu, read, X86Isa::k8086).find("MOV AX, 1234h") != std::string::npos);
  board.cpu.step();
  CHECK(devices::x86_trace_registers(board.cpu).starts_with("AX:1234 "));
  CHECK(value_of(devices::x86_registers(board.cpu), "AX") == 0x1234);
  CHECK(value_of(devices::x86_registers(board.cpu), "PC") == 0x10103);
  CHECK(devices::set_x86_register(board.cpu, "BX", 0x4321));
  CHECK(board.cpu.regs[3] == 0x4321);
  CHECK(devices::set_x86_register(board.cpu, "CS", 0x2000));
  CHECK(value_of(devices::x86_registers(board.cpu), "PC") == 0x20103);
  CHECK_FALSE(devices::set_x86_register(board.cpu, "FS", 0));
  CHECK_FALSE(devices::set_x86_register(board.cpu, "EAX", 0));
}

TEST_CASE("x86 trace: the V30 in 8080 mode", "[devices][x86][x86-trace]") {
  x86_tests::Board808x<devices::V30> board;
  board.load(0x10100, {0x0F, 0xFF, 0x40}); // BRKEM 40h
  board.load(0x100, {0x00, 0x02, 0x00, 0x20});
  board.load(0x20200, {0x3E, 0x55}); // MVI A,55h
  board.start(0x1000, 0x100);
  board.cpu.step();
  REQUIRE_FALSE(board.cpu.native_mode());
  const auto read = [&](std::uint32_t offset) { return board.memory[0x20000 + (offset & 0xFFFF)]; };
  CHECK(devices::disassemble_as_cpu(board.cpu, 0x200, read, X86Isa::kV20).text == "MVI A, 55h");
}

TEST_CASE("x86 trace: an 80286", "[devices][x86][x86-trace]") {
  x86_tests::FlatBench<devices::X86Model::k80286> bench;
  bench.cpu.regs[0] = 0x1234;
  CHECK(devices::x86_trace_registers(bench.cpu).starts_with("AX:1234 "));
  CHECK(value_of(devices::x86_registers(bench.cpu), "MSW") == bench.cpu.cr0());
  CHECK(devices::set_x86_register(bench.cpu, "SP", 0xABCD));
  CHECK(bench.cpu.regs[4] == 0xABCD);
  CHECK_FALSE(devices::set_x86_register(bench.cpu, "FS", 0));
}

TEST_CASE("x86 trace: an 80386", "[devices][x86][x86-trace]") {
  x86_tests::FlatBench<devices::X86Model::k80386Dx> bench;
  bench.place(0x500, {0x66, 0xB8, 0x78, 0x56, 0x34, 0x12}); // MOV EAX,12345678h
  bench.cpu.set_real_segment(1, 0);
  bench.cpu.set_ip(0x500);
  const auto read = [&](std::uint32_t offset) { return bench.memory[offset]; };
  CHECK(devices::x86_trace_disassembly(bench.cpu, read, X86Isa::k80386).starts_with("0000:00000500  66 B8 "));
  bench.cpu.step();
  CHECK(devices::x86_trace_registers(bench.cpu).starts_with("EAX:12345678 "));
  CHECK(value_of(devices::x86_registers(bench.cpu), "EIP") == 0x506);
  CHECK(devices::set_x86_register(bench.cpu, "ECX", 0x89ABCDEF));
  CHECK(bench.cpu.regs[1] == 0x89ABCDEF);
  CHECK(devices::set_x86_register(bench.cpu, "FS", 0x1234));
  CHECK(bench.cpu.segment(4).base == 0x12340);
  CHECK_FALSE(devices::set_x86_register(bench.cpu, "CR0", 1));
}
