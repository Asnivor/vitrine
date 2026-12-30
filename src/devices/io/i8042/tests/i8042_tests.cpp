// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/i8042/i8042.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <vector>

using vitrine::devices::AtKeyboard;
using vitrine::devices::I8042;

namespace {

using Bytes = std::vector<std::uint8_t>;

void wait(I8042& controller, int microseconds) {
  for (int i = 0; i < microseconds; i += 10) {
    controller.advance(10);
  }
}

// Everything that arrives in that time.
Bytes read_all(I8042& controller, int microseconds) {
  Bytes bytes;
  for (int i = 0; i < microseconds; i += 10) {
    controller.advance(10);
    if ((controller.read_status() & 1) != 0) {
      bytes.push_back(controller.read_data());
    }
  }
  return bytes;
}

void command(I8042& controller, std::uint8_t value) {
  controller.write_command(value);
  wait(controller, 30);
}

void data(I8042& controller, std::uint8_t value) {
  controller.write_data(value);
  wait(controller, 30);
}

// Tested and on, with the translation or without.
void start(I8042& controller, std::uint8_t command_byte) {
  command(controller, 0xAA);
  CHECK(read_all(controller, 20'000) == Bytes{0x55});
  command(controller, 0x60);
  data(controller, command_byte);
  CHECK(read_all(controller, 500'000) == Bytes{0xAA}); // the keyboard's own test
}

} // namespace

TEST_CASE("8042: the self-test, the command byte and the ports", "[devices][i8042]") {
  I8042 controller;
  controller.write_command(0xAA);
  CHECK((controller.read_status() & 0x0A) == 0x0A); // the input buffer is full, with a command
  wait(controller, 30);
  CHECK((controller.read_status() & 0x02) == 0);
  CHECK(read_all(controller, 20'000) == Bytes{0x55});

  command(controller, 0x60);
  data(controller, 0x54);
  CHECK(controller.command_byte() == 0x54);
  CHECK((controller.read_status() & 0x04) != 0); // the system flag
  command(controller, 0x20);
  CHECK(read_all(controller, 200) == Bytes{0x54});

  controller.set_input_port(0xF0);
  command(controller, 0xC0);
  CHECK(read_all(controller, 200) == Bytes{0xF0});
  command(controller, 0xAB);
  CHECK(read_all(controller, 200) == Bytes{0x00});
}

TEST_CASE("8042: A20 and the CPU's reset", "[devices][i8042]") {
  I8042 controller;
  CHECK(controller.a20());
  CHECK_FALSE(controller.take_reset());
  command(controller, 0xD1);
  data(controller, 0xDD);
  CHECK_FALSE(controller.a20());
  command(controller, 0xD0);
  CHECK((read_all(controller, 200).at(0) & 0x03) == 0x01);
  command(controller, 0xD1);
  data(controller, 0xDF);
  CHECK(controller.a20());
  command(controller, 0xFE);
  CHECK(controller.take_reset());
  CHECK_FALSE(controller.take_reset());
}

TEST_CASE("8042: scan codes come translated, with an interrupt for each", "[devices][i8042]") {
  I8042 controller;
  start(controller, 0x45);
  controller.keyboard().key(0x1C, true); // A
  wait(controller, 2'000);
  CHECK(controller.keyboard_interrupt());
  CHECK(controller.read_data() == 0x1E);
  CHECK_FALSE(controller.keyboard_interrupt());
  controller.keyboard().key(0x1C, false);
  CHECK(read_all(controller, 5'000) == Bytes{0x9E});
  controller.keyboard().key(0x83, true); // F7
  controller.keyboard().key(0x83, false);
  CHECK(read_all(controller, 5'000) == Bytes{0x41, 0xC1});

  SECTION("not while the keyboard is held off") {
    command(controller, 0xAD);
    controller.keyboard().key(0x1C, true);
    CHECK(read_all(controller, 5'000).empty());
    command(controller, 0xAE);
    CHECK(read_all(controller, 5'000) == Bytes{0x1E});
  }
  SECTION("nor with the lock on") {
    controller.set_input_port(0x3F);
    CHECK((controller.read_status() & 0x10) == 0);
    controller.keyboard().key(0x1C, true);
    CHECK(read_all(controller, 5'000).empty());
    data(controller, 0xEE); // but the keyboard still answers
    CHECK(read_all(controller, 5'000) == Bytes{0xEE});
  }
  SECTION("without the translation they are set 2's") {
    command(controller, 0x60);
    data(controller, 0x05);
    controller.keyboard().key(0x1C, true);
    controller.keyboard().key(0x1C, false);
    CHECK(read_all(controller, 5'000) == Bytes{0x1C, 0xF0, 0x1C});
  }
}

TEST_CASE("AT keyboard: commands", "[devices][i8042]") {
  I8042 controller;
  controller.replace_keyboard(AtKeyboard::Model::kEnhanced);
  start(controller, 0x45);
  data(controller, 0xED);
  CHECK(read_all(controller, 5'000) == Bytes{0xFA});
  data(controller, 0x02);
  CHECK(read_all(controller, 5'000) == Bytes{0xFA});
  CHECK(controller.keyboard().leds() == 2);

  data(controller, 0xF2);
  CHECK(read_all(controller, 5'000) == Bytes{0xFA, 0xAB, 0x41}); // the 83h goes through the translation as well
  data(controller, 0xF5);
  CHECK(read_all(controller, 5'000) == Bytes{0xFA});
  controller.keyboard().key(0x1C, true);
  CHECK(read_all(controller, 5'000).empty());
  controller.keyboard().key(0x1C, false);
  data(controller, 0xF4);
  CHECK(read_all(controller, 5'000) == Bytes{0xFA});
  data(controller, 0xFE); // again, please
  CHECK(read_all(controller, 5'000) == Bytes{0xFA});
  data(controller, 0xFF);
  CHECK(read_all(controller, 500'000) == Bytes{0xFA, 0xAA});
  CHECK(controller.keyboard().leds() == 0);
}

TEST_CASE("AT keyboard: a key that is held repeats", "[devices][i8042]") {
  I8042 controller;
  start(controller, 0x45);
  controller.keyboard().key(0x1C, true);
  CHECK(read_all(controller, 499'000).size() == 1);
  const auto repeats = read_all(controller, 1'000'000).size();
  CHECK(repeats >= 11);
  CHECK(repeats <= 12);
  data(controller, 0xF3);
  read_all(controller, 5'000);
  data(controller, 0x00); // 30 a second after a quarter of one
  read_all(controller, 100'000);
  const auto fast = read_all(controller, 1'000'000).size();
  CHECK(fast >= 29);
  CHECK(fast <= 31);
  controller.keyboard().key(0x1C, false);
  read_all(controller, 5'000);
  CHECK(read_all(controller, 1'000'000).empty());
}

TEST_CASE("AT keyboard: the enhanced keyboard's extra keys", "[devices][i8042]") {
  AtKeyboard keyboard;
  keyboard.advance(400'000);
  const auto sent = [&] {
    Bytes bytes;
    while (keyboard.has_byte()) {
      bytes.push_back(keyboard.take_byte());
    }
    return bytes;
  };
  CHECK(sent() == Bytes{0xAA});
  keyboard.key(0xE075, true); // up
  CHECK(sent() == Bytes{0xE0, 0x75});
  keyboard.key(0xE075, false);
  CHECK(sent() == Bytes{0xE0, 0xF0, 0x75});

  keyboard.key(0x12, true); // with Shift
  keyboard.key(0xE075, true);
  CHECK(sent() == Bytes{0x12, 0xE0, 0xF0, 0x12, 0xE0, 0x75});
  keyboard.key(0xE075, false);
  CHECK(sent() == Bytes{0xE0, 0xF0, 0x75, 0xE0, 0x12});
  keyboard.key(0x12, false);
  sent();

  keyboard.receive(0xED); // with Num Lock on
  keyboard.receive(0x02);
  sent();
  keyboard.key(0xE070, true);
  CHECK(sent() == Bytes{0xE0, 0x12, 0xE0, 0x70});
  keyboard.key(0xE070, false);
  CHECK(sent() == Bytes{0xE0, 0xF0, 0x70, 0xE0, 0xF0, 0x12});

  keyboard.key(AtKeyboard::kPause, true);
  CHECK(sent() == Bytes{0xE1, 0x14, 0x77, 0xF0, 0x14, 0xF0, 0x77});
  keyboard.key(AtKeyboard::kPause, false);
  CHECK(sent().empty());
  keyboard.key(AtKeyboard::kPrintScreen, true);
  CHECK(sent() == Bytes{0xE0, 0x12, 0xE0, 0x7C});
}

TEST_CASE("8042: the PS/2's second port", "[devices][i8042]") {
  I8042 controller(I8042::Kind::kPs2);
  start(controller, 0x47);
  std::uint8_t value = 0;
  CHECK_FALSE(controller.take_auxiliary(value));
  command(controller, 0xD4);
  data(controller, 0xF4);
  REQUIRE(controller.take_auxiliary(value));
  CHECK(value == 0xF4);
  REQUIRE(controller.auxiliary_ready());
  controller.send_auxiliary(0xFA);
  wait(controller, 2'000);
  CHECK(controller.mouse_interrupt());
  CHECK_FALSE(controller.keyboard_interrupt());
  CHECK((controller.read_status() & 0x21) == 0x21);
  CHECK(controller.read_data() == 0xFA);
  CHECK_FALSE(controller.mouse_interrupt());
}

TEST_CASE("8042: a state saved between a key's bytes goes on the same", "[devices][i8042]") {
  I8042 first;
  start(first, 0x45);
  first.keyboard().key(0x1C, true);
  first.keyboard().key(0x1C, false);
  read_all(first, 1'500);
  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  first.sync_state(writer);
  I8042 second;
  auto reader = vitrine::emu::StateArchive::reader(state);
  second.sync_state(reader);
  const Bytes expected = read_all(first, 10'000);
  CHECK(expected == Bytes{0x9E});
  CHECK(read_all(second, 10'000) == expected);
}

TEST_CASE("8042: reset values and the reset status bits", "[devices][i8042]") {
  I8042 controller;

  // Reset leaves the command byte at 30h, the input and output buffers empty,
  // and bit 4 of the status set because the AT input port's lock switch is high.
  CHECK(controller.command_byte() == 0x30);
  CHECK(controller.output_port() == 0xCF);
  CHECK(controller.read_status() == 0x10);
  CHECK(controller.read_status() == 0x10);
  CHECK_FALSE(controller.keyboard_interrupt());
  CHECK_FALSE(controller.mouse_interrupt());
  CHECK(controller.a20());
  CHECK_FALSE(controller.take_reset());
}

TEST_CASE("8042: controller RAM wraps into the low five register bits", "[devices][i8042]") {
  I8042 controller;

  command(controller, 0x7F);
  data(controller, 0xA5);
  command(controller, 0x20);
  CHECK(read_all(controller, 200) == Bytes{0x30});

  command(controller, 0x3F);
  CHECK(read_all(controller, 200) == Bytes{0xA5});

  command(controller, 0x60);
  data(controller, 0xC3);
  command(controller, 0x20);
  CHECK(read_all(controller, 200) == Bytes{0xC3});
}

TEST_CASE("8042: PS/2 auxiliary data use mouse status and interrupt", "[devices][i8042]") {
  I8042 controller(I8042::Kind::kPs2);

  // Bit 1 enables the mouse interrupt.  D3h injects a byte from the auxiliary output.
  command(controller, 0x60);
  data(controller, 0x33);
  command(controller, 0xD3);
  data(controller, 0xFA);
  CHECK(controller.mouse_interrupt());
  CHECK_FALSE(controller.keyboard_interrupt());
  CHECK((controller.read_status() & 0x21) == 0x21);
  CHECK(controller.read_data() == 0xFA);
  CHECK_FALSE(controller.mouse_interrupt());
}

TEST_CASE("8042: reset-pulse commands distinguish even and odd values", "[devices][i8042]") {
  I8042 controller;

  // F0h through FFh pulse low output-port bits; only a cleared bit 0 gives a CPU reset.
  command(controller, 0xFF);
  CHECK_FALSE(controller.take_reset());
  command(controller, 0xFE);
  CHECK(controller.take_reset());
  CHECK_FALSE(controller.take_reset());
}
