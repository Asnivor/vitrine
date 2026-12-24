// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Epson PX-8: its two other processors' commands, the drives that take messages, and the machine starting its ROMs.

#include "cores/px8/slave.h"
#include "cores/shared/epson_drives.h"
#include "cores/shared/epson_keyboard.h"
#include "cores/shared/epson_sub_cpu.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/tests/test_machine.h"
#include "emu/controller.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using cores::EpsonDrives;
using cores::EpsonSubCpu;
using cores::px8::Slave;
using cores::testing::TestMachine;

constexpr int kClockHz = 2'457'600;
constexpr std::size_t kDiskBytes = 40 * 2 * 16 * 256;

struct SlaveBench {
  cores::ParallelPrinter printer;
  Slave slave{4, kClockHz, printer};
  std::int64_t now = 0;

  SlaveBench() {
    slave.set_font(std::vector<std::uint8_t>(2048, 0x15));
    slave.power_on();
  }

  // Sends a command and gives back all that it answers.
  std::vector<std::uint8_t> ask(std::initializer_list<int> message) {
    bool first = true;
    for (const int byte : message) {
      if (first) {
        slave.write_command(static_cast<std::uint8_t>(byte), now);
      } else {
        slave.write_data(static_cast<std::uint8_t>(byte), now);
      }
      first = false;
    }
    return answer();
  }
  std::vector<std::uint8_t> answer() {
    constexpr std::int64_t kSoon = kClockHz * 4LL;
    now += kSoon;
    std::vector<std::uint8_t> out;
    while (slave.status(now) != 0) {
      out.push_back(slave.read_data(now));
    }
    return out;
  }
};

using Bytes = std::vector<std::uint8_t>;

} // namespace

TEST_CASE("PX-8: the second processor answers once a command has its parameters", "[px8]") {
  SlaveBench bench;
  CHECK(bench.ask({0x00, 0x80}).empty()); // one byte of the address is missing
  CHECK(bench.ask({0x01, 0x80, 0x10, 0x5A, 0x00}) == Bytes{0});
  CHECK(bench.ask({0x00, 0x80, 0x10}) == Bytes{0, 0x5A});
  CHECK(bench.ask({0xEE}) == Bytes{2});
  // the return code is marked, what follows isn't
  bench.slave.write_command(0x17, bench.now);
  CHECK(bench.slave.status(bench.now) == 0x0A);
  static_cast<void>(bench.slave.read_data(bench.now));
  CHECK(bench.slave.status(bench.now) == 0x02);
}

TEST_CASE("PX-8: text, points and lines are on the display", "[px8]") {
  SlaveBench bench;
  std::vector<std::uint32_t> pixels(static_cast<std::size_t>(cores::px8::kLcdWidth) * cores::px8::kLcdHeight);
  const auto lit = [&] {
    std::fill(pixels.begin(), pixels.end(), 0U);
    bench.slave.draw(pixels.data(), cores::px8::kLcdWidth, 1U, false);
    return std::count(pixels.begin(), pixels.end(), 1U);
  };
  CHECK(bench.ask({0x12, 1}) == Bytes{0});
  CHECK(lit() == 80 * 8 * 8 * 3); // every character of this font has three dots to a line

  CHECK(bench.ask({0x12, 0}) == Bytes{0});
  CHECK(lit() == 0);
  CHECK(bench.ask({0x27, 0, 100, 5, 2}) == Bytes{0});
  CHECK(bench.ask({0x28, 0, 100, 5}) == Bytes{0, 1});
  CHECK(bench.ask({0x27, 0, 100, 64, 2}) == Bytes{11});
  // a dotted line over 480 dots
  CHECK(bench.ask({0x29, 0, 0, 0, 10, 0x01, 0xDF, 0, 10, 0xAA, 0xAA, 2}) == Bytes{0});
  CHECK(lit() == 241);
  // moved down a line, over itself
  CHECK(bench.ask({0x26, 0, 10, 60, 2, 0, 11}) == Bytes{0});
  CHECK(bench.ask({0x28, 0, 0, 11}) == Bytes{0, 1});
  // two lines of dots filled, and nothing left of them after the change to the graphics
  CHECK(bench.ask({0x1A, 0, 0xFF, 20, 2}) == Bytes{0});
  CHECK(lit() == 1 + 2 * 240 + 2 * 480);
  CHECK(bench.ask({0x12, 0}) == Bytes{0});
  CHECK(lit() == 0);
  CHECK(bench.ask({0x27, 0, 100, 5, 2}) == Bytes{0});
  CHECK(bench.ask({0x11, 0}) == Bytes{0});
  CHECK(lit() == 0);
}

TEST_CASE("PX-8: ROM capsules, the printer and a tone", "[px8]") {
  SlaveBench bench;
  CHECK(bench.ask({0x71, 0, 0x00, 0x00, 2}) == Bytes{0, 0xFF, 0xFF});
  bench.slave.capsule(1).assign(Slave::kCapsuleSpace, 0);
  bench.slave.capsule(1)[1] = 0x37;
  CHECK(bench.ask({0x71, 0, 0x80, 0x00, 2}) == Bytes{0, 0x00, 0x37});

  bench.printer.begin_frame();
  CHECK(bench.ask({0x63, 'A'}) == Bytes{0});
  REQUIRE(bench.printer.printed().size() == 1);
  CHECK(bench.printer.printed()[0] == 'A');

  // a tone's answer comes at its end
  bench.slave.write_command(0x73, bench.now);
  for (const std::uint8_t byte : {0x02, 0xBA, 0x02}) {
    bench.slave.write_data(byte, bench.now);
  }
  CHECK(bench.slave.status(bench.now + kClockHz / 10) == 0);
  CHECK(bench.slave.status(bench.now + kClockHz / 5) != 0);
}

