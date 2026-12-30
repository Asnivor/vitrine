// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Single-instruction ATmega644 programs. The fixture starts each opcode at
// word zero and leaves the stack, registers and peripheral clocks running.

#include "devices/cpu/avr8/avr8.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <vector>

namespace {

using namespace vitrine::devices::avr8;

// The board echoes the complement of each SPI byte and leaves the inputs high.
struct Bus {
  void output(int, std::uint8_t, std::uint8_t, std::int64_t) {}

  int pins(int) { return kByteMask; }

  void ram(int, bool) {}

  std::uint8_t spi(std::uint8_t value) { return value ^ kByteMask; }
};

class Fixture {
private:
  Bus bus_{};

protected:
  vitrine::devices::Avr8<Bus> cpu_{bus_};
  std::uint8_t& flags_ = cpu_.data_bus()[kSreg];

  int run(int opcode, int second_word = 0) {
    cpu_.set_pc(0);
    cpu_.flash()[0] = static_cast<std::uint8_t>(opcode);
    cpu_.flash()[1] = static_cast<std::uint8_t>(opcode >> 8);
    cpu_.flash()[2] = static_cast<std::uint8_t>(second_word);
    cpu_.flash()[3] = static_cast<std::uint8_t>(second_word >> 8);
    return cpu_.step();
  }
};

} // namespace

TEST_CASE_METHOD(Fixture, "AVR8 arithmetic across byte boundaries", "[avr8]") {
  // Independent signed and unsigned sums exercise both edges of each flag.
  constexpr int kAdd = 0x0c01;
  constexpr int kAdc = 0x1c01;
  constexpr int kSub = 0x1801;
  constexpr int kSbc = 0x0801;
  constexpr int kCp = 0x1401;
  constexpr int kCpc = 0x0401;
  constexpr int kLowNibble = 0x0f;

  for (int left = 0; left < 256; ++left) {
    for (int right = 0; right < 256; ++right) {
      for (int carry = 0; carry <= 1; ++carry) {
        for (int opcode : {kAdd, kAdc, kSub, kSbc, kCp, kCpc}) {
          bool add = opcode == kAdd || opcode == kAdc;
          bool chain = opcode == kSbc || opcode == kCpc;
          bool compare = opcode == kCp || opcode == kCpc;
          int extra = chain || opcode == kAdc ? carry : 0;
          int result = add ? left + right + extra : left - right - extra;
          int half = add ? (left & kLowNibble) + (right & kLowNibble) + extra
                         : (left & kLowNibble) - (right & kLowNibble) - extra;
          int signed_result =
              static_cast<std::int8_t>(left) + (add ? 1 : -1) * (static_cast<std::int8_t>(right) + extra);
          bool overflow = signed_result > 127 || signed_result < -128;
          bool negative = (result & kByteSign) != 0;
          const int expected = kTransfer | (result < 0 || result > kByteMask ? kCarry : 0) |
                               ((result & kByteMask) == 0 && (!chain || carry == 0) ? kZero : 0) |
                               (negative ? kNegative : 0) | (overflow ? kOverflow : 0) |
                               (negative != overflow ? kSign : 0) | (half < 0 || half > kLowNibble ? kHalf : 0);
          flags_ = static_cast<std::uint8_t>(carry == 0 ? kTransfer | kZero : kTransfer | kCarry);
          cpu_.data_bus()[0] = static_cast<std::uint8_t>(left);
          cpu_.data_bus()[1] = static_cast<std::uint8_t>(right);
          if (run(opcode) != 1 || flags_ != expected || cpu_.data_bus()[0] != (compare ? left : result & kByteMask)) {
            CAPTURE(left, right, carry, opcode, expected);
            FAIL("wrong result, flags or timing");
          }
        }
      }
    }
  }
  SUCCEED();
}

