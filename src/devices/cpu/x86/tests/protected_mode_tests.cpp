// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The protection that the 80286 brought, on it and on its successors. (The 80386's own is tested by test386.asm.)

#include "devices/cpu/i80286/i80286.h"
#include "devices/cpu/i80386/i80386.h"
#include "devices/cpu/x86/tests/protected_bench.h"
#include "emu/state_archive.h"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <type_traits>
#include <vector>

namespace {

using vitrine::devices::X86Model;
using vitrine::x86_tests::ProtectedBench;

template <X86Model kModel>
using ModelTag = std::integral_constant<X86Model, kModel>;

#define VITRINE_PROTECTED_MODELS                                                                                       \
  ModelTag<X86Model::k80286>, ModelTag<X86Model::k80386Sx>, ModelTag<X86Model::k80386Dx>, ModelTag<X86Model::k80486>

} // namespace

TEMPLATE_TEST_CASE("Machine status word: the bits that aren't there are ones before the 80486", "[x86][protected]",
                   VITRINE_PROTECTED_MODELS) {
  ProtectedBench<TestType::value> bench;
  bench.run0({0x0F, 0x01, 0xE0, 0xF4}); // SMSW AX
  CHECK((bench.ax() & 0xFFF0) == (TestType::value == X86Model::k80486 ? 0x0010 : 0xFFF0));
  CHECK((bench.ax() & 1) == 1);
}

TEMPLATE_TEST_CASE("Protected mode: segments keep their base, limit and rights", "[x86][protected]",
                   VITRINE_PROTECTED_MODELS) {
  ProtectedBench<TestType::value> bench;
  using Bench = ProtectedBench<TestType::value>;
  REQUIRE(bench.cpu.protected_mode());
  REQUIRE(bench.cpu.privilege() == 0);
  REQUIRE(bench.cpu.segment(2).limit == 0x0FFF);

  SECTION("inside") {
    bench.write16(Bench::kDataBase + 0x7FFE, 0x1234);
    bench.run0({0xA1, 0xFE, 0x7F, 0xF4}); // MOV AX,[7FFEh]
    CHECK(bench.ax() == 0x1234);
    CHECK((bench.read8(Bench::kGdt + Bench::kData0 + 5) & 1) == 1); // accessed
  }
  SECTION("half outside") {
    bench.run0({0xA1, 0xFF, 0x7F, 0xF4});
    CHECK(bench.vector() == 13);
    CHECK(bench.stacked(0) == 0);
    CHECK(bench.stacked(1) == 0x0200);
    CHECK(bench.stacked(2) == Bench::kCode0);
  }
  SECTION("the stack has a fault of its own") {
    bench.run0({0xBC, 0xFF, 0x0F, 0xB8, 0x18, 0x00, 0x89, 0xE5, 0xFF, 0x76, 0x7F, 0xF4}); // PUSH [BP+7Fh]
    CHECK(bench.vector() == 12);
  }
  SECTION("writing to read-only data") {
    bench.run0({0xB8, 0x48, 0x00, 0x8E, 0xD8, 0xA1, 0x00, 0x00, 0xA3, 0x00, 0x00, 0xF4});
    CHECK(bench.vector() == 13);
    CHECK(bench.stacked(1) == 0x0208);
  }
  SECTION("writing to code") {
    bench.run0({0x2E, 0xA3, 0x00, 0x00, 0xF4});
    CHECK(bench.vector() == 13);
  }
  SECTION("loading execute-only code") {
    bench.run0({0xB8, 0x70, 0x00, 0x8E, 0xD8, 0xF4});
    CHECK(bench.vector() == 13);
    CHECK(bench.stacked(0) == 0x70);
  }
  SECTION("a segment that isn't present") {
    bench.run0({0xB8, 0x50, 0x00, 0x8E, 0xD8, 0xF4});
    CHECK(bench.vector() == 11);
    CHECK(bench.stacked(0) == 0x50);
  }
  SECTION("a stack that isn't present") {
    bench.run0({0xB8, 0x50, 0x00, 0x8E, 0xD0, 0xF4});
    CHECK(bench.vector() == 12);
    CHECK(bench.stacked(0) == 0x50);
  }
  SECTION("a selector past the end of the table") {
    bench.run0({0xB8, 0x88, 0x00, 0x8E, 0xD8, 0xF4});
    CHECK(bench.vector() == 13);
    CHECK(bench.stacked(0) == 0x88);
  }
  SECTION("a null selector loads, but can't be used") {
    bench.run0({0x31, 0xC0, 0x8E, 0xD8, 0xA1, 0x00, 0x00, 0xF4});
    CHECK(bench.vector() == 13);
    CHECK(bench.stacked(0) == 0);
    CHECK(bench.stacked(1) == 0x0204);
  }
  SECTION("a null stack doesn't") {
    bench.run0({0x31, 0xC0, 0x8E, 0xD0, 0xF4});
    CHECK(bench.vector() == 13);
    CHECK(bench.stacked(1) == 0x0202);
  }
  SECTION("data that expands down is above its limit") {
    bench.descriptor(Bench::kExtra, Bench::kDataBase, 0x0FFF, 0x96);
    bench.write16(Bench::kDataBase + 0x1000, 0x4321);
    bench.run0({0xB8, 0x68, 0x00, 0x8E, 0xD8, 0xA1, 0x00, 0x10, 0xA3, 0xFF, 0x0F, 0xF4});
    CHECK(bench.vector() == 13);
    CHECK(bench.stacked(1) == 0x0208);
    CHECK(bench.ax() == 0x4321);
  }
}

