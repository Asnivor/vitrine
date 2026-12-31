// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/sh2/sh7604.h"
#include "devices/cpu/sh2/sh7604_recompiler.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <random>
#include <span>
#include <utility>
#include <vector>

using namespace vitrine;

namespace {

constexpr std::uint32_t kSize = 0x10000;
constexpr std::uint32_t kRegister = 0x10000000; // a write there disturbs the processor

// 64K, again and again, on a bus with one access at a time.
struct Board {
  using Cpu = devices::Sh7604<Board>;

  explicit Board(const std::vector<std::uint8_t>& program) : memory(program) { cpu.power_on(0); }

  [[nodiscard]] std::uint32_t get(std::uint32_t address) const {
    std::uint32_t value = 0;
    for (std::uint32_t index = 0; index < 4; ++index) {
      value = value << 8 | memory[(address + index) % kSize];
    }
    return value;
  }
  void note(std::uint32_t address, std::int64_t time) {
    seen = (seen ^ address ^ static_cast<std::uint64_t>(time) << 32) * 0x9E3779B97F4A7C15U;
    seen ^= seen >> 29;
  }
  std::uint32_t sh2_read(Cpu& /*from*/, std::uint32_t address, int bytes, std::int64_t& time) {
    note(address, time);
    time = free = std::max(time, free) + 5;
    return address >= kRegister ? static_cast<std::uint32_t>(seen) >> ((4 - bytes) * 8)
                                : get(address) >> ((4 - bytes) * 8);
  }
  void sh2_read_line(Cpu& /*from*/, std::uint32_t address, std::span<std::uint32_t, 4> line, std::int64_t& time) {
    note(address, time);
    time = free = std::max(time, free) + 9;
    for (std::uint32_t& word : line) {
      word = get(address);
      address += 4;
    }
  }
  void sh2_write(Cpu& /*from*/, std::uint32_t address, std::uint32_t value, int bytes, std::int64_t& time) {
    note(address + value, time);
    time = free = std::max(time, free) + 4;
    if (address >= kRegister) {
      limit = std::min(limit, time + (value & 63));
      if ((value & 7) == 0) {
        cpu.set_interrupt(static_cast<int>(value >> 6 & 15));
      }
      if ((value >> 3 & 31) == 1 && !std::exchange(in_nmi, true)) { // its stack may be here
        cpu.raise_nmi();
        in_nmi = false;
      }
      return;
    }
    for (int index = bytes; index-- > 0; ++address) {
      memory[address % kSize] = static_cast<std::uint8_t>(value >> (index * 8));
    }
  }
  static std::uint8_t sh2_vector(Cpu& /*from*/, int /*level*/) { return 0; }
  static void sh2_transferred(Cpu& /*from*/, int /*channel*/) {}
  static void sh2_sent(Cpu& /*from*/, std::uint8_t /*value*/) {}
  [[nodiscard]] std::int64_t sh2_limit(Cpu& /*from*/) const { return limit; }

  void run(std::int64_t to) {
    limit = to;
    while (cpu.time() < limit) {
      if (cpu.waits() && cpu.wait_until(limit)) {
        break;
      }
      if (recompiler != nullptr) {
        recompiler->run();
      } else {
        cpu.step();
      }
    }
  }
  std::vector<std::byte> state() {
    std::vector<std::byte> bytes;
    auto writer = emu::StateArchive::writer(bytes);
    cpu.sync_state(writer);
    return bytes;
  }

  std::vector<std::uint8_t> memory;
  std::uint64_t seen = 0;
  std::int64_t free = 0, limit = 0;
  bool in_nmi = false;
  Cpu cpu{*this, false};
  std::unique_ptr<devices::Sh7604Recompiler<Board>> recompiler;
};

// Made-up programs that come to no end: routines of all kinds of instructions, with loops and jumps, that call each
// other, and one round them that waits for interrupts. R0 to R6 are for the instructions, R7 counts a loop's rounds, R8
// to R11 hold addresses.
class Programs {
public:
  // `resident`: half of the cache is memory, and one routine runs there.
  Programs(std::uint32_t seed, bool resident) : random_(seed), resident_(resident) {}

