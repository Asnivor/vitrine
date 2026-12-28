// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// What the SMC1102 adds to a TMS1100: the deeper calls, the interrupts, the timer and the display.

#include "devices/cpu/smc1102/smc1102.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <vector>

namespace {

using vitrine::devices::Smc1102;

struct Pins {
  std::uint8_t k = 0;
  std::uint8_t r = 0;
  [[nodiscard]] std::uint8_t read_k() const { return k; }
  void write_r(std::uint8_t lines) { r = lines; }
  void instruction_start(std::uint16_t /*address*/) {}
};

constexpr std::uint8_t with(int opcode, int constant) {
  return static_cast<std::uint8_t>(opcode | ((constant & 1) << 3) | ((constant & 2) << 1) | ((constant & 4) >> 1) |
                                   ((constant & 8) >> 3));
}
constexpr std::uint8_t kLdp = 0x10;
constexpr std::uint8_t kTcy = 0x40;
constexpr std::uint8_t kCall = 0xC0;
constexpr std::uint8_t kRetn = 0x0F;
constexpr std::uint8_t kTya = 0x23;
constexpr std::uint8_t kInten = 0x74;
constexpr std::uint8_t kIntrtn = 0x76;
constexpr std::uint8_t kSelin = 0x78;
constexpr std::uint8_t kTmset = 0x7B;
constexpr std::uint8_t kTasr = 0x0A;
constexpr std::uint8_t kSetr = 0x0D;
constexpr std::uint8_t kLdx5 = 0x2D;

class Chip {
public:
  void write(std::size_t page, std::initializer_list<std::uint8_t> code) {
    std::uint8_t counter = 0;
    for (const std::uint8_t opcode : code) {
      rom_[page * 64 + counter] = opcode;
      counter = Smc1102<Pins>::following(counter);
    }
  }
  Smc1102<Pins>& start() {
    cpu_.emplace(pins, rom_);
    cpu_->power_on();
    return *cpu_;
  }
  void run(int instructions) {
    for (int count = 0; count < instructions; ++count) {
      cpu_->step();
    }
  }
  Pins pins;

private:
  std::vector<std::uint8_t> rom_ = std::vector<std::uint8_t>(Smc1102<Pins>::kRomSize, with(kTcy, 0));
  std::optional<Smc1102<Pins>> cpu_;
};

} // namespace

TEST_CASE("SMC1102: four calls deep", "[smc1102]") {
  Chip chip;
  chip.write(15, {with(kLdp, 1), kCall, with(kTcy, 9)});
  chip.write(1, {with(kLdp, 2), kCall, kRetn});
  chip.write(2, {with(kLdp, 3), kCall, kRetn});
  chip.write(3, {with(kLdp, 4), kCall, kRetn});
  chip.write(4, {kRetn});
  const auto& cpu = chip.start();
  for (int page = 1; page <= 4; ++page) {
    chip.run(2);
    CHECK(cpu.next_address() == page * 64);
  }
  chip.run(5);
  CHECK(cpu.y() == 9);
}

TEST_CASE("SMC1102: the line interrupts after one more instruction, and everything comes back", "[smc1102]") {
  Chip chip;
  chip.pins.k = 6;
  chip.write(15, {kLdx5, with(kTcy, 3), kInten, with(kTcy, 4), with(kTcy, 5), with(kTcy, 6)});
  chip.write(14, {0x28, 0x08, with(kTcy, 12), kIntrtn}); // LDX 0, TKA, TCY 12
  auto& cpu = chip.start();
  cpu.set_interrupt_line(true);
  chip.run(4);
  CHECK(cpu.y() == 4);
  chip.run(1);
  CHECK(cpu.next_address() == 14 * 64);
  chip.run(3);
  CHECK(cpu.x() == 0);
  CHECK(cpu.y() == 12);
  CHECK(cpu.accumulator() == 6);
  cpu.set_interrupt_line(false);
  chip.run(2);
  CHECK(cpu.x() == 5);
  CHECK(cpu.y() == 5);
  CHECK(cpu.accumulator() == 6);
}

TEST_CASE("SMC1102: the timer interrupts every so many times 512 clocks", "[smc1102]") {
  Chip chip;
  // 3 by the fast clock: SELIN 3, TMSET 3
  chip.write(15, {with(kTcy, 3), kTya, kSelin, kTmset, kInten, 0x80 | 0x1F}); // the branch goes to itself
  chip.write(14, {0x05, kInten, kRetn});                                      // IYC
  auto& cpu = chip.start();
  int rounds = 0;
  int last = -1;
  std::vector<int> times;
  for (int count = 0; count < 4000; ++count) {
    const bool before = cpu.next_address() == 14 * 64;
    chip.run(1);
    if (before && rounds++ > 0) {
      times.push_back(count - last);
    }
    last = before ? count : last;
  }
  REQUIRE(times.size() > 3);
  CHECK(times[1] == 3 * 128);
  CHECK(times[2] == 3 * 128);
}

TEST_CASE("SMC1102: the display's memory is filled through a register of 32 bits", "[smc1102]") {
  Chip chip;
  chip.write(15, {with(kTcy, 1), kTya, kTasr, with(kTcy, 2), kTya, kTasr, 0x7C, with(kTcy, 7), kTya, kTasr, 0x73});
  auto& cpu = chip.start();
  chip.run(11);
  CHECK(cpu.segments(0) == 0x12);
  CHECK(cpu.segments(3) == 0x127);
  CHECK(cpu.segments(1) == 0);
}

TEST_CASE("SMC1102: the lines R answer whatever X is", "[smc1102]") {
  Chip chip;
  chip.write(15, {kLdx5, with(kTcy, 6), kSetr});
  chip.start();
  chip.run(3);
  CHECK(chip.pins.r == 0x40);
}