TEMPLATE_TEST_CASE("Protected mode: ring 3 is kept from what isn't its own", "[x86][protected]",
                   VITRINE_PROTECTED_MODELS) {
  ProtectedBench<TestType::value> bench;
  using Bench = ProtectedBench<TestType::value>;

  SECTION("data of ring 0") {
    bench.run3({0xB8, 0x10, 0x00, 0x8E, 0xD8});
    CHECK(bench.vector() == 13);
    CHECK(bench.stacked(0) == 0x10);
    CHECK(bench.stacked(1) == 0x0203);
    CHECK(bench.stacked(2) == Bench::kCode3);
    CHECK((bench.stacked(3) & 0x0200) == 0x0200);
    CHECK(bench.stacked(4) == 0x0800);
    CHECK(bench.stacked(5) == Bench::kStack3);
    CHECK((bench.cpu.flags() & 0x0200) == 0); // an interrupt gate
    CHECK(bench.cpu.privilege() == 0);
  }
  SECTION("HLT") {
    bench.run3({0xF4});
    CHECK(bench.vector() == 13);
    CHECK(bench.stacked(1) == 0x0200);
  }
  SECTION("CLI, without IOPL") {
    bench.run3({0xFA});
    CHECK(bench.vector() == 13);
  }
  SECTION("CLI, with IOPL") {
    bench.run3({0xFA, 0xF4}, 0x3202);
    CHECK(bench.vector() == 13);
    CHECK(bench.stacked(1) == 0x0201);
    CHECK((bench.stacked(3) & 0x3200) == 0x3000);
  }
  SECTION("IN, without IOPL") {
    bench.run3({0xE4, 0x10});
    CHECK(bench.vector() == 13);
  }
  SECTION("POPF changes neither IOPL nor IF") {
    bench.run3({0x68, 0x01, 0x30, 0x9D, 0xF4});
    CHECK(bench.vector() == 13);
    CHECK((bench.stacked(3) & 0x3201) == 0x0201);
  }
  SECTION("a jump to ring 0's code") {
    bench.run3({0xEA, 0x00, 0x02, 0x08, 0x00});
    CHECK(bench.vector() == 13);
    CHECK(bench.stacked(0) == 0x08);
  }
  SECTION("conforming code runs in ring 3") {
    bench.place(Bench::kCode0Base + 0x300, {0xF4});
    bench.run3({0xEA, 0x00, 0x03, 0x58, 0x00});
    CHECK(bench.vector() == 13);
    CHECK(bench.stacked(2) == (Bench::kConforming | 3));
  }
  SECTION("INT needs a gate of its level") {
    bench.run3({0xCD, 0x05});
    CHECK(bench.vector() == 13);
    CHECK(bench.stacked(0) == 5 * 8 + 2);
  }
  SECTION("INT through a trap gate") {
    bench.gate(Bench::kIdt + 5 * 8, Bench::kCode0, Bench::kHandlers + 10, 0xE7);
    bench.run3({0xCD, 0x05});
    CHECK(bench.vector() == 5);
    CHECK(bench.stacked(0) == 0x0202);
    CHECK((bench.cpu.flags() & 0x0200) == 0x0200);
  }
}

