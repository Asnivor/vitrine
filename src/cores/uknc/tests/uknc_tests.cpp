// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The UKNC: the channels between its processors, its timer and its picture by themselves, and with the ROM its start
// menu and keyboard, RT-11 and programs from disk, a cartridge, and states that replay.

#include "cores/shared/tests/test_machine.h"
#include "cores/uknc/channels.h"
#include "cores/uknc/display.h"
#include "cores/uknc/timer.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
using namespace vitrine::cores::uknc;
using cores::testing::TestMachine;

const std::filesystem::path kSoftware = cores::testing::kLocalData / "uknc";

constexpr std::uint16_t kInterrupts = 0100;
constexpr std::uint16_t kReady = 0200;

void put_word(std::vector<std::uint8_t>& plane, std::size_t address, int value) {
  plane[address] = static_cast<std::uint8_t>(value & 0xFF);
  plane[address + 1] = static_cast<std::uint8_t>((value >> 8) & 0xFF);
}

// The dots that aren't the paper's colour, which the picture's last line but a few has.
std::ptrdiff_t ink(TestMachine& machine) {
  const auto video = machine.session().core().video();
  const std::uint32_t paper = video.pixels[static_cast<std::ptrdiff_t>(video.height - 40) * video.pitch];
  std::ptrdiff_t dots = 0;
  for (int line = 0; line < video.height; ++line) {
    const auto* start = video.pixels + static_cast<std::ptrdiff_t>(line) * video.pitch;
    dots += video.width - std::count(start, start + video.width, paper);
  }
  return dots;
}

} // namespace

TEST_CASE("UKNC channels pass bytes and interrupt both processors", "[uknc]") {
  VectorRequests central;
  VectorRequests peripheral;
  Channels channels(central, peripheral);
  channels.reset_by_peripheral();
  channels.reset_by_central();
  CHECK_FALSE(central.any());
  CHECK(channels.sender_status() == 030);
  CHECK(channels.receiver_status() == 0);

  // the central processor sends on channel 1
  Channel& out = channels.to_peripheral(1);
  channels.write_receiver_status(2);
  Channels::write_status(out.sender, kInterrupts, false);
  CHECK(central.take() == 0464); // the sender is ready at once
  out.write(0x5A);
  CHECK(Channels::status(out.sender) == kInterrupts);
  CHECK(channels.receiver_status() == 022);
  CHECK(peripheral.take() == 0330);
  CHECK(out.read() == 0x5A);
  CHECK(channels.receiver_status() == 2);
  CHECK(Channels::status(out.sender) == (kInterrupts | kReady));
  CHECK(central.take() == 0464);

  // disabling an interrupt takes it back, and enabling it gives it again
  out.write(1);
  channels.write_receiver_status(0);
  CHECK_FALSE(peripheral.any());
  channels.write_receiver_status(2);
  CHECK(peripheral.take() == 0330);
  channels.write_receiver_status(0);
  channels.write_receiver_status(2);
  CHECK_FALSE(peripheral.any()); // it has been taken

  // the central processor's RESET is told to the other one if it asked
  channels.write_receiver_status(kInterrupts);
  channels.reset_by_central();
  CHECK(peripheral.take() == 0314);
}

TEST_CASE("UKNC vectored interrupts come in their order", "[uknc]") {
  VectorRequests requests;
  requests.raise(9, 0340);
  requests.raise(2, 0304);
  CHECK(requests.take() == 0304);
  CHECK(requests.take() == 0340);
  CHECK_FALSE(requests.any());
}

TEST_CASE("UKNC timer counts down, reloads and measures the tape", "[uknc]") {
  VectorRequests requests;
  Timer timer;
  timer.write_reload(5);
  timer.write_status(0103); // run, 4 us, interrupt
  int ticks = 0;
  while (!requests.any()) {
    timer.tick(requests);
    ++ticks;
  }
  CHECK(ticks == 10);
  CHECK(requests.take() == 0304);
  CHECK(timer.count() == 5);
  CHECK((timer.read_status() & 0200) != 0);
  CHECK(timer.read_count() == 5);
  CHECK((timer.read_status() & 0200) == 0);
  timer.tick(requests);
  timer.tick(requests);
  timer.tape_edge();
  CHECK_FALSE(timer.tick(requests)); // it stands until it is read
  CHECK(timer.read_count() == 4);
  CHECK(timer.count() == 5);
}