TEST_CASE("PX-8: messages to the disk drives read and write records", "[px8]") {
  SlaveBench bench;
  const Bytes reset{0, 0, 1, 0x22, 0x31, 0x0D, 0, 0};
  CHECK(bench.ask({0x64, 1, 0, 0x31, 0x22, 0x0D, 0, 0}) == Bytes{61}); // nothing on the line

  EpsonDrives drives(kClockHz);
  cores::SlotBay bay;
  drives.attach(bay);
  bench.slave.attach(&drives);
  CHECK(bench.ask({0x64, 1, 0, 0x31, 0x22, 0x0D, 0, 0}) == reset);
  CHECK(bench.ask({0x64, 1, 0, 0x32, 0x22, 0x0D, 0, 0}) == Bytes{61}); // the second unit isn't there

  Bytes image(kDiskBytes, 0xE5);
  // drive 1, track 4, record 34: the second side's first sector, its second half
  constexpr std::size_t kPlace = (4 * 2 + 1) * 16 * 256 + 128;
  std::fill_n(image.begin() + kPlace, 128, std::uint8_t{0x42});
  bay.insert(0, image, "a.img");
  const auto read = bench.ask({0x64, 1, 0, 0x31, 0x22, 0x77, 2, 1, 4, 34});
  REQUIRE(read.size() == 7 + 129);
  CHECK(read[6] == 128);
  CHECK(read[7] == 0x42);
  CHECK(read[7 + 127] == 0x42);
  CHECK(read.back() == 0);
  CHECK(bench.ask({0x64, 1, 0, 0x31, 0x22, 0x77, 2, 2, 4, 34}).back() == 0xFC); // drive 2 is empty

  bench.slave.write_command(0x64, bench.now);
  for (const int byte : {1, 0, 0x31, 0x22, 0x78, 0x83, 1, 4, 34, 0}) {
    bench.slave.write_data(static_cast<std::uint8_t>(byte), bench.now);
  }
  for (int i = 0; i < 128; ++i) {
    bench.slave.write_data(0x99, bench.now);
  }
  CHECK(bench.answer().back() == 0);
  const auto again = bench.ask({0x64, 1, 0, 0x31, 0x22, 0x77, 2, 1, 4, 34});
  CHECK(again[7] == 0x99);
  CHECK(bench.ask({0x64, 1, 0, 0x31, 0x22, 0x77, 2, 1, 4, 33})[7] == 0xE5); // its other half as it was
}

TEST_CASE("PX-8: the sub-processor has the clock, the status and the keys", "[px8]") {
  emu::ControllerDefinition controller("PX-8");
  cores::MatrixKeyboard keyboard(controller, cores::epson_keyboard_rows(false));
  EpsonSubCpu sub(EpsonSubCpu::Model::PX8, kClockHz);
  CHECK_FALSE(sub.power_on("1984-02-30 23:59:58"));
  REQUIRE(sub.power_on("1984-02-28 23:59:58"));
  CHECK(sub.exchange(0x02) == 0xC9); // the first start, the switch on
  CHECK(sub.exchange(0x02) == 0xBF);

  // three seconds: past midnight in a leap year
  for (std::int64_t now = 0; now <= 3LL * kClockHz + 100; now += 32) {
    sub.run_to(now, keyboard);
  }
  Bytes time{sub.exchange(0x07)};
  for (int i = 0; i < 7; ++i) {
    time.push_back(sub.exchange(0));
  }
  CHECK(time == Bytes{8, 4, 0x02, 0x29, 0, 0, 1, 3}); // a Wednesday

  sub.switch_off();
  CHECK(sub.interrupt());
  CHECK(sub.exchange(0x02) == 0xC0);
  static_cast<void>(sub.exchange(0x01));
  CHECK(sub.take_power_off());
  sub.main_reset(true);
  CHECK(sub.exchange(0x02) == 0xC1);
}

TEST_CASE("PX-8: both ROMs start and take keys, and the switch keeps the memory", "[px8][local]") {
  for (const char* rom : {"840528", "830913"}) {
    DYNAMIC_SECTION(rom) {
      TestMachine machine("px8", "PX8", {{"rom", std::string(rom)}});
      machine.run(600);
      CHECK(machine.lit_pixels() > 200);
      CHECK_FALSE(machine.session().core().counters().is_lag);
      machine.press({"On/Off"}, 6, 200);
      CHECK(machine.lit_pixels() == 0);
      machine.press({"On/Off"}, 6, 400);
      CHECK(machine.lit_pixels() > 200);
    }
  }
}

TEST_CASE("PX-8: a run repeats from a saved state", "[px8][local]") {
  TestMachine machine("px8", "PX8", {{"drives", std::string("tf20")}});
  cores::testing::check_controls(machine);
  cores::testing::check_replay(machine, 900, [](int frame) -> std::vector<std::string> {
    return frame % 10 < 5 ? std::vector<std::string>{"Key Return"} : std::vector<std::string>{};
  });
}