TEMPLATE_TEST_CASE("Protected mode: a call gate to ring 0 and back", "[x86][protected]", VITRINE_PROTECTED_MODELS) {
  ProtectedBench<TestType::value> bench;
  using Bench = ProtectedBench<TestType::value>;
  bench.gate(Bench::kGdt + Bench::kGate, Bench::kCode0, 0x0300, 0xE4, 2);
  bench.place(Bench::kCode0Base + 0x300, {
                                             0x89, 0xE5,       // MOV BP,SP
                                             0x8B, 0x46, 0x04, // MOV AX,[BP+4]
                                             0x8C, 0xD3,       // MOV BX,SS
                                             0x8C, 0xC9,       // MOV CX,CS
                                             0xB8, 0x10, 0x00, // MOV AX,10h
                                             0x8E, 0xD8,       // MOV DS,AX
                                             0x8B, 0x46, 0x04, // MOV AX,[BP+4]
                                             0xCA, 0x04, 0x00, // RETF 4
                                         });
  bench.run3({
      0x68,
      0x11,
      0x11, // PUSH 1111h
      0x68,
      0x22,
      0x22, // PUSH 2222h
      0x9A,
      0x00,
      0x00,
      0x60,
      0x00, // CALL 60h:0
      0x8C,
      0xDA, // MOV DX,DS
      0xF4, // HLT, which is not allowed
  });
  CHECK(bench.vector() == 13);
  CHECK(bench.stacked(1) == 0x020D);
  CHECK(bench.stacked(2) == Bench::kCode3);
  CHECK(bench.stacked(4) == 0x0800); // the parameters are gone from both stacks
  CHECK(bench.stacked(5) == Bench::kStack3);
  CHECK(bench.ax() == 0x2222);
  CHECK((bench.cpu.regs[3] & 0xFFFF) == Bench::kStack0);
  CHECK((bench.cpu.regs[1] & 0xFFFF) == Bench::kCode0);
  CHECK((bench.cpu.regs[2] & 0xFFFF) == 0); // ring 0's data segment doesn't come back with it
}

TEMPLATE_TEST_CASE("Protected mode: task switches", "[x86][protected]", VITRINE_PROTECTED_MODELS) {
  ProtectedBench<TestType::value> bench;
  using Bench = ProtectedBench<TestType::value>;
  bench.task_segment(Bench::kTss2, Bench::kCode0, 0x0300, Bench::kStack0, 0x0400, Bench::kData0);
  const auto type = [&](std::uint16_t selector) { return bench.read8(Bench::kGdt + selector + 5) & 0x0F; };
  REQUIRE(type(Bench::kTask) == 3);

  SECTION("a jump") {
    bench.place(Bench::kCode0Base + 0x300, {0xF4});
    bench.run0({0xB8, 0x34, 0x12, 0xEA, 0x00, 0x00, 0x40, 0x00});
    CHECK(bench.cpu.ip() == 0x0301);
    CHECK(bench.cpu.task().selector == Bench::kTask2);
    CHECK(type(Bench::kTask) == 1);
    CHECK(type(Bench::kTask2) == 3);
    CHECK((bench.cpu.cr0() & 8) == 8); // the coprocessor isn't this task's
    CHECK((bench.cpu.flags() & 0x4000) == 0);
    CHECK(bench.word(Bench::kTss + 0x0E) == 0x0208);
    CHECK(bench.word(Bench::kTss + 0x12) == 0x1234);
    CHECK((bench.cpu.regs[4] & 0xFFFF) == 0x0400);
  }
  SECTION("a call, and an IRET back") {
    bench.place(Bench::kCode0Base + 0x300, {0xB8, 0x78, 0x56, 0xCF, 0xF4});
    bench.run0({0xB8, 0x34, 0x12, 0x9A, 0x00, 0x00, 0x40, 0x00, 0xF4});
    CHECK(bench.cpu.ip() == 0x0209);
    CHECK(bench.ax() == 0x1234);
    CHECK(bench.cpu.task().selector == Bench::kTask);
    CHECK(bench.word(Bench::kTss2) == Bench::kTask);
    CHECK(bench.word(Bench::kTss2 + 0x0E) == 0x0304); // where it goes on
    CHECK(bench.word(Bench::kTss2 + 0x12) == 0x5678);
    CHECK(type(Bench::kTask) == 3);
    CHECK(type(Bench::kTask2) == 1);
    CHECK((bench.cpu.flags() & 0x4000) == 0);
  }
  SECTION("a fault through a task gate brings its error code") {
    bench.gate(Bench::kIdt + 13 * 8, Bench::kTask2, 0, 0x85);
    bench.place(Bench::kCode0Base + 0x300, {0x58, 0xF4}); // POP AX
    bench.run0({0xB8, 0x88, 0x00, 0x8E, 0xD8, 0xF4});
    CHECK(bench.cpu.ip() == 0x0302);
    CHECK(bench.ax() == 0x88);
    CHECK((bench.cpu.flags() & 0x4000) == 0x4000);
    CHECK(bench.word(Bench::kTss + 0x0E) == 0x0203);
  }
  SECTION("a busy task can't be entered") {
    bench.run0({0xEA, 0x00, 0x00, 0x38, 0x00});
    CHECK(bench.vector() == 13);
    CHECK(bench.stacked(0) == 0x38);
  }
  SECTION("a task whose stack is no stack faults inside the new task") {
    bench.write16(Bench::kTss2 + 0x26, Bench::kReadOnly);
    bench.gate(Bench::kIdt + 10 * 8, Bench::kTask, 0, 0x85);
    bench.run0({0xEA, 0x00, 0x00, 0x40, 0x00, 0xF4});
    // The old task gets the fault, through a gate to it, and carries on after its jump.
    CHECK(bench.cpu.task().selector == Bench::kTask);
    CHECK(bench.cpu.ip() == 0x0206);
    CHECK(bench.stacked(0) == Bench::kReadOnly);
  }
}