TEST_CASE_METHOD(Fixture, "AVR8 skips, calls, bit operations and flash", "[avr8]") {
  CHECK(run(0x1000, 0x940e) == 3); // CPSE r0,r0
  CHECK(cpu_.pc() == 3);
  CHECK(run(0x1000) == 2);       // CPSE r0,r0
  CHECK(run(0x940e, 1234) == 4); // CALL
  CHECK(cpu_.pc() == 1234);
  CHECK(run(0x9508) == 4); // RET
  CHECK(cpu_.pc() == 2);
  CHECK(run(0xdfff) == 3); // RCALL -1
  CHECK(cpu_.pc() == 0);
  CHECK(run(0x9508) == 4); // RET
  CHECK(cpu_.pc() == 1);

  CHECK(run(0x9478) == 1); // SEI
  CHECK(run(0x9468) == 1); // SET
  CHECK(run(0xf803) == 1); // BLD r0,3
  CHECK(cpu_.data_bus()[0] == 8);
  CHECK(run(0xfe03) == 2); // SBRS r0,3
  CHECK(run(0xf007) == 2); // BRIE
  CHECK(run(0xf407) == 1); // BRID

  cpu_.set_word_register(kZ, 400);
  cpu_.flash()[400] = 123;
  CHECK(run(0x9015) == 3); // LPM r1,Z+
  CHECK(cpu_.data_bus()[1] == 123);
  CHECK(cpu_.word_register(kZ) == 401);
  CHECK(run(0x9212) == 2); // ST -Z,r1
  CHECK(cpu_.data_bus()[400] == 123);
  CHECK(run(0x9001) == 2); // LD r0,Z+
  CHECK(cpu_.data_bus()[0] == 123);
  CHECK(run(0x9200, 500) == 2); // STS
  CHECK(run(0x9020, 500) == 2); // LDS
  CHECK(cpu_.data_bus()[2] == 123);
}

TEST_CASE_METHOD(Fixture, "AVR8 word, unary, immediate and fractional operations", "[avr8]") {
  cpu_.set_word_register(24, 65535);
  CHECK(run(0x9601) == 2); // ADIW r24,1
  CHECK(flags_ == (kCarry | kZero));
  CHECK(run(0x9701) == 2); // SBIW r24,1
  CHECK(flags_ == (kCarry | kNegative | kSign));
  CHECK(run(0xe800) == 1); // LDI r16,128
  CHECK(run(0x9501) == 1); // NEG r16
  CHECK(flags_ == (kCarry | kNegative | kOverflow));
  CHECK(run(0x9505) == 1); // ASR r16
  CHECK(cpu_.data_bus()[16] == 192);
  CHECK(run(0x9502) == 1); // SWAP r16
  CHECK(cpu_.data_bus()[16] == 12);
  CHECK(run(0x6f00) == 1); // ORI r16,0xF0
  CHECK(run(0x700f) == 1); // ANDI r16,15
  CHECK(cpu_.data_bus()[16] == 12);
  CHECK(run(0x500d) == 1); // SUBI r16,13
  CHECK(cpu_.data_bus()[16] == 255);

  cpu_.data_bus()[17] = 2;
  CHECK(run(0x9f01) == 2); // MUL r16,r17
  CHECK(cpu_.word_register(0) == 510);
  CHECK(run(0x0201) == 2); // MULS r16,r17
  CHECK(cpu_.word_register(0) == 65534);
  CHECK(run(0x0389) == 2); // FMULSU r16,r17
  CHECK(cpu_.word_register(0) == 65532);
  CHECK((flags_ & (kCarry | kZero)) == kCarry);
}