TEST_CASE("UKNC picture follows its list of lines", "[uknc]") {
  std::vector<std::uint8_t> plane0(0x10000);
  std::vector<std::uint8_t> planes12(0x20000);
  constexpr int kList = 0000270;
  constexpr int kPalette = 0001000;
  constexpr int kScale = 0001010;
  constexpr int kLoop = 0001020;
  constexpr int kDots = 0100000;
  // entry 1: a palette comes next; 2: then the scale and the cursor, which goes on; 3: the same line for ever
  put_word(plane0, kList, kDots);
  put_word(plane0, kList + 2, kPalette | 6);
  put_word(plane0, kPalette, 0x4320);     // colours 0 to 3: black, green, cyan, red
  put_word(plane0, kPalette + 2, 0x000F); // colour 4: bright white
  put_word(plane0, kPalette + 4, kDots);
  put_word(plane0, kPalette + 6, kScale | 2 | 1);
  put_word(plane0, kScale, 0x0209);     // the cursor: bright blue, a byte wide, at position 2 of single dots
  put_word(plane0, kScale + 2, 0x0017); // dots two wide, no dimming
  put_word(plane0, kScale + 4, kDots);
  put_word(plane0, kScale + 6, kLoop);
  put_word(plane0, kLoop, kDots);
  put_word(plane0, kLoop + 2, kLoop);
  plane0[kDots] = 0x01;           // dot 0 is colour 1
  planes12[2 * kDots] = 0x02;     // dot 1 colour 2
  planes12[2 * kDots + 1] = 0x04; // dot 2 colour 4

  Display display;
  display.start_frame();
  std::vector<std::uint32_t> line(Display::kWidth);
  for (int number = 0; number < 5; ++number) {
    display.line(plane0, planes12, true, line.data());
  }
  CHECK(line[0] == 0xFF008000);
  CHECK(line[1] == 0xFF008000);
  CHECK(line[2] == 0xFF008080);
  CHECK(line[4] == 0xFFFFFFFF);
  CHECK(line[6] == 0xFF000000);
  CHECK(line[15] == 0xFF000000);
  CHECK(line[16] == 0xFF0000FF); // the cursor covers the second byte
  CHECK(line[31] == 0xFF0000FF);
  CHECK(line[32] == 0xFF000000);
  CHECK(Display::rgb(0x2F) == 0xFFFFDFFF); // dimmed green
}

TEST_CASE("UKNC starts with its menu and its keyboard types (local)", "[uknc][local]") {
  TestMachine machine("uknc", "ms0511");
  CHECK(machine.session().core().refresh_rate().to_double() == Catch::Approx(15625.0 / 312));
  const auto video = machine.session().core().video();
  CHECK(video.width == 640);
  CHECK(video.height == 288);
  machine.run(250);
  CHECK(machine.lit_pixels() > 1000);
  cores::testing::check_controls(machine);
  const auto before = machine.lit_pixels();
  machine.press({"Key Setup"});
  machine.run(50);
  CHECK(machine.lit_pixels() != before);
}

TEST_CASE("UKNC starts RT-11 from a disk (local)", "[uknc][local]") {
  TestMachine machine("uknc", "ms0511");
  machine.insert_file("disk1", kSoftware / "disks/rt11a5.dsk");
  machine.run(250);
  machine.type("1\n");
  machine.run(1500);
  // RT-11 keeps the start of its resident monitor in location 54, and puts it at the top of the memory
  const int monitor = machine.peek(054) | (machine.peek(055) << 8);
  CHECK(monitor >= 0100000);
  CHECK(monitor < 0160000);
}

TEST_CASE("UKNC starts BASIC from a cartridge (local)", "[uknc][local]") {
  TestMachine machine("uknc", "ms0511");
  machine.insert_file("cartridge1", kSoftware / "cartridges/romctr_basic.bin");
  machine.run(250);
  machine.type("2\n");
  machine.run(500);
  const auto ram = machine.memory(0, 0x8000);
  CHECK(std::ranges::count(ram, std::uint8_t{0}) < 0x7000);
  const auto before = ink(machine);
  machine.type("PRINT 1\n");
  machine.run(50);
  CHECK(ink(machine) > before);
}

TEST_CASE("UKNC states replay the same (local)", "[uknc][local]") {
  TestMachine machine("uknc", "ms0511");
  machine.insert_file("disk1", kSoftware / "disks/rt11a5.dsk");
  cores::testing::check_replay(machine, 700, [](int frame) -> std::vector<std::string> {
    if (frame > 250 && frame < 255) {
      return {"Key 1"};
    }
    return frame > 260 && frame < 265 ? std::vector<std::string>{"Key Enter"} : std::vector<std::string>{};
  });
}
