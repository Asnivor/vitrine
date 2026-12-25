// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Macintosh Portable and the PowerBook 100: they need the local ROMs and disks.

#include "cores/mac/tests/mac_user.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstdlib>

namespace vitrine::cores {
namespace {

using namespace mac_tests;

const char* const kSystem608 = "hdflop/sys608/System Startup.img"; // 1.44 MB
constexpr int kStart = 6000; // frames, the memory test and the start from a floppy with time to spare
constexpr std::uint32_t kMemTop = 0x108;
constexpr std::uint32_t kTicks = 0x16a;
constexpr std::uint32_t kTime = 0x20c;

std::uint32_t address(const User& user, std::uint32_t at) {
  return (static_cast<std::uint32_t>(user.word(at) & 0xffff) << 16) |
         static_cast<std::uint32_t>(user.word(at + 2) & 0xffff);
}

} // namespace

TEST_CASE("Macintosh Portable and PowerBook 100: they start to the Finder and repeat themselves from a state (local)",
          "[mac]") {
  const std::string model = GENERATE("portable", "pb100");
  CAPTURE(model);
  auto session = make_session(model);
  session->insert_media(kDriveA, local_file(kSystem608), "system.img");
  User user(*session);
  REQUIRE(user.wait_for("Finder", kStart));
  const auto video = session->core().video();
  CHECK(video.width == 640);
  CHECK(video.height == 400);
  user.point_at(video.width - 42, 40); // the disk, whose name is then changed
  user.click();
  user.wait(60);
  const auto state = session->save_state();
  const auto rename = [&] {
    user.type("Vitrine 42");
    user.press("Key Return");
    user.wait(400);
    return session->digest();
  };
  const auto expected = rename();
  CHECK(session->core().service<emu::MediaBay>()->written(kDriveA, 0));
  session->load_state(state);
  CHECK(rename() == expected);
}

TEST_CASE("Macintosh Portable and PowerBook 100: the memory is found, and the time goes on (local)", "[mac]") {
  struct Case {
    const char* model;
    const char* key;
    const char* megabytes;
    std::uint32_t size;
  };
  const Case machine = GENERATE(Case{"portable", "ram_portable", "1", 1}, Case{"portable", "ram_portable", "9", 9},
                                Case{"pb100", "ram_pb100", "2", 2}, Case{"pb100", "ram_pb100", "8", 8});
  CAPTURE(machine.model, machine.megabytes);
  auto session = make_session(machine.model, {{machine.key, machine.megabytes}});
  User user(*session);
  user.wait(3000); // to the question mark
  CHECK(address(user, kMemTop) == machine.size << 20);
  const std::uint32_t ticks = address(user, kTicks);
  const std::uint32_t seconds = address(user, kTime);
  user.wait(600);
  CHECK(address(user, kTicks) - ticks >= 599);
  CHECK(address(user, kTicks) - ticks <= 601);
  CHECK(address(user, kTime) - seconds >= 9);
  CHECK(address(user, kTime) - seconds <= 11);
  const auto kept = session->core().service<emu::SaveRam>()->save_ram();
  CHECK(kept.size() == 192);
  CHECK(std::ranges::any_of(kept, [](std::uint8_t byte) { return byte != 0; }));
}

TEST_CASE("Macintosh Portable and PowerBook 100: they sleep, and a key wakes them with the right time (local)",
          "[mac]") {
  struct Case {
    const char* model;
    const char* system;
    int sleep_button; // where the Finder's question has it, from the left
  };
  const Case machine =
      GENERATE(Case{"portable", "hdflop/sys70/Disk Tools.img", 168}, Case{"pb100", "hdflop/sys71/Disk Tools.img", 438});
  CAPTURE(machine.model);
  auto session = make_session(machine.model);
  session->insert_media(kDriveA, local_file(machine.system), "system.img");
  User user(*session);
  REQUIRE(user.wait_for("Finder", kStart));
  const auto blank = [&] {
    const auto video = session->core().video();
    const std::uint32_t first = video.row(0)[0];
    for (int row = 0; row < video.height; ++row) {
      if (std::ranges::any_of(video.row(row), [&](std::uint32_t pixel) { return pixel != first; })) {
        return false;
      }
    }
    return true;
  };
  user.wait(1500); // for the disk's window
  const auto start_frame = session->core().counters().frame;
  const std::uint32_t start = address(user, kTime);
  user.point_at(220, 10); // Special
  user.hold("Mouse Left", true);
  user.wait(30);
  user.point_at(230, 164); // Sleep
  user.wait(10);
  user.hold("Mouse Left", false);
  user.wait(400);
  CHECK_FALSE(blank());
  user.point_at(machine.sleep_button, 183);
  user.click();
  user.wait(1800);
  CHECK(blank());
  user.press("Key Space");
  user.wait(600);
  CHECK_FALSE(blank());
  CHECK(user.application() == "Finder");
  const auto passed = static_cast<int>((session->core().counters().frame - start_frame) / 60);
  CHECK(std::abs(static_cast<int>(address(user, kTime) - start) - passed) <= 1);
}

} // namespace vitrine::cores