TEST_CASE_METHOD(Fixture, "AVR8 CTC, compare priority, SEI delay and RETI", "[avr8]") {

  // Simultaneous matches set both flags, but COMPA gets the lower vector.
  cpu_.write(kOcr1a, 4);
  cpu_.write(kOcr1b, 4);
  cpu_.write(kTimsk1, kOcieA | kOcieB);
  cpu_.write(kTccr1b, kWgm12 | kCsDirect);
  CHECK(run(0x940c) == 3); // JMP
  CHECK(cpu_.read(kTcnt1) == 3);
  CHECK(run(0) == 1);
  CHECK(cpu_.read(kTifr1) == 0);
  CHECK(run(0x9478) == 1); // SEI
  CHECK(cpu_.read(kTcnt1) == 0);
  CHECK(cpu_.read(kTifr1) == (kOcfA | kOcfB));
  CHECK(run(0) == 1);
  CHECK(cpu_.step() == kInterruptClocks);
  CHECK(cpu_.pc() == kVectorTimer1CompA);
  CHECK(run(0x9518) == 4); // RETI
  CHECK(cpu_.pc() == 1);
  CHECK(run(0) == 1);
  CHECK(cpu_.step() == kInterruptClocks);
}

TEST_CASE_METHOD(Fixture, "AVR8 timer 0 CTC, timer 2 PWM, SPI and EEPROM", "[avr8]") {
  // One clock per timer tick. SPI2X at SPR=0 sends eight bits in sixteen clocks.
  constexpr int kSpiClocks = 16;
  cpu_.write(kTccr0a, kCom0a0 | kWgm01);
  cpu_.write(kOcr0a, 3);
  cpu_.write(kTccr0b, kCsDirect);
  cpu_.write(kTccr2a, kCom2a1 | kWgm21 | kWgm20);
  cpu_.write(kTccr2b, kCsDirect);
  cpu_.write(kSpcr, kSpe | kMstr);
  cpu_.write(kSpsr, kSpi2x);
  cpu_.write(kSpdr, 42);
  for (int clock = 1; clock <= 256; ++clock) {
    run(0);
    CHECK(cpu_.read(kTcnt0) == clock % 4);
    CHECK(cpu_.read(kTcnt2) == clock % 256);
    CHECK((cpu_.read(kSpsr) & kSpif) == (clock >= kSpiClocks ? kSpif : 0));
  }
  CHECK(cpu_.read(kSpdr) == 213);
  CHECK((cpu_.read(kSpsr) & kSpif) == 0);

  // Open the master window, write a byte, then read it back through EEDR.
  cpu_.write(kEedr, 45);
  cpu_.write(kEecr, kEempe);
  cpu_.write(kEecr, kEepe);
  cpu_.write(kEedr, 0);
  cpu_.write(kEecr, kEere);
  CHECK(cpu_.read(kEedr) == 45);
}

TEST_CASE_METHOD(Fixture, "AVR8 logical, shift and transfer instructions preserve unrelated flags", "[avr8]") {
  flags_ = (kCarry | kHalf | kTransfer);
  cpu_.set_word_register(2, 0xf00f);
  CHECK(run(0x0101) == 1); // MOVW r0,r2
  CHECK(cpu_.word_register(0) == 0xf00f);
  CHECK(run(0x2001) == 1); // AND
  CHECK(flags_ == (kCarry | kZero | kHalf | kTransfer));
  CHECK(run(0x2801) == 1); // OR
  CHECK(flags_ == (kCarry | kNegative | kSign | kHalf | kTransfer));
  CHECK(run(0x2401) == 1); // EOR
  CHECK(flags_ == (kCarry | kZero | kHalf | kTransfer));
  CHECK(run(0x2c01) == 1); // MOV
  CHECK(cpu_.data_bus()[0] == 240);
  CHECK(run(0x9400) == 1); // COM
  CHECK(flags_ == (kCarry | kHalf | kTransfer));
  CHECK(run(0x9406) == 1); // LSR
  CHECK(flags_ == (kCarry | kOverflow | kSign | kHalf | kTransfer));
  CHECK(run(0x9407) == 1); // ROR
  CHECK(cpu_.data_bus()[0] == 131);
  CHECK(flags_ == (kCarry | kNegative | kSign | kHalf | kTransfer));
  CHECK(run(0xfa02) == 1); // BST
  CHECK(flags_ == (kCarry | kNegative | kSign | kHalf));
  CHECK(run(0x9488) == 1); // CLC
  CHECK(flags_ == (kNegative | kSign | kHalf));
  cpu_.data_bus()[0] = 127;
  CHECK(run(0x9403) == 1); // INC
  CHECK(flags_ == (kNegative | kOverflow | kHalf));
  CHECK(run(0x940a) == 1); // DEC
  CHECK(flags_ == (kOverflow | kSign | kHalf));

  CHECK(run(0x9409) == 2); // IJMP
  CHECK(run(0x9509) == 3); // ICALL
  CHECK(cpu_.word_register(kSp) == 0x10fd);
  CHECK(run(0x920f) == 2); // PUSH
  CHECK(run(0x905f) == 2); // POP
  CHECK(cpu_.data_bus()[5] == 127);
}

