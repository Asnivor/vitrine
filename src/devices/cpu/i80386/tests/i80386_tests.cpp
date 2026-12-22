// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The debug registers, and what the 80486 added, by Intel's manuals.

#include "devices/cpu/i80386/i80386.h"
#include "devices/cpu/x86/tests/protected_bench.h"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <type_traits>

namespace {

using vitrine::devices::X86Model;
using vitrine::x86_tests::ProtectedBench;

template <X86Model kModel>
using ModelTag = std::integral_constant<X86Model, kModel>;
using Bench386 = ProtectedBench<X86Model::k80386Dx>;
using Bench486 = ProtectedBench<X86Model::k80486>;

constexpr std::uint32_t kPageDirectory = 0x60000;
constexpr std::uint32_t kPageTable = 0x61000;
constexpr std::uint32_t kPaging = 0x80000001;
constexpr std::uint32_t kWriteProtect = 0x00010000;
constexpr std::uint32_t kAlignmentMask = 0x00040000;

// The first 2 MB mapped to themselves, for everybody; `read_only` is a page that isn't writable.
template <class Bench>
void set_up_pages(Bench& bench, std::uint32_t read_only) {
  bench.write32(kPageDirectory, kPageTable | 7);
  for (std::uint32_t page = 0; page < 512; ++page) {
    const std::uint32_t address = page << 12;
    bench.write32(kPageTable + page * 4, address | (address == read_only ? 5U : 7U));
  }
}

} // namespace

TEMPLATE_TEST_CASE("Debug registers", "[x86][i80386]", ModelTag<X86Model::k80386Sx>, ModelTag<X86Model::k80386Dx>,
                   ModelTag<X86Model::k80486>) {
  using Bench = ProtectedBench<TestType::value>;
  Bench bench;

  SECTION("a breakpoint on an instruction comes before it") {
    bench.cpu.set_debug_register(0, Bench::kCode0Base + 0x203);
    bench.cpu.set_debug_register(7, 0x402);
    bench.run0({0xB8, 0x34, 0x12, 0xB8, 0x78, 0x56, 0xF4}); // MOV AX,1234h; MOV AX,5678h
    CHECK(bench.vector() == 1);
    CHECK(bench.stacked(0) == 0x203);
    CHECK(bench.ax() == 0x1234);
    CHECK((bench.cpu.debug_register(6) & 0xE00F) == 0x0001);
  }
  SECTION("not enabled, it does nothing") {
    bench.cpu.set_debug_register(0, Bench::kCode0Base + 0x203);
    bench.run0({0xB8, 0x34, 0x12, 0xB8, 0x78, 0x56, 0xF4});
    CHECK(bench.vector() == -1);
    CHECK(bench.ax() == 0x5678);
  }
  SECTION("a breakpoint on written data comes after the instruction, and not for a read") {
    bench.cpu.set_debug_register(1, Bench::kDataBase + 0x10);
    bench.cpu.set_debug_register(7, 0x00D00408); // DR1, a write of any of four bytes
    bench.run0({0xA1, 0x10, 0x00, 0xA2, 0x14, 0x00, 0xA2, 0x13, 0x00, 0x90, 0xF4});
    CHECK(bench.vector() == 1);
    CHECK(bench.stacked(0) == 0x209);
    CHECK((bench.cpu.debug_register(6) & 0xE00F) == 0x0002);
  }
  SECTION("a breakpoint on data read or written") {
    bench.cpu.set_debug_register(3, Bench::kDataBase + 0x11);
    bench.cpu.set_debug_register(7, 0x30000480); // DR3, one byte
    bench.run0({0xA1, 0x12, 0x00, 0xA1, 0x10, 0x00, 0x90, 0xF4});
    CHECK(bench.vector() == 1);
    CHECK(bench.stacked(0) == 0x206);
    CHECK((bench.cpu.debug_register(6) & 0xE00F) == 0x0008);
  }
  SECTION("the trap flag's single step") {
    bench.run0({0xB8, 0x02, 0x01, 0x50, 0x9D, 0x90, 0x90, 0xF4}); // PUSH 0102h; POPF; NOP; NOP
    CHECK(bench.vector() == 1);
    CHECK(bench.stacked(0) == 0x206);
    CHECK((bench.cpu.debug_register(6) & 0xE00F) == 0x4000);
  }
  SECTION("guarded, they can't be touched, and the guard goes") {
    bench.cpu.set_debug_register(7, 0x2400);
    bench.run0({0x90, 0x0F, 0x21, 0xC0, 0xF4}); // MOV EAX,DR0
    CHECK(bench.vector() == 1);
    CHECK(bench.stacked(0) == 0x201);
    CHECK((bench.cpu.debug_register(6) & 0xE00F) == 0x2000);
    CHECK((bench.cpu.debug_register(7) & 0x2000) == 0);
  }
  SECTION("they are ring 0's") {
    bench.run3({0x0F, 0x21, 0xC0, 0xF4});
    CHECK(bench.vector() == 13);
  }
}