  std::vector<std::uint8_t> make() {
    constexpr std::uint32_t kRoutines = 24, kFirst = 0x1000, kHandler = 0x400, kMain = 0x600;
    for (std::uint8_t& value : memory_) {
      value = static_cast<std::uint8_t>(random_());
    }
    long_word(0, kMain);
    long_word(4, 0xFF00);
    for (std::uint32_t vector = 2; vector < 256; ++vector) {
      long_word(vector * 4, kHandler);
    }
    at_ = kHandler;
    for (const std::uint32_t op : {0x2F16U, 0x2F26U}) { // the routine of every exception counts them in memory
      put(op);
    }
    literal(1, kFlag);
    for (const std::uint32_t op : {0x6212U, 0x7201U, 0x2122U, 0x62F6U, 0x61F6U, 0x002BU, 0x0009U}) {
      put(op);
    }
    pool();
    at_ = kFirst;
    std::array<std::uint32_t, kRoutines> starts{};
    for (std::uint32_t routine = 0; routine < kRoutines; ++routine) {
      starts[routine] = at_;
      calls_ = std::span(starts).first(routine);
      make_routine();
    }
    if (resident_) {
      at_ = kResident;
      calls_ = {};
      make_routine();
      REQUIRE(at_ <= kResident + kResidentBytes);
    }
    at_ = kMain;
    write_to(0xFFFFFE92, control(), 1); // the cache on
    write_to(0xFFFFFE10, 0x02, 1); // the free timer's interrupt when it begins again, and its level and vector
    write_to(0xFFFFFE60, 0x0700, 2);
    write_to(0xFFFFFE68, 0x4000, 2);
    pool();
    put(0xE000);
    put(0x400E); // LDC: interrupts on
    const std::uint32_t loop = at_;
    if (resident_) { // the routine may have changed itself
      literal(1, kResident);
      literal(2, kCacheMemory);
      literal(3, kResidentBytes / 4);
      for (const std::uint32_t op : {0x6416U, 0x2242U, 0x7204U, 0x4310U, 0x8BFAU}) {
        put(op);
      }
      pool();
    }
    for (std::uint32_t call = 0; call < 12; ++call) {
      literal(1, resident_ && number(3) == 0
                     ? kCacheMemory
                     : starts[number(kRoutines)] | (number(8) == 0 ? 0x20000000U : 0U)); // now and then past the cache
      put(0x410B);
      put(0x7200 | number(256));
      if (call % 4 == 3) { // waits for the next exception
        literal(1, kFlag);
        put(0x6212);
        put(0x6312);
        put(0x3320);
        put(0x89FC);
      }
      pool();
    }
    literal(1, loop);
    put(0x412B);
    put(0x0009);
    pool();
    return memory_;
  }

private:
  static constexpr std::uint32_t kFlag = 0xE000, kData = 0x8000;
  static constexpr std::uint32_t kResident = 0xC000, kResidentBytes = 0x800, kCacheMemory = 0xC0000000;
  [[nodiscard]] std::uint32_t control() const { return resident_ ? 0x09 : 0x01; }

  std::uint32_t number(std::uint32_t below) { return static_cast<std::uint32_t>(random_()) % below; }
  void put(std::uint32_t op) {
    memory_[at_] = static_cast<std::uint8_t>(op >> 8);
    memory_[at_ + 1] = static_cast<std::uint8_t>(op);
    at_ += 2;
  }
  void long_word(std::uint32_t address, std::uint32_t value) {
    for (std::uint32_t index = 0; index < 4; ++index) {
      memory_[address + index] = static_cast<std::uint8_t>(value >> ((3 - index) * 8));
    }
  }
  void literal(std::uint32_t reg, std::uint32_t value) {
    literals_.emplace_back(at_, value);
    put(0xD000 | reg << 8);
  }
  // Jumps over the literals.
  void pool() {
    const std::uint32_t jump = at_;
    put(0);
    put(0x0009);
    at_ = (at_ + 3) & ~3U;
    for (const auto& [where, value] : literals_) {
      memory_[where + 1] = static_cast<std::uint8_t>((at_ - ((where + 4) & ~3U)) / 4);
      long_word(at_, value);
      at_ += 4;
    }
    literals_.clear();
    const std::uint32_t end = std::exchange(at_, jump);
    put(0xA000 | (end - jump - 4) / 2);
    at_ = end;
  }
  void write_to(std::uint32_t address, std::uint32_t value, std::uint32_t bytes) {
    literal(1, address);
    literal(2, value);
    put(0x2120 | bytes / 2);
  }
  void pointers() {
    literal(1, kData | (number(0x4000) & ~3U));
    put(0x411E);
    for (std::uint32_t reg = 8; reg < 12; ++reg) {
      const std::uint32_t kind = number(16);
      // Half of them where the cache keeps the program's next lines too
      const std::uint32_t place = number(2) == 0 ? number(0x4000) : number(16) << 10 | ((at_ + number(64)) & 0x3FF);
      literal(reg, (kind == 0  ? kCacheMemory | (resident_ ? kResidentBytes : 0)
                    : kind < 4 ? 0x20000000U
                               : 0U) |
                       kData | (place & ~3U));
    }
  }

