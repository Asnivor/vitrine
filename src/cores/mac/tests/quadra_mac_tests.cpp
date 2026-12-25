// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// With Apple's ROM and systems, which are local only: skipped without them.

#include "cores/mac/tests/mac_user.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstdint>
#include <set>
#include <string>

namespace vitrine::cores {
namespace {

using namespace mac_tests;

const char* const kSystem71 = "hdflop/sys71/Disk Tools.img"; // 1.44 MB
constexpr int kStart = 6000; // frames, the memory test and the start from a floppy with time to spare

} // namespace

TEST_CASE("Macintosh Quadra 700: it starts to the Finder and repeats itself from a state (local)", "[mac]") {
  auto session = make_session("q700");
  session->insert_media(kDriveA, local_file(kSystem71), "system.img");
  User user(*session);
  REQUIRE(user.wait_for("Finder", kStart));
  const auto video = session->core().video();
  CHECK(video.width == 640);
  CHECK(video.height == 480);
  user.wait(600);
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

TEST_CASE("Macintosh Quadra 700: the memory is found, on every monitor, and the time goes on (local)", "[mac]") {
  struct Case {
    const char* megabytes;
    std::uint32_t size;
    const char* monitor;
    int width, height;
  };
  const Case machine = GENERATE(Case{"4", 4, "rgb13", 640, 480}, Case{"20", 20, "rgb16", 832, 624},
                                Case{"8", 8, "rgb21", 1152, 870}, Case{"68", 68, "portrait", 640, 870});
  CAPTURE(machine.megabytes, machine.monitor);
  auto session = make_session("q700", {{"ram_quadra", machine.megabytes}, {"monitor_quadra", machine.monitor}});
  CHECK(session->core().video().width == machine.width);
  CHECK(session->core().video().height == machine.height);
  User user(*session);
  const auto wait_seconds = [&](int seconds) {
    user.wait(static_cast<int>(session->core().refresh_rate().to_double() * seconds + 0.5));
  };
  wait_seconds(24); // to the question mark: the most memory takes the longest to clear
  const auto address = [&](std::uint32_t at) {
    return (static_cast<std::uint32_t>(user.word(at) & 0xffff) << 16) |
           static_cast<std::uint32_t>(user.word(at + 2) & 0xffff);
  };
  constexpr std::uint32_t kMemTop = 0x108;
  constexpr std::uint32_t kTicks = 0x16a;
  constexpr std::uint32_t kTime = 0x20c;
  INFO("top " << address(kMemTop));
  CHECK(address(kMemTop) == machine.size << 20);
  const std::uint32_t ticks = address(kTicks);
  const std::uint32_t seconds = address(kTime);
  wait_seconds(10);
  CHECK(address(kTicks) - ticks >= 599);
  CHECK(address(kTicks) - ticks <= 604);
  CHECK(address(kTime) - seconds >= 9);
  CHECK(address(kTime) - seconds <= 11);
  const auto video = session->core().video();
  std::set<std::uint32_t> colours;
  for (int row = 0; row < video.height; ++row) {
    colours.insert(video.row(row).begin(), video.row(row).end());
  }
  CHECK(colours.size() == 2);
}

TEST_CASE("Macintosh Quadra 700: it starts from a hard disk (local)", "[mac]") {
  auto session = make_session("q700");
  session->insert_media(kHardDisk, local_file("colour/games/ia/Lemmings_1_5_2.hda"), "lemmings.hda");
  User user(*session);
  user.wait(2400);
  CAPTURE(user.application());
  CHECK(user.application().starts_with("Lemmings"));
}

} // namespace vitrine::cores
