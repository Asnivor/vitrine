// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/amiga/amiga_core.h"
#include "cores/amiga/amiga_keyboard.h"
#include "cores/amiga/amiga_media.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/runner.h"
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

TEST_CASE("Amiga: an IPF becomes an extended ADF whose tracks hold AmigaDOS sectors (local)", "[amiga][amigaipf]") {
  const auto path = kLocal / "amiga/ipf/Datastorm.ipf";
  if (!std::filesystem::exists(path)) {
    SKIP("Missing the local Datastorm IPF");
  }
  const auto ipf = read_file(path);
  REQUIRE(devices::is_ipf(ipf));
  const auto disk = devices::flux_from_ipf(ipf);
  const auto eadf = cores::amiga::eadf_from_flux(disk);
  REQUIRE(eadf.size() > 12);
  CHECK(std::string(eadf.begin(), eadf.begin() + 8) == "UAE-1ADF");
  const int tracks = (eadf[10] << 8) | eadf[11];
  CHECK(tracks >= 160);
  // Track 0: the first entry's bit count, then its bits; AmigaDOS writes 11 sectors, each after a 0x4489 0x4489 sync.
  const auto be32 = [&](std::size_t at) {
    return (std::uint32_t{eadf[at]} << 24) | (std::uint32_t{eadf[at + 1]} << 16) | (std::uint32_t{eadf[at + 2]} << 8) |
           eadf[at + 3];
  };
  // Each track in the image; AmigaDOS writes 11 sectors a track, each after a 0x4489 0x4489 sync, and the
  // header and data checksums (the XOR of the odd/even MFM longwords, masked) must hold.
  std::size_t offset = 12 + 12 * static_cast<std::size_t>(tracks);
  int bad_tracks = 0;
  std::string report;
  for (int track = 0; track < 160; ++track) {
    const std::uint32_t bytes = be32(12 + 12 * static_cast<std::size_t>(track) + 4);
    const std::uint32_t bits = be32(12 + 12 * static_cast<std::size_t>(track) + 8);
    const auto bit = [&](std::uint32_t at) { return (eadf[offset + (at % bits) / 8] >> (7 - (at % bits) % 8)) & 1; };
    const auto mfm_long = [&](std::uint32_t at) {
      std::uint32_t value = 0;
      for (int index = 0; index < 32; ++index) {
        value = (value << 1) | static_cast<std::uint32_t>(bit(at + static_cast<std::uint32_t>(index)));
      }
      return value;
    };
    int good = 0;
    int syncs = 0;
    std::uint32_t window = 0;
    for (std::uint32_t at = 0; at < bits; ++at) {
      window = (window << 1) | static_cast<std::uint32_t>(bit(at));
      if (window != 0x44894489u) {
        continue;
      }
      ++syncs;
      const std::uint32_t start = at + 1; // the info longword's odd half
      std::uint32_t header = 0;
      for (int index = 0; index < 10; ++index) {
        header ^= mfm_long(start + static_cast<std::uint32_t>(index) * 32);
      }
      const auto decode = [&](std::uint32_t at_odd) {
        return ((mfm_long(at_odd) & 0x55555555u) << 1) | (mfm_long(at_odd + 32) & 0x55555555u);
      };
      std::uint32_t data = 0;
      for (int index = 0; index < 256; ++index) {
        data ^= mfm_long(start + 14 * 32 + static_cast<std::uint32_t>(index) * 32);
      }
      if ((header & 0x55555555u) == decode(start + 10 * 32) && (data & 0x55555555u) == decode(start + 12 * 32)) {
        ++good;
      }
    }
    const bool in_image = disk.track(track / 2, track % 2) != nullptr;
    if (!in_image) {
      CHECK(good == 0); // an unformatted track: noise, no sectors
      offset += bytes;
      continue;
    }
    if (track < 4 || good != 11) {
      report += "track " + std::to_string(track) + ": " + std::to_string(bits) + " bits, " + std::to_string(syncs) +
                " syncs, " + std::to_string(good) + " good\n";
    }
    bad_tracks += good == 11 ? 0 : 1;
    offset += bytes;
  }
  INFO(report);
  CHECK(bad_tracks == 0);
}