TEST_CASE_METHOD(Fixture, "AVR8 displaced and indirect data, I/O bits and two-word skips", "[avr8]") {
  cpu_.set_word_register(kY, 256);
  cpu_.data_bus()[0] = 99;
  CHECK(run(0xae0f) == 2); // STD Y+63,r0
  CHECK(cpu_.data_bus()[319] == 99);
  CHECK(run(0xac1f) == 2); // LDD r1,Y+63
  CHECK(cpu_.data_bus()[1] == 99);
  cpu_.set_word_register(kX, 512);
  CHECK(run(0x920d) == 2); // ST X+,r0
  CHECK(run(0x902e) == 2); // LD r2,-X
  CHECK(cpu_.data_bus()[2] == 99);
  CHECK(cpu_.word_register(kX) == 512);

  CHECK(run(0xb808) == 1); // OUT PORTC,r0
  CHECK(run(0xb038) == 1); // IN r3,PORTC
  CHECK(cpu_.data_bus()[3] == 99);
  CHECK(run(0x9840) == 2);         // CBI PORTC,0
  CHECK(run(0x9940, 0x9000) == 3); // SBIC PORTC,0
  CHECK(run(0x9a40) == 2);         // SBI PORTC,0
  CHECK(run(0x9b40, 0x940c) == 3); // SBIS PORTC,0
  CHECK(run(0xfc02) == 2);         // SBRC r0,2
  CHECK(run(0x940c, 0xffff) == 3); // JMP
  CHECK(cpu_.pc() == kPcMask);
  CHECK(cpu_.step() == 1);
  CHECK(cpu_.pc() == 0);
}

TEST_CASE_METHOD(Fixture, "AVR8 mixed multiply, compare and subtract immediates", "[avr8]") {
  cpu_.data_bus()[16] = 128;
  cpu_.data_bus()[17] = 255;
  CHECK(run(0x0301) == 2); // MULSU
  CHECK(cpu_.word_register(0) == 0x8080);
  CHECK(run(0x0309) == 2); // FMUL
  CHECK(cpu_.word_register(0) == 0xff00);
  CHECK(run(0x0381) == 2); // FMULS
  CHECK(cpu_.word_register(0) == 256);
  CHECK(run(0x3800) == 1); // CPI r16,128
  CHECK(flags_ == (kZero));
  CHECK(run(0x4800) == 1); // SBCI r16,128
  CHECK(flags_ == (kZero));
  CHECK(run(0x4001) == 1); // SBCI r16,1
  CHECK(flags_ == (kCarry | kNegative | kSign | kHalf));
}

