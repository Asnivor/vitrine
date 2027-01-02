// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/vr4300/vr4300.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <bit>
#include <initializer_list>
#include <memory>
#include <random>
#include <span>
#include <vector>

using namespace vitrine;

namespace {

// A megabyte of memory at zero, and one register of 32 bits at 04000000h.
struct Board {
  std::vector<std::uint32_t> memory = std::vector<std::uint32_t>(0x40000);
  std::uint32_t reg = 0;
  int lines_read = 0;
  int lines_written = 0;
  devices::Vr4300<Board> cpu{*this};

  Board() {
    cpu.set_system(12, 0x34000000); // all floating point registers, coprocessors 0 and 1, the vectors in memory
    cpu.set_pc(kCode);
  }

  bool read_line(std::uint32_t address, std::span<std::uint32_t> words) {
    ++lines_read;
    if (address >= 0x100000) {
      return false;
    }
    for (std::size_t i = 0; i < words.size(); ++i) {
      words[i] = memory[address / 4 + i];
    }
    return true;
  }
  bool peek_line(std::uint32_t /*address*/, std::span<std::uint32_t> /*words*/) { return false; }
  void write_line(std::uint32_t address, std::span<const std::uint32_t> words) {
    ++lines_written;
    for (std::size_t i = 0; i < words.size(); ++i) {
      memory[(address / 4 + i) & 0x3FFFF] = words[i];
    }
  }
  std::uint64_t read(std::uint32_t address, int size) {
    if (address >= 0x100000) {
      return reg;
    }
    if (size == 8) {
      return std::uint64_t{memory[address / 4]} << 32 | memory[address / 4 + 1];
    }
    const std::uint32_t shift = (4 - (address & 3) - static_cast<std::uint32_t>(size)) * 8;
    return memory[address / 4] >> shift & (size == 4 ? ~0u : (1u << (size * 8)) - 1);
  }
  void write(std::uint32_t address, int size, std::uint64_t value) {
    if (address >= 0x100000) {
      reg = static_cast<std::uint32_t>(value);
    } else if (size == 8) {
      memory[address / 4] = static_cast<std::uint32_t>(value >> 32);
      memory[address / 4 + 1] = static_cast<std::uint32_t>(value);
    } else {
      const std::uint32_t shift = (4 - (address & 3) - static_cast<std::uint32_t>(size)) * 8;
      const std::uint32_t mask = (size == 4 ? ~0u : (1u << (size * 8)) - 1) << shift;
      std::uint32_t& word = memory[address / 4];
      word = (word & ~mask) | (static_cast<std::uint32_t>(value) << shift & mask);
    }
  }

  // Does these instructions, one after another, from a fresh place each time so that no old code is in the cache.
  void go(std::initializer_list<std::uint32_t> words) {
    std::uint32_t at = place_;
    for (const std::uint32_t word : words) {
      memory[at / 4] = word;
      at += 4;
    }
    cpu.set_pc(0xFFFFFFFFA0000000u + place_);
    place_ = (at + 0x20) & ~0x1Fu;
    for (std::size_t i = 0; i < words.size(); ++i) {
      cpu.run(cpu.clocks() + 1);
    }
  }
  [[nodiscard]] unsigned cause() const { return static_cast<unsigned>(cpu.system(13) >> 2 & 31); }

  static constexpr std::uint64_t kCode = 0xFFFFFFFFA0001000u;

private:
  std::uint32_t place_ = 0x1000;
};

constexpr std::uint32_t i_form(unsigned op, unsigned s, unsigned t, unsigned imm) {
  return op << 26 | s << 21 | t << 16 | (imm & 0xFFFF);
}
constexpr std::uint32_t r_form(unsigned function, unsigned d, unsigned s, unsigned t, unsigned by = 0) {
  return s << 21 | t << 16 | d << 11 | by << 6 | function;
}
constexpr std::uint32_t f_form(unsigned format, unsigned function, unsigned d, unsigned s, unsigned t = 0) {
  return 0x11u << 26 | format << 21 | t << 16 | s << 11 | d << 6 | function;
}
constexpr std::uint32_t kNop = 0;
constexpr std::uint64_t kRam = 0xFFFFFFFF80000000u;
constexpr std::uint64_t kPast = 0xFFFFFFFFA0000000u; // the same memory past the caches

} // namespace

