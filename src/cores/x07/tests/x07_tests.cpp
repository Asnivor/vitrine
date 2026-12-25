// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Canon X-07: what its second processor does with commands and keys, the serial unit hearing its own tones, and the
// machine starting BASIC and loading a tape.

#include "cores/shared/calendar.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/tests/test_machine.h"
#include "cores/x07/keyboard.h"
#include "cores/x07/serial_unit.h"
#include "cores/x07/t6834.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::testing::TestMachine;
using cores::x07::SerialUnit;
using cores::x07::T6834;

constexpr int kClockHz = 3'840'000;
using Bytes = std::vector<std::uint8_t>;

struct SubBench {
  Bytes font = Bytes(cores::x07::kFontSize, 0xA8); // three dots to a character's line
  T6834 sub{font, kClockHz};
  emu::ControllerDefinition controller{"X-07"};
  cores::MatrixKeyboard keyboard{controller, cores::x07::keyboard_rows()};
  std::int64_t now = 0;

  SubBench() { sub.power_on(*cores::Calendar::from_text("1984-02-29 23:59:58")); }

  Bytes take() {
    Bytes out;
    while (sub.has_byte()) {
      out.push_back(sub.byte());
      sub.taken();
    }
    return out;
  }
  Bytes ask(std::initializer_list<std::uint8_t> command) {
    for (const std::uint8_t byte : command) {
      sub.write(byte);
    }
    return take();
  }
  void run(int hundredths) {
    for (int count = 0; count < hundredths; ++count) {
      now += kClockHz / 100;
      sub.run_to(now, keyboard);
    }
  }
  void press(std::initializer_list<const char*> controls, int hundredths) {
    emu::InputFrame input(controller);
    for (const char* control : controls) {
      input.set_pressed(*controller.find_button(control), true);
    }
    keyboard.sample(input);
    run(hundredths);
    keyboard.sample(emu::InputFrame(controller));
    run(2);
  }
};

} // namespace

TEST_CASE("X-07: the second processor's clock, memory and display", "[x07]") {
  SubBench bench;
  bench.run(1);
  CHECK(bench.ask({0x01}) == Bytes{0x07, 0xC0, 2, 29, 0xF0, 23, 59, 58}); // a Wednesday
  bench.run(300);
  CHECK(bench.ask({0x01}) == Bytes{0x07, 0xC0, 3, 1, 0xF8, 0, 0, 1});
  CHECK(bench.ask({0x8B}) == Bytes{4}); // bit 7 says that nothing follows

  CHECK(bench.ask({0x06, 0x5A, 0xF0, 0x07}).empty());
  CHECK(bench.ask({0x05, 0xF0, 0x07}) == Bytes{0x5A});

  bench.ask({0x14, 0, 0, 119, 31});
  CHECK(bench.ask({0x10, 0, 0}) == Bytes{0xFF});
  CHECK(bench.ask({0x10, 119, 31}) == Bytes{0xFF});
  CHECK(bench.ask({0x10, 119, 0}) == Bytes{0});
  bench.ask({0x2E});
  bench.ask({0x24, 1, 1, 'A'});
  CHECK(bench.ask({0x05, 0x80, 0xE0}) == Bytes{0x02}); // the row of dots 8, from column 0: a character is 6 wide
  std::vector<std::uint32_t> pixels(static_cast<std::size_t>(cores::x07::kLcdWidth) * cores::x07::kLcdHeight);
  bench.sub.draw(pixels.data(), cores::x07::kLcdWidth, 1U);
  CHECK(std::ranges::count(pixels, 1U) == 3 * 8);
}

TEST_CASE("X-07: the second processor gives keys, texts and events", "[x07]") {
  SubBench bench;
  bench.press({"Key A"}, 3);
  CHECK(bench.take().empty()); // the keyboard isn't on yet
  bench.ask({0x3B});
  bench.press({"Key A"}, 3);
  bench.press({"Key Shift", "Key A"}, 3);
  bench.press({"Key Num", "Key J"}, 3);
  CHECK(bench.take() == Bytes{'A', 'a', '1'});
  bench.press({"Key F5"}, 3);
  CHECK(bench.take() == Bytes{'R', 'U', 'N', 0x0D});

  bench.press({"Key B"}, 100); // held, first without and then with repeating
  CHECK(bench.take().size() == 1);
  bench.ask({0x32});
  bench.press({"Key B"}, 100);
  CHECK(bench.take().size() > 3);

  bench.press({"Key Off"}, 3);
  REQUIRE(bench.sub.has_byte());
  CHECK(bench.sub.kind() == T6834::Kind::Event);
  CHECK(bench.take() == Bytes{0x04});
  bench.ask({0x23});
  CHECK(bench.sub.take_power_off());
  CHECK_FALSE(bench.sub.take_power_off());
}

TEST_CASE("X-07: the serial unit hears the tones it makes", "[x07]") {
  constexpr std::uint8_t kSendReady = 0x01;
  constexpr int kStep = 20;
  constexpr std::int64_t kByte = kClockHz / 1200 * 12;
  for (const bool inverted : {false, true}) {
    SerialUnit unit;
    unit.reset(0);
    unit.set_speed(320, true);
    unit.write_command(0x05); // sends and receives
    Bytes heard;
    std::size_t sent = 0;
    const Bytes text{0x00, 0x55, 0xFF, 0xD3};
    for (std::int64_t now = 0; now < 8 * kByte; now += kStep) {
      if (now > kByte && sent < text.size() && (unit.status() & kSendReady) != 0) {
        unit.write_data(text[sent++]);
        unit.send();
      }
      unit.run_to(now, unit.output() != inverted);
      if (unit.received()) {
        heard.push_back(unit.data());
        unit.taken();
      }
    }
    CHECK(heard == text);
    CHECK(unit.status() == 0x05); // all sent, and without an error
  }
}

TEST_CASE("X-07: BASIC starts, and the switch keeps a program", "[x07][local]") {
  TestMachine machine("x07", "X07");
  machine.run(200);
  CHECK(machine.lit_pixels() > 100);
  machine.press({"Key Off"}, 6, 100);
  CHECK(machine.lit_pixels() == 0);
  machine.press({"Key On/Break"}, 6, 200);
  CHECK(machine.lit_pixels() > 5);
}

TEST_CASE("X-07: a run repeats from a saved state", "[x07][local]") {
  TestMachine machine("x07", "X07");
  cores::testing::check_controls(machine);
  cores::testing::check_replay(machine, 600, [](int frame) -> std::vector<std::string> {
    return frame % 10 < 5 ? std::vector<std::string>{"Key 1"} : std::vector<std::string>{};
  });
}
