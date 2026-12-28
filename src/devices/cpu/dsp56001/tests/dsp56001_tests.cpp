// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/dsp56001/dsp56001.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <string>
#include <vector>

using vitrine::devices::Dsp56001;
using Space = Dsp56001::Space;

namespace {

constexpr std::uint32_t kNop = 0x000000;

// A chip with a program at P:0, about to run it.
struct Rig {
  std::unique_ptr<Dsp56001> chip = std::make_unique<Dsp56001>();

  explicit Rig(std::initializer_list<std::uint32_t> program) {
    write(0, program);
    chip->set_running(true);
  }

  void write(std::uint16_t address, std::initializer_list<std::uint32_t> words) {
    for (const std::uint32_t word : words) {
      chip->poke(Space::kP, address, word);
      ++address;
    }
  }

  void steps(int count) {
    for (int i = 0; i < count; ++i) {
      chip->step();
    }
  }

  void set_accumulator(std::uint32_t extension, std::uint32_t high, std::uint32_t low) {
    chip->set_register(Dsp56001::kA, 0);
    chip->set_register(Dsp56001::kA2, extension);
    chip->set_register(Dsp56001::kA1, high);
    chip->set_register(Dsp56001::kA0, low);
  }

  [[nodiscard]] std::uint32_t value(int reg) const { return chip->register_value(reg); }
};

void send(Dsp56001& chip, std::uint32_t word) {
  chip.write_host(Dsp56001::kHigh, static_cast<std::uint8_t>(word >> 16));
  chip.write_host(Dsp56001::kMiddle, static_cast<std::uint8_t>(word >> 8));
  chip.write_host(Dsp56001::kLow, static_cast<std::uint8_t>(word));
}

std::uint32_t fetch(Dsp56001& chip) {
  const std::uint32_t high = chip.read_host(Dsp56001::kHigh);
  const std::uint32_t middle = chip.read_host(Dsp56001::kMiddle);
  const std::uint32_t low = chip.read_host(Dsp56001::kLow);
  return high << 16 | middle << 8 | low;
}

} // namespace

TEST_CASE("DSP56001: fractions multiply and accumulate", "[dsp56001]") {
  Rig rig{0x244000,  // move #$40,x0  (0.5)
          0x264000,  // move #$40,y0
          0x2000d0,  // mpy  y0,x0,a
          0x2000d2,  // mac  y0,x0,a
          0x2000d6}; // mac  -y0,x0,a
  rig.steps(3);
  CHECK(rig.value(Dsp56001::kA1) == 0x200000);
  rig.steps(1);
  CHECK(rig.value(Dsp56001::kA1) == 0x400000);
  rig.steps(1);
  CHECK(rig.value(Dsp56001::kA1) == 0x200000);
  CHECK(rig.value(Dsp56001::kA2) == 0);
}

TEST_CASE("DSP56001: -1 times -1 needs the extension bits", "[dsp56001]") {
  Rig rig{0x2000d0}; // mpy y0,x0,a
  rig.chip->set_register(Dsp56001::kX0, 0x800000);
  rig.chip->set_register(Dsp56001::kY0, 0x800000);
  rig.steps(1);
  CHECK(rig.value(Dsp56001::kA2) == 0);
  CHECK(rig.value(Dsp56001::kA1) == 0x800000);
  CHECK((rig.value(Dsp56001::kSr) & 0x20) != 0); // E
}

// A ring buffer's free space is worked out this way: the difference of two addresses, and the ring's size added when
// there was a borrow.
TEST_CASE("DSP56001: a borrow and a carry are seen by the next jump", "[dsp56001]") {
  Rig rig{0x200044,  // sub  x0,a
          0x0e0010,  // jcc  $10
          0x200060,  // add  x1,a
          0x0e8020}; // jcs  $20
  rig.chip->set_register(Dsp56001::kX0, 0x001ba8);
  rig.chip->set_register(Dsp56001::kX1, 0x001000);
  rig.set_accumulator(0, 0x00134f, 0);
  rig.steps(1);
  CHECK((rig.value(Dsp56001::kSr) & 0x09) == 0x09); // N and C
  rig.steps(1);
  CHECK(rig.chip->program_counter() == 2);
  rig.steps(1);
  CHECK(rig.value(Dsp56001::kA2) == 0);
  CHECK(rig.value(Dsp56001::kA1) == 0x0007a7);
  CHECK((rig.value(Dsp56001::kSr) & 0x09) == 0x01); // the sum went round through nothing
  rig.steps(1);
  CHECK(rig.chip->program_counter() == 0x20);
}