TEST_CASE("VR4300: cold Cause bits survive MTC0 until an exception", "[vr4300]") {
  for (bool compile : {false, true}) {
    Board board;
    auto& cpu = board.cpu;
    cpu.use_recompiler(compile);
    cpu.stall(123);
    cpu.power_on();
    CHECK(cpu.clocks() == 0);
    CHECK(cpu.system(8) == UINT64_MAX);
    CHECK(cpu.system(14) == UINT64_MAX);
    CHECK(cpu.system(30) == UINT64_MAX);
    CHECK(cpu.system(17) == 0xffffffff);
    cpu.set_system(12, 0x34000000);
    cpu.set_gpr(1, 0x300);
    board.go({0x40026800, 0x40816800, 0x40036800}); // read Cause, set both software interrupts, read again
    CHECK(cpu.gpr(2) == 0xffffffffb000007cull);
    CHECK(cpu.gpr(3) == 0xffffffffb000037cull);
    board.go({0x0000000c}); // syscall
    CHECK(cpu.system(13) == 0x320);
  }
}

TEST_CASE("VR4300: cold page zero takes refill until an invalid entry is installed", "[vr4300]") {
  for (bool compile : {false, true}) {
    for (bool store : {false, true}) {
      Board board;
      auto& cpu = board.cpu;
      cpu.use_recompiler(compile);
      cpu.power_on();
      cpu.set_system(12, 0x34000000);
      const auto access = i_form(store ? 0x2b : 0x23, 0, 2, 16);
      board.go({access});
      CAPTURE(compile, store);
      CHECK(cpu.pc() == kRam);
      CHECK(cpu.system(8) == 16);
      CHECK(board.cause() == (store ? 3u : 2u));
      cpu.set_system(12, 0x34000000);
      board.go({0x42000002, access}); // TLBWI with both EntryLo fields invalid
      CHECK(cpu.pc() == kRam + 0x180);
    }
  }
}

TEST_CASE("VR4300: words are extended to 64 bits", "[vr4300]") {
  Board board;
  auto& cpu = board.cpu;
  cpu.set_gpr(1, 0x7FFFFFFF);
  cpu.set_gpr(2, 0x123456780000000Fu);
  board.go({i_form(0x09, 1, 3, 1), r_form(0x03, 4, 0, 2, 4), r_form(0x00, 5, 0, 2, 28), i_form(0x0F, 0, 6, 0x8000)});
  CHECK(cpu.gpr(3) == 0xFFFFFFFF80000000u);
  CHECK(cpu.gpr(4) == 0xFFFFFFFF80000000u); // SRA takes the upper half's bits in
  CHECK(cpu.gpr(5) == 0xFFFFFFFFF0000000u);
  CHECK(cpu.gpr(6) == 0xFFFFFFFF80000000u);
}

TEST_CASE("VR4300: multiplication and division", "[vr4300]") {
  Board board;
  auto& cpu = board.cpu;
  cpu.set_gpr(1, static_cast<std::uint64_t>(-7));
  cpu.set_gpr(2, 2);
  board.go({r_form(0x1A, 0, 1, 2)}); // DIV
  CHECK(cpu.lo() == static_cast<std::uint64_t>(-3));
  CHECK(cpu.hi() == static_cast<std::uint64_t>(-1));
  board.go({r_form(0x1E, 0, 1, 0)}); // DDIV by zero
  CHECK(cpu.lo() == 1);
  CHECK(cpu.hi() == static_cast<std::uint64_t>(-7));
  board.go({r_form(0x1C, 0, 1, 2)}); // DMULT
  CHECK(cpu.lo() == static_cast<std::uint64_t>(-14));
  CHECK(cpu.hi() == ~std::uint64_t{0});
  board.go({r_form(0x1D, 0, 1, 2)}); // DMULTU
  CHECK(cpu.hi() == 1);
  cpu.set_gpr(1, 0x8000000000000000u);
  cpu.set_gpr(2, ~std::uint64_t{0});
  board.go({r_form(0x1E, 0, 1, 2)});
  CHECK(cpu.lo() == 0x8000000000000000u);
  CHECK(cpu.hi() == 0);
  const std::uint64_t before = cpu.clocks();
  board.go({r_form(0x1F, 0, 1, 2)});
  CHECK(cpu.clocks() - before == 69);
}

