// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/x86/tests/flat_bench.h"
#include "devices/cpu/x86/tests/protected_bench.h"
#include "devices/cpu/x87/x87.h"
#include "emu/state_archive.h"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <type_traits>
#include <vector>

namespace {

using vitrine::devices::X86Model;
using vitrine::devices::X87;
using vitrine::devices::X87Model;
using vitrine::devices::x87::Float80;
using vitrine::x86_tests::FlatBench;
using vitrine::x86_tests::ProtectedBench;

template <X86Model kModel>
using ModelTag = std::integral_constant<X86Model, kModel>;

struct Vector {
  int opcode, modrm, control, status, tags;
  Float80 before[3];
  std::uint64_t memory;
  int memory_high;
  int status_after, tags_after;
  Float80 after[3];
  std::uint64_t memory_after;
  int memory_high_after;
  int function;
};

constexpr Vector kVectors[] = {
#include "devices/cpu/x87/tests/x87_vectors.inl"
};

void put(X87::Buffer& buffer, std::size_t at, std::uint64_t value, int bytes) {
  for (int i = 0; i < bytes; ++i) {
    buffer[at + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(value >> (8 * i));
  }
}

std::uint64_t get(const X87::Buffer& buffer, std::size_t at, int bytes) {
  std::uint64_t value = 0;
  for (int i = 0; i < bytes; ++i) {
    value |= static_cast<std::uint64_t>(buffer[at + static_cast<std::size_t>(i)]) << (8 * i);
  }
  return value;
}

// FRSTOR with these; the registers after the third are 0.
void restore(X87& fpu, int control, int status, int tags, const Float80* registers, int count) {
  X87::Buffer buffer{};
  put(buffer, 0, static_cast<std::uint64_t>(control), 4);
  put(buffer, 4, static_cast<std::uint64_t>(status), 4);
  put(buffer, 8, static_cast<std::uint64_t>(tags), 4);
  for (int i = 0; i < count; ++i) {
    put(buffer, 28 + static_cast<std::size_t>(i) * 10, registers[i].significand, 8);
    put(buffer, 36 + static_cast<std::size_t>(i) * 10, registers[i].sign_exponent, 2);
  }
  fpu.execute(0xDD, 0x20, buffer, {}, {true, true});
}

bool near(Float80 a, Float80 b, bool function) {
  const std::uint64_t difference = a.significand - b.significand;
  return a.sign_exponent == b.sign_exponent && (difference == 0 || (function && difference + 1 <= 2));
}

// The bits of a double, to compare with.
constexpr std::uint64_t kThree = 0x4008000000000000;
constexpr std::uint64_t kTwoThirds = 0x3FE5555555555555;

// 2 / 3 to memory at [600h], and the status word to AX: FINIT, FLD1, FLD1, FADDP, FILD word [602h], FDIVP, FSTP qword,
// FNSTSW AX.
template <class Bench>
void divide_two_by_three(Bench& bench) {
  bench.write16(0x700, 3);
  bench.place(0x500, {0xDB, 0xE3, 0xD9, 0xE8, 0xD9, 0xE8, 0xDE, 0xC1, 0xDF, 0x06, 0x00,
                      0x07, 0xDE, 0xF9, 0xDD, 0x1E, 0x00, 0x06, 0xDF, 0xE0, 0xF4});
  for (int segment = 0; segment < 4; ++segment) {
    bench.cpu.set_real_segment(segment, 0);
  }
  bench.cpu.set_ip(0x500);
  for (int i = 0; i < 20 && !bench.cpu.halted(); ++i) {
    bench.cpu.step();
  }
}

} // namespace

TEST_CASE("x87: a real FPU's recorded results", "[x86][x87]") {
  int wrong = 0;
  std::string first;
  for (const Vector& vector : kVectors) {
    X87 fpu(X87Model::k80387);
    restore(fpu, vector.control, vector.status, vector.tags, vector.before, 3);
    const auto opcode = static_cast<std::uint8_t>(vector.opcode);
    const auto modrm = static_cast<std::uint8_t>(vector.modrm);
    X87::Buffer buffer{};
    put(buffer, 0, vector.memory, 8);
    put(buffer, 8, static_cast<std::uint64_t>(vector.memory_high), 2);
    X87::Buffer memory = buffer;
    if (fpu.execute(opcode, modrm, buffer, {}, {true, true})) {
      const int bytes = X87::operand(opcode, modrm, true).bytes;
      put(memory, 0, get(buffer, 0, bytes < 8 ? bytes : 8), bytes < 8 ? bytes : 8);
      if (bytes == 10) {
        put(memory, 8, get(buffer, 8, 2), 2);
      }
    }
    const bool function = vector.function != 0;
    const int status_mask = function ? 0xFDFF : 0xFFFF; // C1 says how the last bit was rounded
    bool right = ((fpu.status_word() ^ vector.status_after) & status_mask) == 0 &&
                 get(memory, 0, 8) == vector.memory_after &&
                 get(memory, 8, 2) == static_cast<std::uint64_t>(vector.memory_high_after);
    for (int i = 0; i < 2; ++i) {
      const bool known = i + ((vector.status_after ^ vector.status) >> 11 & 7 ? 1 : 0) < 3;
      right = right && (!known || near(fpu.stack(i), vector.after[i], function) || fpu.empty(i));
    }
    if (!right) {
      if (wrong == 0) {
        first = std::format("{:02X} {:02X} CW {:04X}: status {:04X} for {:04X}, ST {:04X}:{:016X}", opcode, modrm,
                            vector.control, fpu.status_word(), vector.status_after, fpu.stack(0).sign_exponent,
                            fpu.stack(0).significand);
      }
      ++wrong;
    }
  }
  INFO(first);
  CHECK(wrong == 0);
}

// Movies depend on this: the same bits from every compiler.
TEST_CASE("x87: a long random program ends the same on every platform", "[x86][x87]") {
  std::uint64_t seed = 0x123456789ABCDEF;
  const auto next = [&seed] {
    seed ^= seed << 13;
    seed ^= seed >> 7;
    seed ^= seed << 17;
    return seed;
  };
  std::uint64_t digest = 0xCBF29CE484222325;
  const auto mix = [&digest](std::uint64_t value) { digest = (digest ^ value) * 0x100000001B3; };
  for (const X87Model model : {X87Model::k8087, X87Model::k80287, X87Model::k80387, X87Model::k80486}) {
    X87 fpu(model);
    for (int i = 0; i < 100000; ++i) {
      X87::Buffer buffer{};
      put(buffer, 0, next(), 8);
      put(buffer, 8, 0x3FC0 + (next() & 0x7F), 2);
      auto opcode = static_cast<std::uint8_t>(0xD8 + (next() & 7));
      auto modrm = static_cast<std::uint8_t>(next() >> 20);
      if ((next() & 3) == 0) { // keep the stack filled
        opcode = 0xDB;
        modrm = 0x28;
      }
      if (fpu.execute(opcode, modrm, buffer, {}, {})) {
        mix(get(buffer, 0, 8));
      }
      mix(fpu.status_word());
      mix(fpu.stack(0).significand);
      mix(fpu.stack(0).sign_exponent);
      mix(static_cast<std::uint64_t>(fpu.clocks()));
    }
  }
  CHECK(digest == 0xE3BB188EC7100F96);
}

TEST_CASE("x87: the usual test for a coprocessor's kind", "[x86][x87]") {
  // 1/0 and its negative are the same infinity on an 8087 and an 80287, and not on the later ones.
  for (const X87Model model : {X87Model::k8087, X87Model::k80287, X87Model::k80387, X87Model::k80486}) {
    X87 fpu(model);
    X87::Buffer buffer{};
    const auto run = [&](int opcode, int modrm) {
      fpu.execute(static_cast<std::uint8_t>(opcode), static_cast<std::uint8_t>(modrm), buffer, {}, {});
    };
    CHECK(fpu.status_word() == 0);
    CHECK(fpu.control_word() == (model == X87Model::k8087 ? 0x3FF : 0x37F));
    run(0xD9, 0xE8); // FLD1
    run(0xD9, 0xEE); // FLDZ
    run(0xDE, 0xF9); // FDIVP
    run(0xD9, 0xC0); // FLD ST
    run(0xD9, 0xE0); // FCHS
    run(0xDE, 0xD9); // FCOMPP
    const bool equal = (fpu.status_word() & 0x4000) != 0;
    CHECK(equal == (model == X87Model::k8087 || model == X87Model::k80287));
  }
}

TEMPLATE_TEST_CASE("x87: beside a CPU", "[x86][x87]", ModelTag<X86Model::k80186>, ModelTag<X86Model::k80286>,
                   ModelTag<X86Model::k80386Sx>, ModelTag<X86Model::k80386Dx>, ModelTag<X86Model::k80486>) {
  constexpr X86Model kModel = TestType::value;
  FlatBench<kModel> bench;
  bench.fpu.emplace(kModel == X86Model::k80186   ? X87Model::k8087
                    : kModel == X86Model::k80286 ? X87Model::k80287
                    : kModel == X86Model::k80486 ? X87Model::k80486
                                                 : X87Model::k80387);
  bench.cpu.regs[0] = 0xFFFF;
  divide_two_by_three(bench);
  CHECK((bench.dword(0x600) | static_cast<std::uint64_t>(bench.dword(0x604)) << 32) == kTwoThirds);
  if (kModel != X86Model::k80186) { // the 8087 has no FNSTSW AX
    CHECK((bench.cpu.regs[0] & 0xFFFF) == 0x0020);
  }
  CHECK(bench.fpu->empty(0));
}

TEST_CASE("x87: without one, the CPU goes on and nothing is stored", "[x86][x87]") {
  FlatBench<X86Model::k80286> bench;
  bench.write32(0x600, 0x12345678);
  bench.cpu.regs[0] = 0x5A5A;
  divide_two_by_three(bench);
  CHECK(bench.cpu.halted());
  CHECK(bench.dword(0x600) == 0x12345678);
  CHECK((bench.cpu.regs[0] & 0xFFFF) == 0x5A5A);
}

TEMPLATE_TEST_CASE("x87: exceptions reach the CPU at the next x87 instruction", "[x86][x87]",
                   ModelTag<X86Model::k80286>, ModelTag<X86Model::k80386Dx>, ModelTag<X86Model::k80486>) {
  ProtectedBench<TestType::value> bench;
  bench.fpu.emplace(X87Model::k80387);
  bench.write16(ProtectedBench<TestType::value>::kDataBase + 0x100, 0x037B); // division by zero isn't masked
  // FNINIT, FLDCW [100h], FLD1, FLDZ, FDIVP; NOP; FNSTSW AX; WAIT
  bench.run0({0xDB, 0xE3, 0xD9, 0x2E, 0x00, 0x01, 0xD9, 0xE8, 0xD9, 0xEE, 0xDE, 0xF9, 0x90, 0xDF, 0xE0, 0x9B, 0xF4});
  CHECK(bench.vector() == 16);
  CHECK((bench.ax() & 0xFF) == 0x84);
  CHECK(bench.stacked(0) == 0x20F); // the WAIT itself
  CHECK(!bench.fpu->empty(1));      // the operands are still there
}

TEST_CASE("x87: CR0's TS and EM bits raise exception 7", "[x86][x87]") {
  ProtectedBench<X86Model::k80386Dx> bench;
  bench.fpu.emplace(X87Model::k80387);
  // MOV EAX,CR0; OR AL,8; MOV CR0,EAX; FLD1
  bench.run0({0x0F, 0x20, 0xC0, 0x0C, 0x08, 0x0F, 0x22, 0xC0, 0xD9, 0xE8, 0xF4});
  CHECK(bench.vector() == 7);
  CHECK(bench.fpu->empty(0));
}

TEST_CASE("x87: a store that faults leaves the coprocessor as it was", "[x86][x87]") {
  using Bench = ProtectedBench<X86Model::k80386Dx>;
  Bench bench;
  bench.fpu.emplace(X87Model::k80387);
  // FLD1; FSTP qword [7FFCh], whose second half is past the limit
  bench.run0({0xD9, 0xE8, 0xDD, 0x1E, 0xFC, 0x7F, 0xF4});
  CHECK(bench.vector() == 13);
  CHECK(!bench.fpu->empty(0));
  CHECK(bench.fpu->stack(0) == Float80::one());
}

TEST_CASE("x87: FSAVE's four formats", "[x86][x87]") {
  X87 fpu(X87Model::k80387);
  X87::Buffer buffer{};
  X87::Pointers pointers;
  pointers.code_selector = 0x1234;
  pointers.code_offset = 0x5678;
  pointers.code_linear = 0xABCDE;
  pointers.data_selector = 0x4321;
  pointers.data_offset = 0x8765;
  pointers.data_linear = 0x54321;
  put(buffer, 0, kThree, 8);
  fpu.execute(0xDD, 0x06, buffer, pointers, {}); // FLD qword
  const X87 loaded = fpu;
  for (const bool wide : {false, true}) {
    for (const bool selectors : {false, true}) {
      fpu = loaded;
      buffer.fill(0);
      REQUIRE(fpu.execute(0xDD, 0x36, buffer, {}, {selectors, wide}));
      CHECK(fpu.tag_word() == 0xFFFF); // initialized
      const int step = wide ? 4 : 2;
      const auto field = [&](int index) {
        return static_cast<std::uint32_t>(get(buffer, static_cast<std::size_t>(index * step), step));
      };
      CHECK((field(0) & 0xFFFF) == 0x037F);
      CHECK((field(1) & 0xFFFF) == 0x3800);
      CHECK((field(2) & 0xFFFF) == 0x3FFF);
      if (selectors) {
        CHECK((field(3) & 0xFFFF) == 0x5678);
        CHECK((field(4) & 0xFFFF) == 0x1234);
        CHECK((field(5) & 0xFFFF) == 0x8765);
        CHECK((field(6) & 0xFFFF) == 0x4321);
      } else {
        CHECK((field(3) & 0xFFFF) == 0xBCDE);
        CHECK(field(4) == 0xA506);
        CHECK((field(5) & 0xFFFF) == 0x4321);
        CHECK(field(6) == 0x5000);
      }
      const auto registers = static_cast<std::size_t>(7 * step);
      CHECK(get(buffer, registers, 8) == 0xC000000000000000);
      CHECK(get(buffer, registers + 8, 2) == 0x4000);
      fpu.execute(0xDD, 0x26, buffer, {}, {selectors, wide}); // FRSTOR
      CHECK(fpu.tag_word() == loaded.tag_word());
      CHECK(fpu.stack(0) == loaded.stack(0));
    }
  }
}

TEST_CASE("x87: an 8087's operands over the 8086's bus", "[x86][x87]") {
  X87 fpu(X87Model::k8087);
  std::array<std::uint8_t, 32> memory{};
  memory[0] = 0x10; // 10000
  memory[1] = 0x27;
  const auto run = [&](int opcode, int modrm, std::uint32_t address) {
    fpu.execute_on_bus(
        static_cast<std::uint8_t>(opcode), static_cast<std::uint8_t>(modrm), address, 0,
        [&](std::uint32_t at) { return memory[at]; },
        [&](std::uint32_t at, std::uint8_t value) { memory[at] = value; });
  };
  run(0xDF, 0x06, 0);  // FILD word
  run(0xD9, 0xFA, 0);  // FSQRT
  run(0xDF, 0x36, 16); // FBSTP
  CHECK(memory[16] == 0x00);
  CHECK(memory[17] == 0x01);
  CHECK(memory[25] == 0x00);
  CHECK(fpu.empty(0));
}

TEST_CASE("x87: savestates", "[x86][x87]") {
  X87 fpu(X87Model::k80387);
  X87::Buffer buffer{};
  fpu.execute(0xD9, 0xEB, buffer, {}, {}); // FLDPI
  fpu.execute(0xD9, 0xFE, buffer, {}, {}); // FSIN
  std::vector<std::byte> state;
  vitrine::emu::StateArchive writer = vitrine::emu::StateArchive::writer(state);
  fpu.sync_state(writer);
  X87 other(X87Model::k80387);
  vitrine::emu::StateArchive reader = vitrine::emu::StateArchive::reader(state);
  other.sync_state(reader);
  CHECK(other.stack(0) == fpu.stack(0));
  CHECK(other.status_word() == fpu.status_word());
  CHECK(other.tag_word() == fpu.tag_word());
}

TEST_CASE("x87: reset registers and exception state", "[x86][x87]") {
  X87 fpu(X87Model::k80387);
  CHECK(fpu.control_word() == 0x037F);
  CHECK(fpu.status_word() == 0);
  CHECK(fpu.tag_word() == 0xFFFF);
  CHECK(fpu.clocks() == 0);
  CHECK(fpu.error() == false);
  for (int index = 0; index < 8; ++index) {
    CHECK(fpu.empty(index));
  }
}

TEST_CASE("x87: a savestate restores an operation in progress", "[x86][x87]") {
  X87 fpu(X87Model::k80387);
  X87::Buffer buffer{};
  fpu.execute(0xD9, 0xE8, buffer, {}, {}); // FLD1

  std::vector<std::byte> state;
  vitrine::emu::StateArchive writer = vitrine::emu::StateArchive::writer(state);
  fpu.sync_state(writer);
  X87 other(X87Model::k80387);
  vitrine::emu::StateArchive reader = vitrine::emu::StateArchive::reader(state);
  other.sync_state(reader);

  fpu.execute(0xD9, 0xE0, buffer, {}, {}); // FCHS
  other.execute(0xD9, 0xE0, buffer, {}, {});
  CHECK(other.stack(0) == fpu.stack(0));
  CHECK(other.status_word() == fpu.status_word());
  CHECK(other.tag_word() == fpu.tag_word());
  CHECK(other.stack(0).negative()); // minus one follows FCHS from the saved plus-one state
}