TEST_CASE("DSP56001: a sum past 56 bits overflows", "[dsp56001]") {
  Rig rig{0x200040,  // add  x0,a
          0x200045}; // cmp  x0,a
  rig.chip->set_register(Dsp56001::kX0, 0x7fffff);
  rig.set_accumulator(0x7f, 0xffffff, 0);
  rig.steps(1);
  CHECK(rig.value(Dsp56001::kA2) == 0x80);
  CHECK((rig.value(Dsp56001::kSr) & 0x43) == 0x42); // V and L, no C
  rig.steps(1);
  CHECK((rig.value(Dsp56001::kSr) & 0x43) == 0x42);
}

TEST_CASE("DSP56001: rounding goes to the even number from half way", "[dsp56001]") {
  Rig rig{0x200011, 0x200011, 0x200011}; // rnd a
  rig.set_accumulator(0, 0x000002, 0x800000);
  rig.steps(1);
  CHECK(rig.value(Dsp56001::kA1) == 2);
  rig.set_accumulator(0, 0x000003, 0x800000);
  rig.steps(1);
  CHECK(rig.value(Dsp56001::kA1) == 4);
  rig.set_accumulator(0, 0x000002, 0x800001);
  rig.steps(1);
  CHECK(rig.value(Dsp56001::kA1) == 3);
  CHECK(rig.value(Dsp56001::kA0) == 0);
}

TEST_CASE("DSP56001: an accumulator too large for the bus is limited", "[dsp56001]") {
  Rig rig{0x21c400, 0x21c400}; // move a,x0
  rig.set_accumulator(0x01, 0x234567, 0);
  rig.steps(1);
  CHECK(rig.value(Dsp56001::kX0) == 0x7fffff);
  CHECK((rig.value(Dsp56001::kSr) & 0x40) != 0); // L
  rig.set_accumulator(0xfe, 0x234567, 0);
  rig.steps(1);
  CHECK(rig.value(Dsp56001::kX0) == 0x800000);
}

TEST_CASE("DSP56001: 24 DIVs make a quotient", "[dsp56001]") {
  Rig rig{0x00feb9,  // andi #$fe,ccr
          0x0618a0,  // rep  #24
          0x018040}; // div  x0,a
  rig.set_accumulator(0, 0x200000, 0);
  rig.chip->set_register(Dsp56001::kX0, 0x400000);
  rig.steps(2 + 24);
  CHECK(rig.value(Dsp56001::kA0) == 0x400000);
  CHECK(rig.chip->program_counter() == 3);
}

TEST_CASE("DSP56001: DO and REP run their loops the right number of times", "[dsp56001]") {
  Rig rig{0x060480, 0x000003, // do #4,$0004
          0x0603a0,           // rep #3
          0x445800,           // move x0,x:(r0)+
          0x455900,           // move x1,x:(r1)+
          kNop};
  rig.steps(1 + 4 * (1 + 3));
  CHECK(rig.value(Dsp56001::kR0) == 12);
  CHECK(rig.chip->program_counter() == 4);
  CHECK((rig.value(Dsp56001::kSr) & 0x8000) == 0);
  CHECK(rig.value(Dsp56001::kSp) == 0);
  rig.steps(1);
  CHECK(rig.value(Dsp56001::kR0 + 1) == 1);
}