TEST_CASE("Amiga 500: Insanity Fight boots from its IPF to the language menu (local)", "[amiga][amigaipf]") {
  const auto path = kLocal / "amiga/ipf/Insanity Fight (1987)(Microdeal)(de-en).ipf";
  if (!std::filesystem::exists(path)) {
    SKIP("Missing the local Insanity Fight IPF");
  }
  auto session = boot();
  auto* bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  bay->add(0, read_file(path), path.filename().string());
  run(*session, 1500);
  // Kickstart's insert-disk picture has 4 colours; the game's star field and logo many more.
  CHECK(colours(*session).size() > 16);
}

TEST_CASE("Amiga 500: Workbench 1.3 boots from an HDF in DH0, and the state carries the disk (local)",
          "[amiga][amigahdf][.slow]") {
  if (!std::filesystem::exists(kWorkbench13)) {
    SKIP("Missing the local Workbench 1.3 disk");
  }
  auto session = boot();
  auto* bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  const auto slots = bay->slots();
  REQUIRE(slots.size() == 2); // DF0 and the hard disk
  CHECK(slots[1].id == "dh0");
  // A floppy image is an OFS volume, and an HDF without an RDB is a bare partition: the same bytes.
  bay->add(1, read_file(kWorkbench13), "workbench13.hdf");
  run(*session, 1500);
  // The Workbench screen (0x05A blue) with its title bar: the startup-sequence ran from DH0.
  CHECK(share(*session, 0xFF0055AAu) > 0.5);
  const auto state = session->save_state();
  run(*session, 60);
  const auto expected = session->digest();
  session->load_state(state);
  run(*session, 60);
  CHECK(session->digest() == expected);
}

TEST_CASE("Amiga 500: a state taken at the Workbench restores exactly and replays its picture and sound (local)",
          "[amiga][amigastate][.slow]") {
  if (!std::filesystem::exists(kWorkbench13)) {
    SKIP("Missing the local Workbench 1.3 disk");
  }
  auto session = boot();
  auto* bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  bay->add(0, read_file(kWorkbench13), kWorkbench13.filename().string());
  run(*session, 1500);
  const auto state = session->save_state();
  std::vector<host::FrameDigest> expected;
  for (int frame = 0; frame < 60; ++frame) {
    run(*session, 1);
    expected.push_back(session->digest());
  }
  session->load_state(state);
  // The same machine gives the same bytes: nothing outside the machine (the host's clock, the last picture drawn)
  // is in the state.
  CHECK(session->save_state() == state);
  // vAmiga's audio pipeline (samplers, filters, volumes) is in the state too, so the sound replays exactly.
  for (int frame = 0; frame < 60; ++frame) {
    run(*session, 1);
    const auto digest = session->digest();
    INFO("frame " << frame);
    REQUIRE(digest.video == expected[static_cast<std::size_t>(frame)].video);
    REQUIRE(digest.audio == expected[static_cast<std::size_t>(frame)].audio);
  }
}

TEST_CASE("Amiga: every model replays deterministically from a state under random input (local)",
          "[amiga][amigastate]") {
  const auto& factory = cores::amiga_factory();
  static host::FirmwareManager manager(kLocal / "firmware", {});
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  // The input devices' state (the keys held, the mouse, the joystick) and the clock are in the state; the A2000's
  // and A500 Plus's clock counts emulated time.
  for (const char* model : {"a500", "a500plus", "a600", "a2000"}) {
    emu::SettingsValues sync(factory.sync_schema());
    sync.set("model", model);
    host::DeterminismReport report;
    try {
      report = host::verify_determinism(factory, sync, 300, 1, options);
    } catch (const std::exception& error) {
      SKIP(std::string("Missing local Amiga firmware: ") + error.what());
    }
    INFO(model << ": " << report.check << " at frame " << report.frame << ": " << report.detail);
    CHECK(report.passed);
  }
}