TEST_CASE("VR4300: branches and their delay slots", "[vr4300]") {
  Board board;
  auto& cpu = board.cpu;
  cpu.set_gpr(1, 1);
  // BEQ taken over one instruction, whose slot is done; then BNEL that isn't taken, whose slot isn't.
  board.go({i_form(0x04, 0, 0, 2), i_form(0x09, 2, 2, 1), i_form(0x09, 3, 3, 1), i_form(0x15, 0, 0, 1),
            i_form(0x09, 4, 4, 1)});
  CHECK(cpu.gpr(2) == 1);
  CHECK(cpu.gpr(3) == 0);
  CHECK(cpu.gpr(4) == 0);
  board.go({i_form(0x01, 0, 0x11, 4), kNop}); // BGEZAL
  CHECK(cpu.gpr(31) == cpu.pc() - 12);
}

TEST_CASE("VR4300: exceptions", "[vr4300]") {
  Board board;
  auto& cpu = board.cpu;
  cpu.set_gpr(1, 0x7FFFFFFF);
  board.go({i_form(0x08, 1, 2, 1)}); // ADDI that overflows
  CHECK(board.cause() == 12);
  CHECK(cpu.pc() == kRam + 0x180);
  CHECK(cpu.gpr(2) == 0);
  CHECK((cpu.system(12) & 2) != 0);

  SECTION("in a delay slot the branch is what is gone back to") {
    cpu.set_system(12, 0x34000000);
    board.go({i_form(0x04, 0, 0, 4), 0x0000000C});
    CHECK(board.cause() == 8);
    CHECK((cpu.system(13) & 0x80000000u) != 0);
    CHECK((cpu.system(14) & 0x1F) == 0);
  }
  SECTION("ERET goes back") {
    cpu.set_system(14, kPast + 0x2000);
    board.go({0x42000018});
    CHECK(cpu.pc() == kPast + 0x2000);
    CHECK((cpu.system(12) & 2) == 0);
  }
  SECTION("an address that isn't aligned") {
    cpu.set_system(12, 0x34000000);
    cpu.set_gpr(3, kRam + 0x102);
    board.go({i_form(0x23, 3, 4, 0)});
    CHECK(board.cause() == 4);
    CHECK(cpu.system(8) == kRam + 0x102);
  }
  SECTION("a coprocessor that is off") {
    cpu.set_system(12, 0x10000000);
    board.go({f_form(0x10, 0, 0, 0)});
    CHECK(board.cause() == 11);
    CHECK((cpu.system(13) >> 28 & 3) == 1);
  }
}

TEST_CASE("VR4300: the timer and its interrupt", "[vr4300]") {
  Board board;
  auto& cpu = board.cpu;
  cpu.set_system(9, 0);
  cpu.set_system(11, 50); // the count goes up once in two clocks
  cpu.set_system(12, 0x34008001);
  cpu.set_pc(kPast + 0x4000); // nothing but NOPs
  const std::uint64_t start = cpu.clocks();
  cpu.run(start + 99);
  CHECK((cpu.system(13) & 0x8000) == 0);
  CHECK(cpu.system(9) == 49);
  cpu.run(start + 101);
  CHECK(cpu.pc() == kRam + 0x180);
  CHECK(board.cause() == 0);
  cpu.set_system(11, 80);
  CHECK((cpu.system(13) & 0x8000) == 0);

  cpu.set_system(12, 0x34000401);
  cpu.set_pc(kPast + 0x4000);
  cpu.set_interrupt(0, true);
  cpu.run(cpu.clocks() + 1);
  CHECK(cpu.pc() == kRam + 0x180);
}