TEST_CASE("DSP56001: modulo and reverse-carry addressing", "[dsp56001]") {
  SECTION("a ring of four words") {
    Rig rig{0x44d800, 0x44d000}; // move x:(r0)+,x0 and x:(r0)-,x0
    rig.chip->set_register(Dsp56001::kM0, 3);
    rig.chip->set_register(Dsp56001::kR0, 0x13);
    rig.steps(1);
    CHECK(rig.value(Dsp56001::kR0) == 0x10);
    rig.steps(1);
    CHECK(rig.value(Dsp56001::kR0) == 0x13);
  }
  SECTION("the order of an eight-point transform") {
    Rig rig{0x44c800, 0x44c800, 0x44c800, 0x44c800, 0x44c800, 0x44c800, 0x44c800, 0x44c800}; // x:(r0)+n0,x0
    rig.chip->set_register(Dsp56001::kM0, 0);
    rig.chip->set_register(Dsp56001::kN0, 4);
    std::vector<std::uint32_t> order;
    for (int i = 0; i < 8; ++i) {
      order.push_back(rig.value(Dsp56001::kR0));
      rig.steps(1);
    }
    CHECK(order == std::vector<std::uint32_t>{0, 4, 2, 6, 1, 5, 3, 7});
    CHECK(rig.value(Dsp56001::kR0) == 0);
  }
}

TEST_CASE("DSP56001: a new address register is seen one instruction late", "[dsp56001]") {
  Rig rig{0x300500, 0x44e000, 0x45e000}; // move #5,r0; move x:(r0),x0; move x:(r0),x1
  rig.chip->poke(Space::kX, 0, 0x111111);
  rig.chip->poke(Space::kX, 5, 0x555555);
  rig.steps(3);
  CHECK(rig.value(Dsp56001::kX0) == 0x111111);
  CHECK(rig.value(Dsp56001::kX1) == 0x555555);
}

TEST_CASE("DSP56001: X, Y and P share the memory outside the chip", "[dsp56001]") {
  Rig rig{kNop};
  rig.chip->poke(Space::kP, 0x1234, 0xabcdef);
  CHECK(rig.chip->peek(Space::kY, 0x1234) == 0xabcdef);
  CHECK(rig.chip->peek(Space::kY, 0x5234) == 0xabcdef);
  rig.chip->poke(Space::kX, 0x0300, 0x123456);
  CHECK(rig.chip->peek(Space::kP, 0x4300) == 0x123456);
}

TEST_CASE("DSP56001: two uses of the outside memory take two clocks more", "[dsp56001]") {
  Rig rig{0xf09800, 0xf09800}; // move x:(r0)+,x0 y:(r4)+,y0
  rig.chip->set_register(Dsp56001::kR0, 0x10);
  rig.chip->set_register(Dsp56001::kR0 + 4, 0x10);
  CHECK(rig.chip->step() == 2);
  rig.chip->set_register(Dsp56001::kR0, 0x1000);
  rig.chip->set_register(Dsp56001::kR0 + 4, 0x1000);
  CHECK(rig.chip->step() == 4);
}

TEST_CASE("DSP56001: the host port loads a program and talks to it", "[dsp56001]") {
  auto chip = std::make_unique<Dsp56001>();
  // jclr #0,x:<<$ffe9,*; movep x:<<$ffeb,x0; movep x0,x:<<$ffeb; jmp 0
  for (const std::uint32_t word : {0x0aa980U, 0x000000U, 0x08442bU, 0x08c42bU, 0x0c0000U}) {
    send(*chip, word);
  }
  CHECK_FALSE(chip->running());
  chip->write_host(Dsp56001::kIcr, 0x08);
  REQUIRE(chip->running());
  CHECK(chip->register_value(Dsp56001::kR0) == 5);
  chip->run(1000);
  CHECK((chip->peek_host(Dsp56001::kIsr) & 0x01) == 0);

  chip->write_host(Dsp56001::kIcr, 0x09); // an interrupt when there is something to read
  send(*chip, 0x123456);
  CHECK_FALSE(chip->host_request());
  chip->run(100);
  CHECK(chip->host_request());
  CHECK(fetch(*chip) == 0x123456);
  CHECK_FALSE(chip->host_request());

  // A second word waits in the port while the first is unread.
  send(*chip, 0x000001);
  chip->run(100);
  send(*chip, 0x000002);
  chip->run(100);
  CHECK(fetch(*chip) == 1);
  CHECK(fetch(*chip) == 2);
}