  std::uint32_t plain() {
    const std::uint32_t n = number(7) << 8, m = number(12) << 4;
    const std::uint32_t from = (8 + number(4)) << 4, to = (8 + number(4)) << 8, size = number(3), low = number(256);
    static constexpr std::array<std::uint16_t, 19> kPairs = {0x2008, 0x2009, 0x200A, 0x200B, 0x200C, 0x200D, 0x3000,
                                                             0x3002, 0x3003, 0x3006, 0x3007, 0x3008, 0x300C, 0x300A,
                                                             0x300E, 0x300B, 0x300F, 0x2007, 0x3004};
    static constexpr std::array<std::uint16_t, 20> kSingles = {0x4000, 0x4001, 0x4004, 0x4005, 0x4008, 0x4009, 0x4010,
                                                               0x4011, 0x4015, 0x4018, 0x4019, 0x4020, 0x4021, 0x4024,
                                                               0x4025, 0x4028, 0x4029, 0x0029, 0x0012, 0x0022};
    static constexpr std::array<std::uint16_t, 5> kNone = {0x0008, 0x0018, 0x0009, 0x0019, 0x0028};
    static constexpr std::array<std::uint16_t, 5> kProducts = {0x0007, 0x200E, 0x200F, 0x3005, 0x300D};
    static constexpr std::array<std::uint16_t, 4> kSums = {0x000A, 0x001A, 0x400A, 0x401A};
    switch (number(25)) {
    case 0:
    case 1:
    case 2:
    case 3:
      return kPairs[number(kPairs.size())] | n | m;
    case 4:
    case 5:
      return kSingles[number(kSingles.size())] | n;
    case 6:
      return kNone[number(kNone.size())];
    case 7:
      return kProducts[number(kProducts.size())] | n | m;
    case 8:
      return kSums[number(kSums.size())] | n;
    case 9:
      return 0x7000 | n | low;
    case 10:
      return 0xE000 | n | low;
    case 11:
    case 12:
      return 0x6000 | n | from | size;
    case 13:
      return 0x6004 | n | from | size;
    case 14:
      return 0x5000 | n | from | number(16);
    case 15:
      return 0x6000 | n | m | std::array<std::uint32_t, 10>{3, 7, 8, 9, 10, 11, 12, 13, 14, 15}[number(10)];
    case 16:
      return 0x2000 | to | m | size;
    case 17:
      return 0x2004 | to | m | size;
    case 18:
      return 0x1000 | to | m | number(16);
    case 19:
      return 0x8000 | std::array<std::uint32_t, 5>{0, 0x100, 0x400, 0x500, 0x800}[number(5)] | from | number(16);
    case 20:
      return number(4) == 0 ? 0xC700 | low : 0xC800 | number(4) << 8 | low;
    case 21:
      return number(2) == 0 ? 0x9000 | n | number(64) : 0xD000 | n | number(64);
    case 22:
      return number(2) == 0 ? 0x000FU | (8 + number(4)) << 8 | from : 0x400FU | (8 + number(4)) << 8 | from;
    case 23:
      return 0xC000 | std::array<std::uint32_t, 6>{0, 0x100, 0x200, 0x400, 0x500, 0x600}[number(6)] | low;
    default:
      return 0x401B | to;
    }
  }
  // One that may come after a jump
  std::uint32_t after_jump() { return plain(); }