TEST_CASE("VR4300: parts of words", "[vr4300]") {
  Board board;
  auto& cpu = board.cpu;
  for (const std::uint64_t base : {kRam, kPast}) {
    INFO("base " << base);
    board.memory[0x8000 / 4] = 0x00112233;
    board.memory[0x8004 / 4] = 0x44556677;
    board.memory[0x8008 / 4] = 0x8899AABB;
    cpu.set_gpr(1, base + 0x8000);
    cpu.set_gpr(2, 0);
    cpu.set_gpr(3, 0);
    board.go({i_form(0x22, 1, 2, 1), i_form(0x26, 1, 2, 4)}); // LWL and LWR
    CHECK(cpu.gpr(2) == 0x11223344);
    board.go({i_form(0x1A, 1, 3, 1), i_form(0x1B, 1, 3, 8)}); // LDL and LDR
    CHECK(cpu.gpr(3) == 0x1122334455667788);
    board.go({i_form(0x20, 1, 4, 8), i_form(0x25, 1, 5, 10), i_form(0x27, 1, 6, 8), i_form(0x37, 1, 7, 0)});
    CHECK(cpu.gpr(4) == 0xFFFFFFFFFFFFFF88u);
    CHECK(cpu.gpr(5) == 0xAABB);
    CHECK(cpu.gpr(6) == 0x8899AABB);
    CHECK(cpu.gpr(7) == 0x0011223344556677);
    cpu.set_gpr(8, 0xA0A1A2A3A4A5A6A7u);
    board.go({i_form(0x2A, 1, 8, 1), i_form(0x2E, 1, 8, 4), i_form(0x37, 1, 7, 0)}); // SWL and SWR
    CHECK(cpu.gpr(7) == 0x00A4A5A6A7556677u);
    board.go({i_form(0x2C, 1, 8, 3), i_form(0x2D, 1, 8, 10), i_form(0x37, 1, 7, 0), i_form(0x27, 1, 6, 8)});
    CHECK(cpu.gpr(7) == 0x00A4A5A0A1A2A3A4u);
    CHECK(cpu.gpr(6) == 0xA5A6A7BB);
    board.go({i_form(0x28, 1, 8, 1), i_form(0x29, 1, 8, 6), i_form(0x37, 1, 7, 0), i_form(0x2F, 1, 0x15, 0)});
    CHECK(cpu.gpr(7) == 0x00A7A5A0A1A2A6A7u);
  }
}

TEST_CASE("VR4300: the data cache", "[vr4300]") {
  Board board;
  auto& cpu = board.cpu;
  board.memory[0x9000 / 4] = 1;
  cpu.set_gpr(1, kRam + 0x9000);
  cpu.set_gpr(2, 2);
  board.go({i_form(0x23, 1, 3, 0), i_form(0x2B, 1, 2, 0)});
  CHECK(board.lines_read == 1);
  CHECK(board.memory[0x9000 / 4] == 1); // not written yet
  cpu.set_gpr(4, kRam + 0xB000);        // the same line of the cache
  board.go({i_form(0x23, 4, 3, 0)});
  CHECK(board.memory[0x9000 / 4] == 2);
  CHECK(board.lines_written == 1);
  const std::uint64_t before = cpu.clocks();
  board.go({i_form(0x23, 4, 3, 0)});
  CHECK(cpu.clocks() - before == 2);
  board.go({i_form(0x2B, 4, 2, 0), i_form(0x2F, 4, 0x11, 0), i_form(0x23, 4, 3, 0)}); // thrown away
  CHECK(cpu.gpr(3) == 0);
}

