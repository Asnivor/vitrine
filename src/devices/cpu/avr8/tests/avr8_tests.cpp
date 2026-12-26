// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/avr8/avr8.h"

#include <catch2/catch_test_macros.hpp>

namespace {
struct Bus {
  void output(int, std::uint8_t, std::uint8_t, std::int64_t) {}
  int pins(int) { return 255; }
  void ram(int, bool) {}
  std::uint8_t spi(std::uint8_t value) { return value ^ 255; }
};
struct Fixture {
  Bus bus;
  vitrine::devices::Avr8<Bus> cpu{bus};
  std::uint8_t& flags = cpu.data_[cpu.kSreg];
  int run(int word, int extra = 0) {
    cpu.pc_ = 0;
    cpu.flash_[0] = static_cast<std::uint8_t>(word);
    cpu.flash_[1] = static_cast<std::uint8_t>(word >> 8);
    cpu.flash_[2] = static_cast<std::uint8_t>(extra);
    cpu.flash_[3] = static_cast<std::uint8_t>(extra >> 8);
    return cpu.step();
  }
};
} // namespace
TEST_CASE_METHOD(Fixture, "AVR8 arithmetic across byte boundaries", "[avr8]") {
  for (int i = 0; i < 256; ++i) {
    for (int j = 0; j < 256; ++j) {
      for (int carry = 0; carry <= 1; ++carry) {
        for (int opcode : {0x0c01, 0x1c01, 0x1801, 0x0801, 0x1401, 0x0401}) {
          bool add = opcode == 0x0c01 || opcode == 0x1c01;
          bool chain = opcode == 0x0801 || opcode == 0x0401;
          bool compare = opcode == 0x1401 || opcode == 0x0401;
          int extra = chain || opcode == 0x1c01 ? carry : 0;
          int result = add ? i + j + extra : i - j - extra;
          int half = add ? (i & 15) + (j & 15) + extra : (i & 15) - (j & 15) - extra;
          int signed_result = static_cast<std::int8_t>(i) + (add ? 1 : -1) * (static_cast<std::int8_t>(j) + extra);
          bool overflow = signed_result > 127 || signed_result < -128;
          bool negative = (result & 128) != 0;
          int expected = 0x40 | (result < 0 || result > 255 ? 1 : 0) |
                         ((result & 255) == 0 && (!chain || carry == 0) ? 2 : 0) | (negative ? 4 : 0) |
                         (overflow ? 8 : 0) | (negative != overflow ? 16 : 0) | (half < 0 || half > 15 ? 32 : 0);
          flags = static_cast<std::uint8_t>(carry == 0 ? 0x42 : 0x41);
          cpu.data_[0] = static_cast<std::uint8_t>(i);
          cpu.data_[1] = static_cast<std::uint8_t>(j);
          if (run(opcode) != 1 || flags != expected || cpu.data_[0] != (compare ? i : result & 255)) {
            CAPTURE(i, j, carry, opcode, expected);
            FAIL("wrong result, flags or timing");
          }
        }
      }
    }
  }
  SUCCEED();
}
TEST_CASE_METHOD(Fixture, "AVR8 skips, calls, bit operations and flash", "[avr8]") {
  CHECK(run(0x1000, 0x940e) == 3);
  CHECK(cpu.pc_ == 3);
  CHECK(run(0x1000) == 2);
  CHECK(run(0x940e, 1234) == 4);
  CHECK(cpu.pc_ == 1234);
  CHECK(run(0x9508) == 4);
  CHECK(cpu.pc_ == 2);
  CHECK(run(0xdfff) == 3);
  CHECK(cpu.pc_ == 0);
  CHECK(run(0x9508) == 4);
  CHECK(cpu.pc_ == 1);
  CHECK(run(0x9478) == 1);
  CHECK(run(0x9468) == 1);
  CHECK(run(0xf803) == 1);
  CHECK(cpu.data_[0] == 8);
  CHECK(run(0xfe03) == 2);
  CHECK(run(0xf007) == 2);
  CHECK(run(0xf407) == 1);
  cpu.set_pair(30, 400);
  cpu.flash_[400] = 123;
  CHECK(run(0x9015) == 3);
  CHECK(cpu.data_[1] == 123);
  CHECK(cpu.pair(30) == 401);
  CHECK(run(0x9212) == 2);
  CHECK(cpu.data_[400] == 123);
  CHECK(run(0x9001) == 2);
  CHECK(cpu.data_[0] == 123);
  CHECK(run(0x9200, 500) == 2);
  CHECK(run(0x9020, 500) == 2);
  CHECK(cpu.data_[2] == 123);
}
TEST_CASE_METHOD(Fixture, "AVR8 word, unary, immediate and fractional operations", "[avr8]") {
  cpu.set_pair(24, 65535);
  CHECK(run(0x9601) == 2);
  CHECK(flags == 3);
  CHECK(run(0x9701) == 2);
  CHECK(flags == 21);
  CHECK(run(0xe800) == 1);
  CHECK(run(0x9501) == 1);
  CHECK(flags == 13);
  CHECK(run(0x9505) == 1);
  CHECK(cpu.data_[16] == 192);
  CHECK(run(0x9502) == 1);
  CHECK(cpu.data_[16] == 12);
  CHECK(run(0x6f00) == 1);
  CHECK(run(0x700f) == 1);
  CHECK(cpu.data_[16] == 12);
  CHECK(run(0x500d) == 1);
  CHECK(cpu.data_[16] == 255);
  cpu.data_[17] = 2;
  CHECK(run(0x9f01) == 2);
  CHECK(cpu.pair(0) == 510);
  CHECK(run(0x0201) == 2);
  CHECK(cpu.pair(0) == 65534);
  CHECK(run(0x0389) == 2);
  CHECK(cpu.pair(0) == 65532);
  CHECK((flags & 3) == 1);
}
TEST_CASE_METHOD(Fixture, "AVR8 CTC, compare priority, SEI delay and RETI", "[avr8]") {
  cpu.write(0x88, 4);
  cpu.write(0x8a, 4);
  cpu.write(0x6f, 6);
  cpu.write(0x81, 9);
  CHECK(run(0x940c) == 3);
  CHECK(cpu.read(0x84) == 3);
  CHECK(run(0) == 1);
  CHECK(cpu.read(0x36) == 0);
  CHECK(run(0x9478) == 1);
  CHECK(cpu.read(0x84) == 0);
  CHECK(cpu.read(0x36) == 6);
  CHECK(run(0) == 1);
  CHECK(cpu.step() == 4);
  CHECK(cpu.pc_ == 26);
  CHECK(run(0x9518) == 4);
  CHECK(cpu.pc_ == 1);
  CHECK(run(0) == 1);
  CHECK(cpu.step() == 4);
}
TEST_CASE_METHOD(Fixture, "AVR8 timer 0 CTC, timer 2 PWM, SPI and EEPROM", "[avr8]") {
  cpu.write(0x44, 0x42);
  cpu.write(0x47, 3);
  cpu.write(0x45, 1);
  cpu.write(0xb0, 0x83);
  cpu.write(0xb1, 1);
  cpu.write(0x4c, 0x50);
  cpu.write(0x4d, 1);
  cpu.write(0x4e, 42);
  for (int i = 1; i <= 256; ++i) {
    run(0);
    CHECK(cpu.read(0x46) == i % 4);
    CHECK(cpu.read(0xb2) == i % 256);
    CHECK((cpu.read(0x4d) & 128) == (i >= 16 ? 128 : 0));
  }
  CHECK(cpu.read(0x4e) == 213);
  CHECK((cpu.read(0x4d) & 128) == 0);
  cpu.write(0x40, 45);
  cpu.write(0x3f, 4);
  cpu.write(0x3f, 2);
  cpu.write(0x40, 0);
  cpu.write(0x3f, 1);
  CHECK(cpu.read(0x40) == 45);
}