  void make_part() {
    switch (number(19)) {
    case 0: // an index
      put(0xC93C);
      put((number(2) == 0 ? 0x0004U : 0x000CU) | (number(7) << 8 | (8 + number(4)) << 4) | number(3));
      break;
    case 1: // the same to memory
      put(0xC93C);
      put(0x0004U | (8 + number(4)) << 8 | number(12) << 4 | number(3));
      break;
    case 2: // over some instructions
    case 3:
    case 4: {
      const std::uint32_t over = 1 + number(5);
      put(0x8900 | number(4) << 9 | over);
      for (std::uint32_t index = 0; index < over + 1; ++index) {
        put(plain());
      }
      break;
    }
    case 5: // a loop
    case 6: {
      put(0xE700 | (1 + number(40)));
      const std::uint32_t begin = at_;
      for (std::uint32_t index = number(8); index-- > 0;) {
        put(plain());
      }
      if (number(2) == 0) {
        put(0x4710);
        const std::uint32_t back = (begin - at_ - 4) / 2 & 0xFF;
        put(0x8B00 | back);
      } else {
        put(0x4710);
        const std::uint32_t back = (begin - at_ - 4) / 2 & 0xFF;
        put(0x8F00 | back);
        put(after_jump());
      }
      break;
    }
    case 7:
      pointers();
      break;
    case 8: // the registers beside the sixteen, on the stack
      put(0x4F02 | number(2) << 4);
      put(plain());
      put(0x4F06 | number(2) << 4);
      put(0x4F13);
      put(0x4F17);
      put(0x0002 | number(7) << 8);
      break;
    case 9: { // a byte of the program changes
      literal(1, at_ + 7 + number(4) * 2);
      put(0x2120 | number(7) << 4);
      put(0xE000 | number(7) << 8);
      put(0xE000 | number(7) << 8);
      put(0xE000 | number(7) << 8);
      put(0xE000 | number(7) << 8);
      put(0xE000 | number(7) << 8);
      break;
    }
    case 10:
      write_to(kRegister, number(0x10000), 4);
      break;
    case 11: // a line is thrown out, or all of them
      if (number(4) == 0) {
        write_to(0xFFFFFE92, 0x10 | control() | number(4) << 1, 1);
      } else {
        write_to(0x40000000 | number(kSize), 0, 4);
      }
      break;
    case 12: // DMA
      write_to(0xFFFFFF80, kData | (number(0x1000) & ~3U), 4);
      write_to(0xFFFFFF84, kData | (number(0x1000) & ~3U), 4);
      write_to(0xFFFFFF88, 1 + number(20), 4);
      write_to(0xFFFFFFB0, 1, 4);
      write_to(0xFFFFFF8C, 0x5201 | number(3) << 10 | number(2) << 4, 4);
      break;
    case 13: // a byte in memory
      put(0xC93C);
      put(0xCC00 | number(4) << 8 | number(256));
      break;
    case 14:
      if (!calls_.empty()) {
        const std::uint32_t target = calls_[number(static_cast<std::uint32_t>(calls_.size()))];
        if (number(3) == 0) {
          put(0xB000 | ((target - at_ - 4) / 2 & 0xFFF));
          put(after_jump());
        } else {
          literal(1, target);
          put(0x410B);
          put(0x6213);
        }
      }
      break;
    default:
      put(plain());
      put(plain());
      break;
    }
  }
  void make_routine() {
    put(0x4F22); // PR to the stack
    pointers();
    for (std::uint32_t part = 0; part < 14; ++part) {
      make_part();
      if (part % 4 == 3) {
        pool();
      }
    }
    pool();
    put(0x4F26);
    put(0x000B);
    put(0x7000 | number(7) << 8 | number(256));
    at_ += number(8) * 2;
  }

  std::mt19937 random_;
  bool resident_ = false;
  std::vector<std::uint8_t> memory_ = std::vector<std::uint8_t>(kSize);
  std::uint32_t at_ = 0;
  std::vector<std::pair<std::uint32_t, std::uint32_t>> literals_;
  std::span<const std::uint32_t> calls_;
};

} // namespace

TEST_CASE("SH-2: the recompiler does what the interpreter does, to the clock", "[sh2][recompiler]") {
  if (!devices::recompiler::Emitter::supported()) {
    SKIP("no code generator for this processor");
  }
  constexpr std::uint32_t kPrograms = 90;
  constexpr int kTurns = 1500;
  for (std::uint32_t seed = 1; seed <= kPrograms; ++seed) {
    const std::vector<std::uint8_t> program = Programs(seed, seed % 3 == 0).make();
    Board plain(program), quick(program);
    quick.recompiler = std::make_unique<devices::Sh7604Recompiler<Board>>(quick.cpu, quick, seed % 4 != 0);
    REQUIRE(quick.recompiler->available());
    quick.cpu.look_for_waiting(seed % 2 == 0);
    std::mt19937 random(seed);
    std::int64_t now = 0;
    for (int turn = 0; turn < kTurns; ++turn) {
      INFO("program " << seed << ", turn " << turn);
      now = std::max(now, plain.cpu.time()) + (random() % 4 == 0 ? random() % 3000 : random() % 90);
      plain.run(now);
      quick.run(now);
      REQUIRE(quick.cpu.time() == plain.cpu.time());
      REQUIRE(quick.seen == plain.seen);
      const auto a = plain.state(), b = quick.state(); // which wakes it
      REQUIRE(quick.cpu.pc() == plain.cpu.pc());
      for (std::size_t index = 0; index < 16; ++index) {
        INFO("register " << index);
        REQUIRE(quick.cpu.reg(index) == plain.cpu.reg(index));
      }
      REQUIRE((a == b));
      const auto level = static_cast<int>(random() % 6 == 0 ? random() % 16 : 0);
      plain.cpu.set_interrupt(level);
      quick.cpu.set_interrupt(level);
    }
    CHECK((plain.memory == quick.memory));
    CHECK(quick.recompiler->lines() > 0);
  }
}