TEST_CASE("VR4300: addresses through the translation table", "[vr4300]") {
  Board board;
  auto& cpu = board.cpu;
  board.memory[0x5010 / 4] = 0xCAFE;
  cpu.set_system(0, 3);
  cpu.set_system(5, 0);
  cpu.set_system(10, 0x00400007);          // ASID 7
  cpu.set_system(2, 4u << 6 | 3 << 3 | 6); // 4000h, may be written
  cpu.set_system(3, 5u << 6 | 3 << 3 | 2); // 5000h, may not
  board.go({0x42000002});
  cpu.set_gpr(1, 0x00401010);
  board.go({i_form(0x23, 1, 2, 0)});
  CHECK(cpu.gpr(2) == 0xCAFE);
  board.go({0x42000008}); // TLBP
  CHECK(cpu.system(0) == 3);

  SECTION("a page that may not be written") {
    board.go({i_form(0x2B, 1, 2, 0)});
    CHECK(board.cause() == 1);
    CHECK(cpu.pc() == kRam + 0x180);
    CHECK(cpu.system(8) == 0x00401010);
  }
  SECTION("another program's page") {
    cpu.set_system(10, 0x00400008);
    board.go({i_form(0x23, 1, 2, 0)});
    CHECK(board.cause() == 2);
    CHECK(cpu.pc() == kRam);
    CHECK(cpu.system(10) == 0x00400008);
    CHECK(cpu.system(4) == (0x00401010u >> 13 << 4));
  }
}

TEST_CASE("VR4300: floating point", "[vr4300]") {
  using namespace devices::vr4300;
  Board board;
  auto& cpu = board.cpu;
  const auto single = [](float value) { return std::uint64_t{std::bit_cast<std::uint32_t>(value)}; };
  cpu.set_fpr(2, single(1.5f));
  cpu.set_fpr(4, single(2.25f));
  board.go({f_form(0x10, 0, 6, 2, 4), f_form(0x10, 2, 8, 2, 4), f_form(0x10, 0x3C, 0, 2, 4)});
  CHECK(cpu.fpr(6) == single(3.75f));
  CHECK(cpu.fpr(8) == single(3.375f));
  CHECK((cpu.float_control() & kCondition) != 0);
  CHECK((cpu.float_control() & ~kCondition) == 0);

  cpu.set_fpr(4, single(3.0f));
  board.go({f_form(0x10, 3, 6, 2, 4), f_form(0x10, 0x0C, 8, 2)}); // 1.5 / 3, and ROUND.W
  CHECK(cpu.fpr(6) == single(0.5f));
  CHECK(cpu.fpr(8) == 2);
  CHECK((cpu.float_control() >> kCauseShift & 0x3F) == kInexact);

  SECTION("NaNs the way MIPS has them") {
    cpu.set_fpr(2, 0x7FC00000); // signals here
    board.go({f_form(0x10, 0, 6, 2, 4)});
    CHECK(cpu.fpr(6) == 0x7FBFFFFF);
    CHECK((cpu.float_control() >> kCauseShift & 0x3F) == kInvalid);
    cpu.set_fpr(2, 0x7FBFFFFF); // a quiet one is left to software
    board.go({f_form(0x10, 0, 6, 2, 4)});
    CHECK(board.cause() == 15);
    CHECK((cpu.float_control() >> kCauseShift & 0x3F) == kUnimplemented);
  }
  SECTION("half of the registers") {
    cpu.set_system(12, 0x30000000);
    cpu.set_gpr(1, 0x11111111);
    cpu.set_gpr(2, 0x22222222);
    board.go({0x44811000, 0x44821800, 0x44031800}); // MTC1 r1 to f2, r2 to f3; MFC1 r3 from f3
    CHECK(cpu.fpr(2) == 0x2222222211111111);
    CHECK(cpu.gpr(3) == 0x22222222);
  }
}

