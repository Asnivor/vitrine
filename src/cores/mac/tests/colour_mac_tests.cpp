// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Macintoshes with a 68020 or 68030: they need the local ROMs and disks.

#include "cores/mac/tests/mac_user.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <set>

namespace vitrine::cores {
namespace {

using namespace mac_tests;

const char* const kSystem605 = "sl/mac_flop/sys605/system tools.img";
constexpr int kStart = 6000; // frames, the memory test and the start from a floppy with time to spare

std::string system_disk() {
  const auto folder = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/mac";
  return std::filesystem::exists(folder / kSystem605) ? kSystem605 : "sl/mac_flop/sys603/system tools.img";
}

std::size_t colours(const host::Session& session) {
  std::set<std::uint32_t> found;
  const auto video = session.core().video();
  for (int row = 0; row < video.height; ++row) {
    found.insert(video.row(row).begin(), video.row(row).end());
  }
  return found.size();
}

} // namespace

TEST_CASE("Macintosh II family: every model starts to the Finder and repeats itself from a state (local)", "[mac]") {
  const std::string model = GENERATE("ii", "se30", "iix", "iicx");
  CAPTURE(model);
  auto session = make_session(model);
  session->insert_media(kDriveA, local_file(system_disk()), "system.img");
  User user(*session);
  REQUIRE(user.wait_for("Finder", kStart));
  const auto video = session->core().video();
  CHECK(video.width == (model == "se30" ? 512 : 640));
  CHECK(video.height == (model == "se30" ? 342 : 480));
  CHECK(colours(*session) >= 2);

  user.point_at(video.width - 42, 40);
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

TEST_CASE("Macintosh II family: a frame is the monitor's, and the sound is as long as the picture (local)", "[mac]") {
  struct Case {
    const char* model;
    const char* monitor;
    double rate;
  };
  const Case machine = GENERATE(Case{"se30", "rgb13", 15667200.0 / (704 * 370)}, Case{"ii", "rgb13", 66.7},
                                Case{"iicx", "rgb12", 60.1}, Case{"iix", "rgb21", 75.0});
  CAPTURE(machine.model, machine.monitor);
  auto session = make_session(machine.model, {{"monitor", machine.monitor}});
  const double rate = session->core().refresh_rate().to_double();
  CHECK(std::abs(rate - machine.rate) < 0.2);
  const auto* debug = session->core().service<emu::Debuggable>();
  User user(*session);
  user.wait(1);
  const auto start = debug->total_cycles();
  constexpr int kFrames = 600;
  std::size_t samples = 0;
  int loudest = 0;
  for (int i = 0; i < kFrames; ++i) {
    user.wait(1);
    const auto sound = session->core().audio();
    samples += sound.samples.size() / 2;
    for (const auto sample : sound.samples) {
      loudest = std::max(loudest, std::abs(static_cast<int>(sample)));
    }
  }
  constexpr double kClock = 15667200.0;
  CHECK(std::abs(static_cast<double>(debug->total_cycles() - start) - kFrames * kClock / rate) < 400);
  CHECK(std::abs(static_cast<double>(samples) - kFrames * emu::kAudioSampleRate / rate) <= 3);
  CHECK(loudest > 3000); // the chord at power-on
}

TEST_CASE("Macintosh II family: the Finder finds the memory fitted (local)", "[mac]") {
  struct Case {
    const char* model;
    const char* key;
    const char* megabytes;
    std::uint32_t size;
  };
  const Case machine = GENERATE(Case{"ii", "ram_ii", "1", 1}, Case{"ii", "ram_ii", "5", 5}, Case{"se30", "ram_030", "2", 2},
                                Case{"iicx", "ram_030", "8", 8});
  CAPTURE(machine.model, machine.megabytes);
  auto session = make_session(machine.model, {{machine.key, machine.megabytes}});
  session->insert_media(kDriveA, local_file(system_disk()), "system.img");
  User user(*session);
  REQUIRE(user.wait_for("Finder", kStart));
  constexpr std::uint32_t kMemTop = 0x108;
  const auto top = (static_cast<std::uint32_t>(user.word(kMemTop) & 0xffff) << 16) |
                   static_cast<std::uint32_t>(user.word(kMemTop + 2) & 0xffff);
  CHECK(top == machine.size << 20);
}

TEST_CASE("Macintosh II family: a SCSI hard disk starts them (local)", "[mac]") {
  const std::string model = GENERATE("ii", "se30");
  CAPTURE(model);
  auto session = make_session(model);
  session->insert_media(kHardDisk, local_file("vitrine-hd/system603.hda"), "system603.hda");
  User user(*session);
  REQUIRE(user.wait_for("Finder", kStart));
  CHECK_FALSE(session->core().service<emu::MediaBay>()->inserted(kDriveA));
}

} // namespace vitrine::cores