TEST_CASE("80486: BSWAP, XADD and CMPXCHG", "[x86][i80486]") {
  Bench486 bench;

  SECTION("BSWAP") {
    bench.cpu.regs[3] = 0x12345678;
    bench.run0({0x66, 0x0F, 0xCB, 0xF4}); // BSWAP EBX
    CHECK(bench.cpu.regs[3] == 0x78563412);
  }
  SECTION("XADD") {
    bench.write16(Bench486::kDataBase + 0x20, 0xFFFF);
    bench.cpu.regs[3] = 0x0002;
    bench.run0({0x0F, 0xC1, 0x1E, 0x20, 0x00, 0xF4}); // XADD [20h],BX
    CHECK(bench.read16(Bench486::kDataBase + 0x20) == 0x0001);
    CHECK((bench.cpu.regs[3] & 0xFFFF) == 0xFFFF);
    CHECK((bench.cpu.flags() & 0x8D5) == 0x011); // carry and auxiliary carry
  }
  SECTION("CMPXCHG, equal") {
    bench.write16(Bench486::kDataBase + 0x20, 0x1234);
    bench.cpu.regs[3] = 0xABCD;
    bench.run0({0xB8, 0x34, 0x12, 0xF0, 0x0F, 0xB1, 0x1E, 0x20, 0x00, 0xF4}); // LOCK CMPXCHG [20h],BX
    CHECK(bench.read16(Bench486::kDataBase + 0x20) == 0xABCD);
    CHECK(bench.ax() == 0x1234);
    CHECK((bench.cpu.flags() & 0x40) != 0);
  }
  SECTION("CMPXCHG, not equal") {
    bench.write16(Bench486::kDataBase + 0x20, 0x5678);
    bench.cpu.regs[3] = 0xABCD;
    bench.run0({0xB8, 0x34, 0x12, 0x0F, 0xB1, 0x1E, 0x20, 0x00, 0xF4});
    CHECK(bench.read16(Bench486::kDataBase + 0x20) == 0x5678);
    CHECK(bench.ax() == 0x5678);
    CHECK((bench.cpu.flags() & 0x40) == 0);
  }
  SECTION("CMPXCHG needs writable memory even when not equal") {
    bench.run0({0xB8, 0x48, 0x00, 0x8E, 0xD8, 0x0F, 0xB1, 0x1E, 0x20, 0x00, 0xF4});
    CHECK(bench.vector() == 13);
  }
  SECTION("CPUID") {
    bench.run0({0x66, 0x31, 0xC0, 0x0F, 0xA2, 0xF4}); // XOR EAX,EAX
    CHECK(bench.cpu.regs[0] == 1);
    CHECK(bench.cpu.regs[3] == 0x756E6547); // "Genu"
    CHECK(bench.cpu.regs[2] == 0x49656E69); // "ineI"
    CHECK(bench.cpu.regs[1] == 0x6C65746E); // "ntel"
  }
}

TEST_CASE("80386: the 80486's instructions are undefined", "[x86][i80386]") {
  Bench386 bench;
  SECTION("BSWAP") { bench.run0({0x66, 0x0F, 0xCB, 0xF4}); }
  SECTION("XADD") { bench.run0({0x0F, 0xC1, 0x1E, 0x20, 0x00, 0xF4}); }
  SECTION("CMPXCHG") { bench.run0({0x0F, 0xB1, 0x1E, 0x20, 0x00, 0xF4}); }
  SECTION("CPUID") { bench.run0({0x0F, 0xA2, 0xF4}); }
  SECTION("INVLPG") { bench.run0({0x0F, 0x01, 0x3E, 0x00, 0x00, 0xF4}); }
  SECTION("WBINVD") { bench.run0({0x0F, 0x09, 0xF4}); }
  CHECK(bench.vector() == 6);
  CHECK(bench.stacked(0) == 0x200);
}