TEST_CASE("VR4300: results too small for a float", "[vr4300]") {
  using namespace devices::vr4300;
  const auto divide = [](std::uint32_t a, std::uint32_t b, std::uint32_t control) {
    return arithmetic<std::uint32_t>(Arithmetic::kDivide, a, b, control);
  };
  // The smallest normal number by two.
  CHECK(divide(0x00800000, 0x40000000, 0).raised == kUnimplemented);
  const FloatResult nearest = divide(0x00800000, 0x40000000, kFlush);
  CHECK(nearest.raised == (kInexact | kUnderflow));
  CHECK(nearest.bits == 0);
  CHECK(divide(0x00800000, 0x40000000, kFlush | 2).bits == 0x00800000);
  CHECK(divide(0x80800000, 0x40000000, kFlush | 2).bits == 0x80000000);
  // Just below it, so that it is rounded up to it: tiny only if it still is when rounded without a limit.
  const FloatResult below = arithmetic<std::uint32_t>(Arithmetic::kMultiply, 0x00FFFFFF, 0x3F000000, kFlush);
  CHECK(below.bits == 0x00800000);
  CHECK(below.raised == (kInexact | kUnderflow));
}

TEST_CASE("VR4300: its state", "[vr4300]") {
  Board board;
  auto& cpu = board.cpu;
  cpu.set_gpr(1, kRam + 0x9000);
  cpu.set_gpr(2, 77);
  board.go({i_form(0x2B, 1, 2, 0), i_form(0x04, 0, 0, 4)}); // a line that is only in the cache; between branch and slot
  std::vector<std::byte> state;
  {
    auto writer = emu::StateArchive::writer(state);
    cpu.sync_state(writer);
  }
  auto other = std::make_unique<Board>();
  other->memory = board.memory;
  auto reader = emu::StateArchive::reader(state);
  other->cpu.sync_state(reader);
  for (Board* each : {&board, other.get()}) {
    each->cpu.run(each->cpu.clocks() + 1);
    each->cpu.set_pc(kPast + 0x7000);
    each->memory[0x7000 / 4] = i_form(0x23, 1, 3, 0);
    each->cpu.run(each->cpu.clocks() + 1);
  }
  CHECK(other->cpu.gpr(3) == 77);
  CHECK(other->cpu.clocks() == board.cpu.clocks());
}

namespace {

template <class Bits>
void check_quick(std::uint64_t seed) {
  using vitrine::devices::vr4300::Arithmetic;
  std::mt19937_64 random(seed);
  constexpr int kDigits = sizeof(Bits) == 4 ? 23 : 52;
  constexpr int kExponents = sizeof(Bits) == 4 ? 8 : 11;
  // Any number, numbers with few digits (so that results are exact now and then), and numbers close to one.
  const auto number = [&]() -> Bits {
    Bits bits = static_cast<Bits>(random());
    const std::uint64_t kind = random() % 8;
    if (kind >= 2) {
      const Bits exponent = static_cast<Bits>((Bits{1} << (kExponents - 1)) - 16 + random() % 32);
      bits = static_cast<Bits>((bits & ((Bits{1} << kDigits) - 1)) | exponent << kDigits |
                               (random() & 1) << (sizeof(Bits) * 8 - 1));
    }
    if (kind >= 5) {
      bits &= ~((Bits{1} << (kDigits - static_cast<int>(random() % 12))) - 1);
    }
    return kind == 7 && random() % 4 == 0 ? static_cast<Bits>(bits & Bits{1} << (sizeof(Bits) * 8 - 1)) : bits;
  };
  int exact = 0;
  for (int count = 0; count < 400'000; ++count) {
    const Bits a = number();
    const Bits b = number();
    const auto operation = static_cast<Arithmetic>(count % 5);
    const auto quick = vitrine::devices::vr4300::arithmetic<Bits>(operation, a, b, 0x1000000);
    const auto host = vitrine::devices::vr4300::arithmetic<Bits>(operation, a, b, 0x1000000, true);
    exact += quick.raised == 0 ? 1 : 0;
    if (quick.bits != host.bits || quick.raised != host.raised) {
      INFO(count % 5 << " of " << std::hex << a << " and " << b);
      REQUIRE(quick.bits == host.bits);
      REQUIRE(quick.raised == host.raised);
    }
  }
  CHECK(exact > 20'000);
}

} // namespace

TEST_CASE("VR4300: results without the host's flags are the same as with them", "[vr4300]") {
  check_quick<std::uint32_t>(1);
  check_quick<std::uint64_t>(2);
}