TEST_CASE_METHOD(Fixture, "AVR8 prescaling, overflow, wake-up and latched high byte", "[avr8]") {
  cpu_.write(kTcnt1h, 255);
  cpu_.write(kTcnt1, 254);
  cpu_.write(kTccr1b, kCsDiv8); // divide by eight
  cpu_.write(kTimsk1, kToie);
  cpu_.write(kSmcr, kSe);
  flags_ = kInterrupt;
  CHECK(run(0x9588) == 1); // SLEEP
  CHECK(cpu_.sleeping());
  for (int clock = 1; clock < 15; ++clock) {
    CHECK(cpu_.step() == 1);
  }
  CHECK(cpu_.read(kTcnt1) == 255);
  CHECK(cpu_.step() == 1);
  CHECK(cpu_.read(kTcnt1h) == 255);
  CHECK(cpu_.read(kTcnt1) == 0);
  CHECK(cpu_.step() == kWakeClocks + kInterruptClocks);
  CHECK(cpu_.pc() == kVectorTimer1Overflow);
  CHECK_FALSE(cpu_.sleeping());
}

TEST_CASE_METHOD(Fixture, "AVR8 self programming and watchdog", "[avr8]") {

  cpu_.set_word_register(kZ, 0x204);
  cpu_.set_word_register(0, 0x1234);
  for (int mode : {kSpmen | kPgers, kSpmen, kSpmen | kPgwrt}) {
    cpu_.write(kSpmcsr, static_cast<std::uint8_t>(mode));
    CHECK(run(0x95e8) == 4); // SPM
  }
  CHECK(cpu_.flash_word(0x102) == 0x1234);

  cpu_.write(kWdtcsr, kWdie | kWde);
  CHECK(run(0x95a8) == 1);                          // WDR
  std::ranges::fill(cpu_.flash(), std::uint8_t{0}); // NOPs even after PC wraps, or we would pet the watchdog again
  int elapsed = 0;
  while ((cpu_.read(kWdtcsr) & kWdif) == 0 && elapsed < kWatchdogClocks + 1) {
    elapsed += cpu_.step();
  }
  CHECK(elapsed >= kWatchdogClocks - ((1 << kWatchdogPhaseBits) - 1));
  CHECK(elapsed <= kWatchdogClocks);
}

TEST_CASE_METHOD(Fixture, "AVR8 reset restores I/O but keeps nonvolatile memory", "[avr8]") {
  cpu_.write(kTccr1b, kCsDirect);
  cpu_.write(kTcnt1h, 0xAB);
  cpu_.write(kTcnt1, 0xCD);
  cpu_.write(kSpcr, kSpe | kMstr | kSpie);
  cpu_.write(kWdtcsr, kWde | kWdie);
  cpu_.data_bus()[kSramBase] = 0x77;
  cpu_.flash()[0] = 0x12;
  cpu_.eeprom()[0] = 0x34;

  cpu_.reset();

  CHECK(cpu_.pc() == 0);
  CHECK(cpu_.word_register(kSp) == kRamEnd);
  CHECK(cpu_.read(kTccr1b) == 0);
  CHECK(cpu_.read(kTcnt1h) == 0);
  CHECK(cpu_.read(kTcnt1) == 0);
  CHECK(cpu_.read(kSpcr) == 0);
  CHECK(cpu_.read(kWdtcsr) == 0);
  CHECK(cpu_.read(kSramBase) == 0x77);
  CHECK(cpu_.flash()[0] == 0x12);
  CHECK(cpu_.eeprom()[0] == 0x34);
}

TEST_CASE_METHOD(Fixture, "AVR8 timer 1 wraps at sixteen bits and latches the high byte", "[avr8]") {
  cpu_.write(kTccr1b, kCsDirect);
  // 0xFFFE increments to 0xFFFF, then wraps to 0, independent of prescaling.
  cpu_.write(kTcnt1h, 0xFF);
  cpu_.write(kTcnt1, 0xFE);
  CHECK(cpu_.read(kTcnt1) == 0xFE);
  CHECK(cpu_.read(kTcnt1h) == 0xFF);

  CHECK(run(0) == 1);
  CHECK(cpu_.read(kTcnt1) == 0xFF);
  CHECK(cpu_.read(kTcnt1h) == 0xFF);
  CHECK(run(0) == 1);
  CHECK(cpu_.read(kTcnt1) == 0);
  CHECK(cpu_.read(kTcnt1h) == 0);

  cpu_.write(kTcnt1h, 0x12);
  cpu_.write(kTcnt1, 0x34);
  CHECK(cpu_.read(kTcnt1) == 0x34);
  CHECK(cpu_.read(kTcnt1h) == 0x12);
}