TEST_CASE("80486: the WP bit keeps the system from read-only pages", "[x86][i80486]") {
  Bench486 bench;
  set_up_pages(bench, Bench486::kDataBase);
  SECTION("clear, as on an 80386") {
    bench.cpu.set_control(kPaging, kPageDirectory);
    bench.run0({0xC6, 0x06, 0x20, 0x00, 0x5A, 0xF4}); // MOV BYTE [20h],5Ah
    CHECK(bench.vector() == -1);
    CHECK(bench.read8(Bench486::kDataBase + 0x20) == 0x5A);
  }
  SECTION("set") {
    bench.cpu.set_control(kPaging | kWriteProtect, kPageDirectory);
    bench.run0({0xC6, 0x06, 0x20, 0x00, 0x5A, 0xF4});
    CHECK(bench.vector() == 14);
    CHECK(bench.stacked(0) == 3); // a write to a page that is present, by the system
    CHECK(bench.cpu.cr2() == Bench486::kDataBase + 0x20);
    CHECK(bench.read8(Bench486::kDataBase + 0x20) == 0);
  }
}

TEST_CASE("80486: INVLPG forgets one page", "[x86][i80486]") {
  Bench486 bench;
  set_up_pages(bench, 0);
  bench.write8(Bench486::kDataBase + 0x20, 0x11);
  bench.write8(0x90020, 0x22);
  // Segment ES reaches the page table: the page of DS moves to 90000h.
  bench.descriptor(Bench486::kExtra, kPageTable, 0x0FFF, 0x92);
  bench.cpu.set_control(kPaging, kPageDirectory);
  bench.run0({
      0xB8, 0x68, 0x00, 0x8E, 0xC0,       // MOV ES,68h
      0x8A, 0x0E, 0x20, 0x00,             // MOV CL,[20h]
      0x26, 0xC6, 0x06, 0xC2, 0x00, 0x09, // MOV BYTE ES:[C2h],9
      0x8A, 0x2E, 0x20, 0x00,             // MOV CH,[20h]: still the old page
      0x0F, 0x01, 0x3E, 0x20, 0x00,       // INVLPG [20h]
      0x8A, 0x16, 0x20, 0x00,             // MOV DL,[20h]
      0xF4,
  });
  CHECK(bench.vector() == -1);
  CHECK((bench.cpu.regs[1] & 0xFFFF) == 0x1111);
  CHECK((bench.cpu.regs[2] & 0xFF) == 0x22);
}

TEST_CASE("80486: the alignment check is ring 3's, with AM and AC set", "[x86][i80486]") {
  Bench486 bench;
  // PUSH 40002h; POPFD; MOV AX,[1]
  const auto misaligned = [&bench] {
    bench.run3({0x66, 0x68, 0x02, 0x00, 0x04, 0x00, 0x66, 0x9D, 0xA1, 0x01, 0x00, 0xF4});
  };
  SECTION("AM clear") {
    misaligned();
    CHECK(bench.vector() == 13); // the HLT, which is ring 0's
  }
  SECTION("AM set") {
    bench.cpu.set_control(1 | kAlignmentMask, 0);
    misaligned();
    CHECK(bench.vector() == 17);
    CHECK(bench.stacked(0) == 0);
    CHECK(bench.stacked(1) == 0x208);
  }
  SECTION("aligned") {
    bench.cpu.set_control(1 | kAlignmentMask, 0);
    bench.run3({0x66, 0x68, 0x02, 0x00, 0x04, 0x00, 0x66, 0x9D, 0xA1, 0x02, 0x00, 0xF4});
    CHECK(bench.vector() == 13);
  }
  SECTION("ring 0 isn't checked") {
    bench.cpu.set_control(1 | kAlignmentMask, 0);
    bench.run0({0x66, 0x68, 0x02, 0x00, 0x04, 0x00, 0x66, 0x9D, 0xA1, 0x01, 0x00, 0xF4});
    CHECK(bench.vector() == -1);
  }
}
