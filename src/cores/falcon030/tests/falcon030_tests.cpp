// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/falcon030/falcon030.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {
host::SessionOptions options() {
  static host::FirmwareManager manager(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/firmware",
                                       std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions result;
  result.firmware = manager.provider(falcon030_factory().firmware());
  return result;
}

using Settings = std::vector<std::pair<std::string, std::string>>;

std::unique_ptr<host::Session> make(const Settings& settings) {
  const auto& factory = falcon030_factory();
  emu::SettingsValues sync(factory.sync_schema());
  sync.set("keyboard", std::string("protocol"));
  for (const auto& [key, value] : settings) {
    sync.set(key, value);
  }
  return std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options());
}

void run(host::Session& session, int frames) {
  const auto idle = session.make_input();
  for (int i = 0; i < frames; ++i) {
    session.run_frame(idle);
  }
}

// To Atari's desktop: a key ends the memory test, and another the long wait for a hard disk to turn.
void run_past_waits(host::Session& session, int frames) {
  auto input = session.make_input();
  const auto space = session.controller().find_button("Key Space").value();
  for (int i = 0; i < frames; ++i) {
    input.set_pressed(space, i >= 250 && i < 1000 && i % 150 < 5);
    session.run_frame(input);
  }
}

std::uint32_t peek_long(host::Session& session, std::uint64_t address) {
  const auto* memory = session.core().service<emu::MemoryDomains>()->main_memory();
  std::uint32_t value = 0;
  for (std::uint64_t i = 0; i < 4; ++i) {
    value = value << 8 | memory->peek(address + i);
  }
  return value;
}

constexpr std::uint64_t kPhysTop = 0x42e; // the RAM's end

// The colours in use across the picture: a desktop has several, a blank screen one or two.
int colours(host::Session& session) {
  const auto video = session.core().video();
  std::vector<std::uint32_t> seen;
  for (int y = 0; y < video.height; y += 3) {
    for (const auto pixel : video.row(y)) {
      if (std::ranges::find(seen, pixel) == seen.end()) {
        seen.push_back(pixel);
      }
    }
  }
  return static_cast<int>(seen.size());
}

void check_memory(const std::string& rom) {
  for (const std::string size : {"4", "14"}) {
    CAPTURE(size);
    auto session = make({{"rom", rom}, {"ram", size}});
    run(*session, 600);
    CHECK(peek_long(*session, kPhysTop) == static_cast<std::uint32_t>(std::stoi(size)) << 20);
  }
}

void check_replay(const Settings& settings, int before) {
  auto session = make(settings);
  run(*session, before);
  const auto state = session->save_state();
  const auto exercise = [&] {
    auto input = session->make_input();
    const auto& controls = session->controller();
    for (int frame = 0; frame < 120; ++frame) {
      input.set_axis(controls.find_axis("Mouse X").value(), frame % 40 < 20 ? 6 : -4);
      input.set_axis(controls.find_axis("Mouse Y").value(), frame % 30 < 15 ? 5 : -5);
      session->run_frame(input);
    }
    return session->digest();
  };
  const auto expected = exercise();
  session->load_state(state);
  CHECK(exercise() == expected);
}
} // namespace

TEST_CASE("Falcon030: EmuTOS finds the memory fitted", "[falcon030]") { check_memory("emutos"); }

// The system looks at the empty floppy drive as it starts and leaves the controller's motor line up: the drive itself
// is still, and nothing may be heard of it.
TEST_CASE("Falcon030: an empty floppy drive is not said to turn", "[falcon030]") {
  auto session = make({{"rom", "emutos"}});
  run(*session, 600);
  const auto* activity = session->core().service<emu::DriveActivity>();
  REQUIRE(activity != nullptr);
  for (const auto& drive : activity->drives()) {
    CHECK_FALSE(drive.disk);
    CHECK_FALSE(drive.motor);
  }
}

TEST_CASE("Falcon030: EmuTOS reaches its desktop on each monitor", "[falcon030]") {
  struct Case {
    const char* monitor;
    int width;
    int height;
  };
  for (const auto& [monitor, width, height] :
       {Case{"rgb", 840, 568}, Case{"tv", 840, 568}, Case{"vga", 704, 528}, Case{"mono", 704, 440}}) {
    CAPTURE(monitor);
    auto session = make({{"rom", "emutos"}, {"monitor", monitor}});
    run(*session, 1800);
    const auto video = session->core().video();
    CHECK(video.width == width);
    CHECK(video.height == height);
    CHECK(colours(*session) >= (std::string_view(monitor) == "mono" ? 2 : 3));
    const auto row = video.row(height / 2);
    CHECK(std::ranges::count(row, row[static_cast<std::size_t>(width / 2)]) < width);
    if (std::string_view(monitor) == "mono") {
      // the desktop is every other pixel black; a page of text, such as a crash's, has a blank line here
      const auto middle = row.subspan(static_cast<std::size_t>(width / 4), 320);
      CHECK(std::ranges::count(middle, middle.front()) == 160);
    }
  }
}

TEST_CASE("Falcon030: each TOS reaches its desktop (local)", "[falcon030]") {
  for (const std::string version : {"400", "401", "402", "404"}) {
    if (!options().firmware("falcon030.tos" + version + ".bin")) {
      SKIP("Local Atari TOS 4 unavailable");
    }
    CAPTURE(version);
    auto session = make({{"rom", version}, {"monitor", "vga"}});
    run_past_waits(*session, 3000);
    CHECK(peek_long(*session, kPhysTop) == 14u << 20);
    CHECK(session->core().video().width == 704);
    CHECK(colours(*session) >= 3);
  }
}

TEST_CASE("Falcon030: a saved state plays on as it did", "[falcon030]") {
  check_replay({{"rom", "emutos"}}, 200);
  check_replay({{"rom", "emutos"}, {"monitor", "vga"}, {"fpu", "68882"}}, 700);
}

TEST_CASE("Falcon030: the sound is as long as the picture", "[falcon030]") {
  auto session = make({{"rom", "emutos"}, {"monitor", "vga"}});
  run(*session, 700); // the desktop's mode is set
  std::size_t samples = 0;
  const auto idle = session->make_input();
  for (int i = 0; i < 600; ++i) {
    session->run_frame(idle);
    samples += session->core().audio().frames();
  }
  const auto rate = session->core().refresh_rate();
  const double expected = 600.0 * emu::kAudioSampleRate * static_cast<double>(rate.den) / static_cast<double>(rate.num);
  CHECK(std::abs(static_cast<double>(samples) - expected) < 4.0);
}

} // namespace vitrine::cores