TEST_CASE("DSP56001: host commands interrupt, fast and long", "[dsp56001]") {
  Rig rig{0x08f4bf, 0x000c00,            // movep #$000c00,x:<<$ffff: the host's interrupts at the highest level
          0x08f4a8, 0x000004,            // movep #$000004,x:<<$ffe8: commands interrupt
          0x00fcb8,                      // andi #$fc,mr
          0x0c0005};                     // jmp *
  rig.write(0x24, {0x380700, kNop});     // move #7,n0
  rig.write(0x26, {0x0d0040, kNop});     // jsr $40
  rig.write(0x40, {0x390900, 0x000004}); // move #9,n1; rti
  rig.chip->run(100);
  rig.chip->write_host(Dsp56001::kCvr, 0x92);
  rig.chip->run(100);
  CHECK((rig.chip->peek_host(Dsp56001::kCvr) & 0x80) == 0);
  CHECK(rig.value(Dsp56001::kN0) == 7);
  CHECK(rig.chip->program_counter() == 5);
  rig.chip->write_host(Dsp56001::kCvr, 0x93);
  rig.chip->run(100);
  CHECK(rig.value(Dsp56001::kN0 + 1) == 9);
  CHECK(rig.chip->program_counter() == 5);
  CHECK(rig.value(Dsp56001::kSp) == 0);
  CHECK((rig.value(Dsp56001::kSr) & 0x0300) == 0);
}

TEST_CASE("DSP56001: WAIT sleeps until an interrupt", "[dsp56001]") {
  Rig rig{0x08f4bf, 0x000c00, 0x08f4a8, 0x000004, 0x00fcb8,
          0x000086,            // wait
          0x3a0100, 0x0c0007}; // move #1,n2; jmp *
  rig.write(0x24, {0x380700, kNop});
  rig.chip->run(500);
  CHECK(rig.value(Dsp56001::kN0 + 2) == 0);
  rig.chip->write_host(Dsp56001::kCvr, 0x92);
  rig.chip->run(100);
  CHECK(rig.value(Dsp56001::kN0) == 7);
  CHECK(rig.value(Dsp56001::kN0 + 2) == 1);
}

TEST_CASE("DSP56001: the serial port sends and receives sixteen-bit words", "[dsp56001]") {
  Rig rig{0x08f4ac, 0x004000, // movep #$004000,x:<<$ffec: sixteen bits
          0x08f4ad, 0x003800, // movep #$003800,x:<<$ffed: both directions, network mode
          0x08c42f,           // movep x0,x:<<$ffef
          0x0aae87, 0x000005, // jclr #7,x:<<$ffee,*
          0x08452f,           // movep x:<<$ffef,x1
          0x0c0008};
  rig.chip->set_register(Dsp56001::kX0, 0x123400);
  rig.chip->run(100);
  rig.chip->transmit_frame_sync(true);
  CHECK(rig.chip->transmit() == 0x1234);
  rig.chip->receive_frame_sync(true);
  rig.chip->receive(0xfedc);
  rig.chip->run(100);
  CHECK(rig.value(Dsp56001::kX1) == 0xfedc00);
}

TEST_CASE("DSP56001: the state comes back", "[dsp56001]") {
  const std::initializer_list<std::uint32_t> program = {0x060080, 0x000003, // do #0 (65536 times)
                                                        0x44d800,           // move x:(r0)+,x0
                                                        0x2000d2,           // mac y0,x0,a
                                                        kNop};
  Rig rig{program};
  for (std::uint16_t i = 0; i < 0x100; ++i) {
    rig.chip->poke(Space::kX, i, i * 0x010203U);
  }
  rig.chip->set_register(Dsp56001::kY0, 0x123456);
  rig.chip->run(777);
  std::vector<std::byte> bytes;
  auto writer = vitrine::emu::StateArchive::writer(bytes);
  rig.chip->sync_state(writer);

  auto copy = std::make_unique<Dsp56001>();
  auto reader = vitrine::emu::StateArchive::reader(bytes);
  copy->sync_state(reader);
  reader.finish();
  rig.chip->run(5000);
  copy->run(5000);
  CHECK(copy->program_counter() == rig.chip->program_counter());
  for (int reg = 4; reg < 64; ++reg) {
    CHECK(copy->register_value(reg) == rig.value(reg));
  }
}