TEST_CASE_METHOD(Fixture, "AVR8 SPI collision leaves the first byte and acknowledges SPIF", "[avr8]") {
  constexpr int kSpiClocks = 16;
  cpu_.write(kSpcr, kSpe | kMstr);
  cpu_.write(kSpsr, kSpi2x);
  cpu_.write(kSpdr, 0x2A);

  CHECK(run(0) == 1);
  CHECK((cpu_.read(kSpsr) & kSpif) == 0);
  cpu_.write(kSpdr, 0x55);
  CHECK((cpu_.read(kSpsr) & kWcol) == kWcol);

  for (int clock = 2; clock <= kSpiClocks; ++clock) {
    CHECK(run(0) == 1);
  }
  CHECK((cpu_.read(kSpsr) & kSpif) == kSpif);
  // The board complements 0x2A: 0x2A xor 0xFF is 0xD5.
  CHECK(cpu_.read(kSpdr) == 0xD5);

  CHECK((cpu_.read(kSpsr) & kSpif) == 0);
  CHECK((cpu_.read(kSpsr) & kWcol) == 0);
}

TEST_CASE_METHOD(Fixture, "AVR8 EEPROM EEMPE lasts only four clocks and write modes are ordered", "[avr8]") {
  // EEMPE is opened for clocks 0 through 4; EEPE at clock 3 is allowed.
  cpu_.write(kEedr, 0xA5);
  cpu_.write(kEecr, kEempe);
  CHECK(run(0) == 1);
  CHECK(run(0) == 1);
  CHECK(run(0) == 1);
  cpu_.write(kEecr, kEepe);
  CHECK(cpu_.read(kEecr) == 0);
  CHECK(run(0) == 1);

  cpu_.write(kEedr, 0);
  cpu_.write(kEecr, kEere);
  CHECK(cpu_.read(kEedr) == 0xA5);

  cpu_.write(kEedr, 0xF0);
  cpu_.write(kEecr, kEempe);
  for (int clock = 0; clock < 5; ++clock) {
    CHECK(run(0) == 1);
  }
  cpu_.write(kEecr, kEepe);
  cpu_.write(kEecr, kEere);
  CHECK(cpu_.read(kEedr) == 0xA5);
}

TEST_CASE_METHOD(Fixture, "AVR8 timer savestate continues one half of a period alike", "[avr8]") {
  Bus first_bus;
  Bus second_bus;
  vitrine::devices::Avr8<Bus> first(first_bus);
  vitrine::devices::Avr8<Bus> second(second_bus);

  first.write(kTccr1b, kCsDirect);
  first.write(kTcnt1h, 0xFF);
  first.write(kTcnt1, 0xFC);
  first.flash()[0] = 0;
  CHECK(first.step() == 1);
  CHECK(first.step() == 1);
  CHECK(first.read(kTcnt1) == 0xFE);

  // 65534 is saved before the next two increments reach 65536 and wrap to zero.
  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  first.sync_state(writer);

  auto reader = vitrine::emu::StateArchive::reader(state);
  second.sync_state(reader);
  reader.finish();
  CHECK(second.read(kTcnt1) == 0xFE);

  for (int step = 0; step < 3; ++step) {
    CHECK(first.step() == 1);
    CHECK(second.step() == 1);
  }
  CHECK(first.read(kTcnt1) == 1);
  CHECK(second.read(kTcnt1) == 1);
  CHECK(first.clocks() == second.clocks());
}
