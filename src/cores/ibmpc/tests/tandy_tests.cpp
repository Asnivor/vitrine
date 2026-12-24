// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Tandy 1000 TX, TL and SL/2: the two with an 80286, and the display, ROM and converter of the later ones.

#include "cores/ibmpc/jr_video.h"
#include "cores/ibmpc/keyboard.h"
#include "cores/ibmpc/tests/machine_bench.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace vitrine::cores::ibmpc {
namespace {

using namespace ibmpc_tests;

std::vector<int> sent_codes(Keyboard& keyboard, const emu::InputFrame& input, std::int64_t& time) {
  keyboard.update(input);
  std::vector<int> codes;
  const std::int64_t end = time + kTicksPerSecond / 10;
  while (time < end) {
    time += 10 * kMicrosecond;
    if (keyboard.next_event() <= time) {
      if (const int code = keyboard.receive(time); code >= 0) {
        codes.push_back(code);
        keyboard.set_ready(true, time);
      }
    }
  }
  return codes;
}

} // namespace

TEST_CASE("The later Tandys show 640 dots of sixteen colours from 64 KB", "[ibmpc][tandy]") {
  const std::vector<std::uint8_t> font(0x4000, 0xF0);
  std::vector<std::uint8_t> memory(0x20000);
  JrVideo video(JrVideo::Kind::kTandyE, JrVideo::Output::kRgb, font, memory);
  // As the TL's BIOS sets its mode 0Eh, from the second 64 KB.
  constexpr std::array<int, 14> kTiming{0x71, 0x50, 0x5A, 0xFE, 0xFF, 0x06, 0xC8, 0xE2, 0, 0, 0x20, 0, 0, 0};
  for (std::size_t i = 0; i < kTiming.size(); ++i) {
    video.write_port(4, static_cast<std::uint8_t>(i));
    video.write_port(5, static_cast<std::uint8_t>(kTiming[i]));
  }
  const auto gate_array = [&](int index, int value) {
    video.write_port(0x0A, static_cast<std::uint8_t>(index));
    video.write_port(0x0E, static_cast<std::uint8_t>(value));
  };
  video.write_port(0x08, 0x1B);
  video.write_port(0x09, 0);
  video.write_port(0x0F, 0x24);
  gate_array(1, 0x0F);
  gate_array(2, 1);
  gate_array(3, 0x10);
  gate_array(5, 1);
  CHECK_FALSE(video.wide_window());
  gate_array(8, 2);
  REQUIRE(video.wide_window());
  CHECK(video.wide_window_address(0xA0123) == 0x10123);
  memory[0x10000] = 0x24;
  memory[0x10000 + 319] = 0x4F;
  memory[0x10000 + 320] = 0x40;
  memory[0x10000 + 199 * 320] = 0x22;
  video.run_to(912LL * 262 * kDotTicks * 4);

  const auto view = video.video();
  constexpr std::uint32_t kBorder = 0xFF0000AA;
  constexpr std::uint32_t kGreen = 0xFF00AA00;
  constexpr std::uint32_t kRed = 0xFFAA0000;
  int top = 0;
  while (std::ranges::all_of(view.row(top), [&](std::uint32_t color) { return color == kBorder; })) {
    ++top;
  }
  const auto first = view.row(top);
  const auto left = std::ranges::find_if(first, [&](std::uint32_t color) { return color != kBorder; }) - first.begin();
  CHECK(first[static_cast<std::size_t>(left)] == kGreen);
  CHECK(first[static_cast<std::size_t>(left + 1)] == kRed);
  CHECK(first[static_cast<std::size_t>(left + 638)] == kRed);
  CHECK(first[static_cast<std::size_t>(left + 639)] == 0xFFFFFFFF);
  CHECK(view.row(top + 1)[static_cast<std::size_t>(left)] == kRed);
  CHECK(view.row(top + 199)[static_cast<std::size_t>(left)] == kGreen);
}

TEST_CASE("The enhanced keyboard's later keys send more than one code", "[ibmpc][tandy]") {
  emu::ControllerDefinition controller("Test");
  Keyboard keyboard(controller, KeyboardKind::kEnhanced101, false);
  std::int64_t time = 0;
  keyboard.reset(time);
  emu::InputFrame input(controller);
  const auto press = [&](const char* key, bool down) {
    input.set_pressed(*controller.find_button(key), down);
    return sent_codes(keyboard, input, time);
  };
  CHECK(press("Key A", true) == std::vector<int>{0x1E});
  CHECK(press("Key A", false) == std::vector<int>{0x9E});
  CHECK(press("Key Left", true) == std::vector<int>{0xE0, 0x4B});
  CHECK(press("Key Left", false) == std::vector<int>{0xE0, 0xCB});
  CHECK(press("Key Print Screen", true) == std::vector<int>{0xE0, 0x2A, 0xE0, 0x37});
  CHECK(press("Key Print Screen", false) == std::vector<int>{0xE0, 0xB7, 0xE0, 0xAA});
  CHECK(press("Key Pause", true) == std::vector<int>{0xE1, 0x1D, 0x45, 0xE1, 0x9D, 0xC5});
  CHECK(press("Key Pause", false).empty());
}

TEST_CASE("The Tandy 1000 TX, TL and SL/2 start DOS and answer a typed line (local)", "[ibmpc][tandy]") {
  if (!std::filesystem::exists(kDisks / "t1000/msdos32tx.zip")) {
    SKIP("Local Tandy DOS unavailable");
  }
  int tried = 0;
  for (const char* model : {"1000tx", "1000tl", "1000sl2"}) {
    const std::string name = std::string("ibmpc.") + model;
    if (!options().firmware(name + "-bios") && !options().firmware(name + "-rom-even")) {
      continue;
    }
    ++tried;
    CAPTURE(model);
    auto session = make({{"model", model}});
    REQUIRE(insert(*session, 0, "t1000/msdos32tx.zip", "tandy_1000"));
    const bool asked = run_until(*session, "Enter new date", 5000);
    INFO(screen(*session, 80));
    REQUIRE(asked);
    type(*session, "\n\n");
    REQUIRE(run_until(*session, "A>", 900));
    type(*session, "CHKDSK\n");
    const bool counted = run_until(*session, "total memory", 1200);
    INFO(screen(*session, 80));
    CHECK(counted);
  }
  if (tried == 0) {
    SKIP("Local Tandy ROMs unavailable");
  }
}

} // namespace vitrine::cores::ibmpc