TEMPLATE_TEST_CASE("Protected mode: LAR, LSL, VERR, VERW and ARPL", "[x86][protected]", VITRINE_PROTECTED_MODELS) {
  ProtectedBench<TestType::value> bench;
  using Bench = ProtectedBench<TestType::value>;

  SECTION("LAR") {
    bench.run0({0xB9, 0x48, 0x00, 0x0F, 0x02, 0xC1, 0xF4});
    CHECK(bench.ax() == 0xF000);
    CHECK((bench.cpu.flags() & 0x40) != 0);
  }
  SECTION("LSL") {
    bench.run0({0xB9, 0x48, 0x00, 0x0F, 0x03, 0xC1, 0xF4});
    CHECK(bench.ax() == 0x7FFF);
    CHECK((bench.cpu.flags() & 0x40) != 0);
  }
  SECTION("LAR of nothing") {
    bench.run0({0xB8, 0x55, 0x55, 0x31, 0xC9, 0x0F, 0x02, 0xC1, 0xF4});
    CHECK(bench.ax() == 0x5555);
    CHECK((bench.cpu.flags() & 0x40) == 0);
  }
  SECTION("VERR and VERW") {
    bench.run0({0xB9, 0x48, 0x00, 0x0F, 0x00, 0xE1, 0x9C, 0x5A, 0x0F, 0x00, 0xE9, 0xF4});
    CHECK((bench.cpu.regs[2] & 0x40) != 0);
    CHECK((bench.cpu.flags() & 0x40) == 0);
  }
  SECTION("ARPL") {
    bench.run0({0xB8, 0x10, 0x00, 0xB9, 0x23, 0x00, 0x63, 0xC8, 0xF4});
    CHECK(bench.ax() == 0x13);
    CHECK((bench.cpu.flags() & 0x40) != 0);
  }
  static_cast<void>(sizeof(Bench));
}

TEMPLATE_TEST_CASE("Protected mode: faults inside faults", "[x86][protected]", VITRINE_PROTECTED_MODELS) {
  ProtectedBench<TestType::value> bench;
  using Bench = ProtectedBench<TestType::value>;

  SECTION("a double fault") {
    bench.gate(Bench::kIdt + 13 * 8, Bench::kCode0, 0, 0x06); // not present
    bench.run0({0xB8, 0x88, 0x00, 0x8E, 0xD8, 0xF4});
    CHECK(bench.vector() == 8);
    CHECK(bench.stacked(0) == 0);
    CHECK(bench.stacked(1) == 0x0203);
  }
  SECTION("a third one shuts the CPU down until an NMI") {
    bench.gate(Bench::kIdt + 13 * 8, Bench::kCode0, 0, 0x06);
    bench.gate(Bench::kIdt + 8 * 8, Bench::kCode0, 0, 0x06);
    bench.run0({0xB8, 0x88, 0x00, 0x8E, 0xD8, 0xF4});
    CHECK(bench.cpu.shut_down());
    CHECK(bench.shutdowns == 1);
    bench.cpu.set_nmi(true);
    bench.cpu.step();
    bench.finish();
    CHECK_FALSE(bench.cpu.shut_down());
    CHECK(bench.vector() == 2);
  }
  SECTION("an interrupt that can't be delivered says that it came from outside") {
    bench.gate(Bench::kIdt + 20 * 8, Bench::kCode0, 0, 0x06);
    bench.acknowledged_vector = 20;
    bench.cpu.set_intr(true);
    bench.run0({0xFB, 0x90, 0x90, 0xF4});
    CHECK(bench.vector() == 11);
    CHECK(bench.stacked(0) == 20 * 8 + 3);
  }
}