TEST_CASE_METHOD(Fixture, "AVR8 logical, shift and transfer instructions preserve unrelated flags", "[avr8]") {
  flags = 0x61;
  cpu.set_pair(2, 0xf00f);
  CHECK(run(0x0101) == 1); // MOVW r0,r2
  CHECK(cpu.pair(0) == 0xf00f);
  CHECK(run(0x2001) == 1);
  CHECK(flags == 0x63);
  CHECK(run(0x2801) == 1);
  CHECK(flags == 0x75);
  CHECK(run(0x2401) == 1);
  CHECK(flags == 0x63);
  CHECK(run(0x2c01) == 1);
  CHECK(cpu.data_[0] == 240);
  CHECK(run(0x9400) == 1); // COM
  CHECK(flags == 0x61);
  CHECK(run(0x9406) == 1); // LSR
  CHECK(flags == 0x79);
  CHECK(run(0x9407) == 1); // ROR
  CHECK(cpu.data_[0] == 131);
  CHECK(flags == 0x75);
  CHECK(run(0xfa02) == 1); // BST
  CHECK(flags == 0x35);
  CHECK(run(0x9488) == 1); // CLC
  CHECK(flags == 0x34);
  cpu.data_[0] = 127;
  CHECK(run(0x9403) == 1);
  CHECK(flags == 0x2c);
  CHECK(run(0x940a) == 1);
  CHECK(flags == 0x38);
  CHECK(run(0x9409) == 2);
  CHECK(run(0x9509) == 3);
  CHECK(cpu.pair(cpu.kSp) == 0x10fd);
  CHECK(run(0x920f) == 2);
  CHECK(run(0x905f) == 2);
  CHECK(cpu.data_[5] == 127);
}
TEST_CASE_METHOD(Fixture, "AVR8 displaced and indirect data, I/O bits and two-word skips", "[avr8]") {
  cpu.set_pair(28, 256);
  cpu.data_[0] = 99;
  CHECK(run(0xae0f) == 2); // STD Y+63,r0
  CHECK(cpu.data_[319] == 99);
  CHECK(run(0xac1f) == 2);
  CHECK(cpu.data_[1] == 99);
  cpu.set_pair(26, 512);
  CHECK(run(0x920d) == 2);
  CHECK(run(0x902e) == 2);
  CHECK(cpu.data_[2] == 99);
  CHECK(cpu.pair(26) == 512);
  CHECK(run(0xb808) == 1); // OUT PORTC,r0
  CHECK(run(0xb038) == 1);
  CHECK(cpu.data_[3] == 99);
  CHECK(run(0x9840) == 2);
  CHECK(run(0x9940, 0x9000) == 3);
  CHECK(run(0x9a40) == 2);
  CHECK(run(0x9b40, 0x940c) == 3);
  CHECK(run(0xfc02) == 2);
  CHECK(run(0x940c, 0xffff) == 3);
  CHECK(cpu.pc_ == 32767);
  CHECK(cpu.step() == 1);
  CHECK(cpu.pc_ == 0);
}
TEST_CASE_METHOD(Fixture, "AVR8 mixed multiply, compare and subtract immediates", "[avr8]") {
  cpu.data_[16] = 128;
  cpu.data_[17] = 255;
  CHECK(run(0x0301) == 2);
  CHECK(cpu.pair(0) == 0x8080);
  CHECK(run(0x0309) == 2);
  CHECK(cpu.pair(0) == 0xff00);
  CHECK(run(0x0381) == 2);
  CHECK(cpu.pair(0) == 256);
  CHECK(run(0x3800) == 1);
  CHECK(flags == 2);
  CHECK(run(0x4800) == 1);
  CHECK(flags == 2);
  CHECK(run(0x4001) == 1);
  CHECK(flags == 53);
}
TEST_CASE_METHOD(Fixture, "AVR8 prescaling, overflow, wake-up and latched high byte", "[avr8]") {
  cpu.write(0x85, 255);
  cpu.write(0x84, 254);
  cpu.write(0x81, 2); // divide by eight
  cpu.write(0x6f, 1);
  cpu.write(0x53, 1);
  flags = 128;
  CHECK(run(0x9588) == 1);
  CHECK(cpu.sleeping_);
  for (int i = 1; i < 15; ++i) {
    CHECK(cpu.step() == 1);
  }
  CHECK(cpu.read(0x84) == 255);
  CHECK(cpu.step() == 1);
  CHECK(cpu.read(0x85) == 255);
  CHECK(cpu.read(0x84) == 0);
  CHECK(cpu.step() == 8);
  CHECK(cpu.pc_ == 30);
  CHECK_FALSE(cpu.sleeping_);
}
TEST_CASE_METHOD(Fixture, "AVR8 self programming and watchdog", "[avr8]") {
  cpu.set_pair(30, 0x204);
  cpu.set_pair(0, 0x1234);
  for (int mode : {3, 1, 5}) {
    cpu.write(cpu.kSpmcsr, static_cast<std::uint8_t>(mode));
    CHECK(run(0x95e8) == 4);
  }
  CHECK(cpu.word(0x102) == 0x1234);
  cpu.write(cpu.kWdtcsr, 0x48);
  CHECK(run(0x95a8) == 1);
  cpu.flash_.fill(0); // NOPs even after PC wraps, or we would pet the watchdog again
  int elapsed = 0;
  while ((cpu.read(cpu.kWdtcsr) & 128) == 0 && elapsed < 457143) {
    elapsed += cpu.step();
  }
  CHECK(elapsed >= 457142 - 1023);
  CHECK(elapsed <= 457142);
}
