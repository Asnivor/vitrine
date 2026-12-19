// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/amiga/amiga_core.h"
#include "cores/amiga/amiga_keyboard.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace {

using namespace vitrine;
const auto kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
const auto kWorkbench13 = kLocal / "amiga/tosec/Commodore/Amiga/Operating Systems/Workbench" /
                          "Workbench v1.3 rev 34.20 (1988)(Commodore)(A500-A2000)(GB)(Disk 1 of 2)(Workbench)" /
                          "Workbench v1.3 rev 34.20 (1988)(Commodore)(A500-A2000)(GB)(Disk 1 of 2)(Workbench).adf";

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

std::unique_ptr<host::Session> boot(const std::map<std::string, std::string>& sync_values = {}) {
  const auto& factory = cores::amiga_factory();
  static host::FirmwareManager manager(kLocal / "firmware", {});
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  emu::SettingsValues sync(factory.sync_schema());
  for (const auto& [key, value] : sync_values) {
    sync.set(key, value);
  }
  std::unique_ptr<host::Session> session;
  std::string error;
  try {
    session = std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
  } catch (const std::exception& exception) {
    error = exception.what();
  }
  if (!session) {
    SKIP("Missing local Amiga firmware: " + error);
  }
  return session;
}

void run(host::Session& session, int frames) {
  const auto input = session.make_input();
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(input, {frame == frames - 1, true});
  }
}

// The distinct colours in the picture.
std::set<std::uint32_t> colours(host::Session& session) {
  const emu::VideoView view = session.core().video();
  std::set<std::uint32_t> result;
  for (int y = 0; y < view.height; ++y) {
    for (const std::uint32_t pixel : view.row(y)) {
      result.insert(pixel);
    }
  }
  return result;
}

// The share of the picture in one colour.
double share(host::Session& session, std::uint32_t colour) {
  const emu::VideoView view = session.core().video();
  std::size_t count = 0;
  for (int y = 0; y < view.height; ++y) {
    for (const std::uint32_t pixel : view.row(y)) {
      count += pixel == colour ? 1 : 0;
    }
  }
  return static_cast<double>(count) / (static_cast<double>(view.width) * view.height);
}

} // namespace

TEST_CASE("Amiga 500: Kickstart 1.3 draws the insert-disk picture (local)", "[amiga][amigaboot]") {
  auto session = boot();
  run(*session, 300);
  // The hand and the disk: Kickstart 1.3's white background (colour 0 = 0xFFF) with black, blue and grey.
  const auto picture = colours(*session);
  CHECK(picture.size() >= 4);
  CHECK(share(*session, 0xFFFFFFFFu) > 0.5);
  CHECK(picture.contains(0xFF7777CCu)); // the disk's blue, 0x77C
}

TEST_CASE("Amiga 500: each Kickstart and model starts (local)", "[amiga][amigaboot]") {
  for (const auto& [model, kickstart] : std::map<std::string, std::string>{
           {"a500", "1.2"}, {"a2000", "1.3"}, {"a500plus", "2.04"}, {"a600", "2.05-350"}}) {
    auto session = boot({{"model", model}, {"kickstart", kickstart}});
    run(*session, 400);
    INFO(model << " with Kickstart " << kickstart);
    CHECK(colours(*session).size() >= 4);
  }
}

TEST_CASE("Amiga 500: Kickstart reads the controls every frame once it is up (local)", "[amiga][amigalag]") {
  // Lag frames are the ones in which nothing read the controls. Kickstart's input handler reads the mouse counters
  // every vertical blank once exec is running, so the insert-disk screen has none; the reset and memory check
  // before it are lag frames.
  auto session = boot();
  const auto input = session->make_input();
  int lagged_early = 0;
  int lagged_late = 0;
  for (int frame = 0; frame < 400; ++frame) {
    const bool lagged = session->run_frame(input, {false, true}).lagged;
    if (lagged && frame < 10) {
      ++lagged_early;
    }
    if (lagged && frame >= 300) {
      ++lagged_late;
    }
  }
  CHECK(lagged_early > 0);
  CHECK(lagged_late == 0);
}

TEST_CASE("Amiga 500: 600 frames give 12 seconds of audio at 50 Hz (local)", "[amiga][amigasound]") {
  auto session = boot();
  std::size_t samples = 0;
  const auto input = session->make_input();
  for (int frame = 0; frame < 600; ++frame) {
    session->run_frame(input, {false, true});
    samples += session->core().audio().frames();
  }
  CHECK(samples > 48000 * 12 - 960);
  CHECK(samples < 48000 * 12 + 960);
}

TEST_CASE("Amiga 500: the state round-trips and replays deterministically (local)", "[amiga][amigastate]") {
  auto session = boot();
  run(*session, 120);
  const auto state = session->save_state();
  run(*session, 60);
  const auto expected = session->digest();
  session->load_state(state);
  run(*session, 60);
  CHECK(session->digest() == expected);
}

TEST_CASE("Amiga 500: Workbench 1.3 boots from DF0 to the CLI (local)", "[amiga][amigadisk][.slow]") {
  if (!std::filesystem::exists(kWorkbench13)) {
    SKIP("Missing the local Workbench 1.3 disk");
  }
  auto session = boot();
  auto* bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  bay->add(0, read_file(kWorkbench13), kWorkbench13.filename().string());
  run(*session, 1500);
  // The AmigaDOS window on Workbench 1.3's blue (0x05A) background.
  CHECK(share(*session, 0xFF0055AAu) > 0.2);
}

TEST_CASE("Amiga keyboard: every key has a raw code, a place on the on-screen keyboard and a unique name",
          "[amiga][amigakeys]") {
  std::set<std::string> names;
  std::set<std::uint8_t> codes;
  for (const auto& key : cores::amiga::keys()) {
    CHECK(names.insert(key.control).second);
    CHECK(codes.insert(key.raw_code).second);
    CHECK(key.raw_code <= 0x67);
  }
  std::set<std::string> placed;
  for (const auto& row : cores::amiga::keyboard_layout()) {
    for (const auto& cap : row.keys) {
      if (!cap.control.empty()) {
        placed.insert(cap.control);
      }
    }
  }
  CHECK(placed == names);
  for (const auto& [control, host] : cores::amiga::default_bindings()) {
    CHECK(names.contains(control));
  }
}