TEST_CASE("DSP56001: the disassembler", "[dsp56001]") {
  const auto text = [](std::uint32_t instruction, std::uint32_t following = 0) {
    int words = 0;
    return vitrine::devices::disassemble_dsp56001(0, instruction, following, words);
  };
  CHECK(text(0xf098d2) == "mac y0,x0,a x:(r0)+,x0 y:(r4)+,y0");
  CHECK(text(0x0aa980, 0x000000) == "jclr #0,x:<<$ffe9,$0000");
  CHECK(text(0x060480, 0x000003) == "do #4,$0004");
  CHECK(text(0x44f400, 0x123456) == "move #$123456,x0");
  CHECK(text(0x200013) == "clr a");
  CHECK(text(0x0d0040) == "jsr $0040");
  CHECK(text(0x08c42b) == "movep x0,x:<<$ffeb");
}

TEST_CASE("DSP56001 reset leaves the host at its power-on state", "[dsp56001]") {
  Dsp56001 chip;
  // RESET clears the processor mode and host bootstrap state: OMR is mode 2, PC 0 and the processor is stopped.
  CHECK(chip.program_counter() == 0);
  CHECK_FALSE(chip.running());
  CHECK(chip.register_value(Dsp56001::kSr) == 0);
  CHECK(chip.register_value(Dsp56001::kOmr) == 0x02);
  CHECK(chip.register_value(Dsp56001::kA2) == 0);
  CHECK(chip.register_value(Dsp56001::kB2) == 0);
  CHECK(chip.read_host(Dsp56001::kIcr) == 0);
  CHECK(chip.read_host(Dsp56001::kCvr) == 0x12);
  CHECK(chip.read_host(Dsp56001::kIsr) == 0x06);
  CHECK(chip.read_host(Dsp56001::kIvr) == 0x0f);
}

TEST_CASE("DSP56001 STOP stays stopped until RESET releases the pin", "[dsp56001]") {
  Rig rig{0x000087, kNop}; // stop
  rig.steps(1);
  rig.chip->run(100);
  CHECK(rig.chip->program_counter() == 1);

  // RESET releases STOP, but leaves the processor not running until the host starts it again.
  rig.chip->reset();
  CHECK_FALSE(rig.chip->running());
  rig.chip->set_running(true);
  rig.chip->run(100);
  CHECK(rig.chip->program_counter() == 1);
}

TEST_CASE("DSP56001 stack overflow is marked after the sixteenth push", "[dsp56001]") {
  Dsp56001 chip;
  for (int i = 0; i < 15; ++i) {
    chip.set_register(Dsp56001::kSsh, static_cast<std::uint32_t>(i + 1));
  }
  CHECK(chip.register_value(Dsp56001::kSp) == 15);
  chip.set_register(Dsp56001::kSsh, 16);
  // The DSP has 15 usable stack slots. The next push sets the stack-error bit while retaining slot 15's position.
  CHECK(chip.register_value(Dsp56001::kSp) == 0x10);
}

TEST_CASE("DSP56001 a state saved in a REP loop resumes the same repeat", "[dsp56001]") {
  Rig rig{0x0603a0, 0x445800, kNop}; // rep #3; move x0,x:(r0)+
  rig.chip->set_register(Dsp56001::kR0, 0);
  rig.chip->set_register(Dsp56001::kX0, 0x123456);
  rig.chip->run(101);

  std::vector<std::byte> bytes;
  auto writer = vitrine::emu::StateArchive::writer(bytes);
  rig.chip->sync_state(writer);
  auto copy = std::make_unique<Dsp56001>();
  auto reader = vitrine::emu::StateArchive::reader(bytes);
  copy->sync_state(reader);
  reader.finish();

  rig.chip->run(500);
  copy->run(500);
  CHECK(copy->program_counter() == rig.chip->program_counter());
  CHECK(copy->register_value(Dsp56001::kR0) == rig.value(Dsp56001::kR0));
  CHECK(copy->peek(Space::kX, 0) == rig.chip->peek(Space::kX, 0));
  CHECK(copy->peek(Space::kX, 1) == rig.chip->peek(Space::kX, 1));
  CHECK(copy->peek(Space::kX, 2) == rig.chip->peek(Space::kX, 2));
}