TEMPLATE_TEST_CASE("Protected mode: a state saved in ring 3 goes on the same", "[x86][protected]",
                   VITRINE_PROTECTED_MODELS) {
  using Bench = ProtectedBench<TestType::value>;
  const auto first = std::make_unique<Bench>();
  first->place(Bench::kCode3Base + 0x200, {0x40, 0x01, 0xC3, 0x50, 0xE2, 0xFA, 0xF4}); // INC, ADD, PUSH, LOOP
  first->write16(Bench::kStack0Base + 0x7F6, 0x0200);
  first->write16(Bench::kStack0Base + 0x7F8, Bench::kCode3);
  first->write16(Bench::kStack0Base + 0x7FA, 0x0202);
  first->write16(Bench::kStack0Base + 0x7FC, 0x0800);
  first->write16(Bench::kStack0Base + 0x7FE, Bench::kStack3);
  first->place(Bench::kCode0Base + 0x1F0, {0xB9, 0x40, 0x00, 0xBC, 0xF6, 0x07, 0xCF});
  first->cpu.set_ip(0x1F0);
  for (int i = 0; i < 60; ++i) {
    first->cpu.step();
  }
  REQUIRE(first->cpu.privilege() == 3);

  const auto second = std::make_unique<Bench>();
  second->memory = first->memory;
  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  first->cpu.sync_state(writer);
  auto reader = vitrine::emu::StateArchive::reader(state);
  second->cpu.sync_state(reader);
  for (int i = 0; i < 400; ++i) {
    first->cpu.step();
    second->cpu.step();
    REQUIRE(first->cpu.cycles() == second->cpu.cycles());
    REQUIRE(first->cpu.ip() == second->cpu.ip());
    REQUIRE(first->cpu.regs == second->cpu.regs);
    REQUIRE(first->cpu.flags() == second->cpu.flags());
  }
  CHECK(first->vector() == 13);
  CHECK(first->memory == second->memory);
}

TEST_CASE("80286: LOADALL reaches extended memory from real mode", "[i80286][x86]") {
  vitrine::x86_tests::FlatBench<X86Model::k80286> bench;
  bench.write16(0x81A, 0x0300); // IP
  bench.write16(0x818, 0x0002); // flags
  bench.write16(0x826, 0x0010); // DI
  bench.write16(0x834, 0xBEEF); // AX
  const auto segment = [&](std::uint32_t address, std::uint32_t base) {
    bench.write32(address, base | 0x93000000U);
    bench.write16(address + 4, 0xFFFF);
  };
  segment(0x836, 0x110000); // ES
  segment(0x83C, 0);
  segment(0x842, 0);
  segment(0x848, 0);
  bench.place(0x300, {0x26, 0x89, 0x05, 0xF4}); // MOV ES:[DI],AX
  bench.place(0x200, {0x0F, 0x05});
  bench.cpu.set_real_segment(1, 0);
  bench.cpu.set_ip(0x200);
  for (int i = 0; i < 3; ++i) {
    bench.cpu.step();
  }
  CHECK(bench.cpu.halted());
  CHECK_FALSE(bench.cpu.protected_mode());
  CHECK(bench.word(0x110010) == 0xBEEF);
}

TEST_CASE("80286: protection's instructions are undefined in real mode, and LMSW can't leave protected mode",
          "[i80286][x86]") {
  SECTION("real mode") {
    vitrine::x86_tests::FlatBench<X86Model::k80286> bench;
    bench.write16(6 * 4, 0x0400);
    bench.place(0x400, {0xF4});
    bench.place(0x200, {0x0F, 0x02, 0xC1}); // LAR
    bench.cpu.set_real_segment(1, 0);
    bench.cpu.set_ip(0x200);
    bench.cpu.regs[4] = 0x1000;
    bench.cpu.step();
    bench.cpu.step();
    CHECK(bench.cpu.ip() == 0x401);
    CHECK(bench.word(0x0FFA) == 0x0200);
  }
  SECTION("LMSW") {
    ProtectedBench<X86Model::k80286> bench;
    bench.run0({0x31, 0xC0, 0x0F, 0x01, 0xF0, 0xF4});
    CHECK(bench.cpu.halted());
    CHECK(bench.cpu.protected_mode());
  }
}
