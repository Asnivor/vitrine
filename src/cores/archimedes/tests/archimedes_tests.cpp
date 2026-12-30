// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/archimedes/archimedes.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"
#include "host/typing/typist.h"
#include "media/create/blank.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>

namespace {
using namespace vitrine;
const auto kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

std::unique_ptr<host::Session> machine(const std::string& model, const std::string& rom) {
  const auto& factory = cores::archimedes_factory();
  static host::FirmwareManager manager(kLocal / "firmware", {});
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  for (int lane = 0; lane < 4; ++lane) {
    if (!options.firmware("archimedes." + rom + "." + std::to_string(lane))) {
      SKIP("Local Acorn system ROMs unavailable");
    }
  }
  emu::SettingsValues sync(factory.sync_schema());
  sync.set("model", model);
  sync.set("rom", rom);
  return std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
}

void run(host::Session& session, int frames, const std::string& key = {}) {
  auto input = session.make_input();
  if (!key.empty()) {
    input.set_pressed(session.controller().find_button("Key " + key).value(), true);
  }
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(input, {frame == frames - 1, true});
  }
}

void press(host::Session& session, const std::string& key) {
  run(session, 3, key);
  run(session, 3);
}

bool caps_lock(host::Session& session) {
  const auto lamps = session.core().service<emu::OnScreenKeyboard>()->lit_keys();
  return std::ranges::find(lamps, "Key Caps Lock") != lamps.end();
}

bool shows_answer(emu::VideoView video) {
  // The right-aligned 42 at the bottom of the F12 window, read from a MODE 12
  // dump of BBC BASIC V. Test the pixels so text in the input buffer cannot pass.
  constexpr unsigned kDigits[] = {0x0c3c, 0x1c66, 0x3c06, 0x6c0c, 0x7e18, 0x0c30, 0x0c7e, 0};
  if (video.width < 176 || video.height < 264) {
    return false;
  }
  for (int y = 0; y < 8; ++y) {
    const auto row = video.row(256 + y);
    unsigned mask = 0;
    for (unsigned x = 160; x < 176; ++x) {
      mask = mask * 2 + (row[x] == 0xff000000 ? 1u : 0u);
    }
    if (mask != kDigits[y]) {
      return false;
    }
  }
  return true;
}

TEST_CASE("Archimedes desktop, mouse, BASIC and state replay (local)", "[archimedes][archboot]") {
  for (const std::string model : {"aa310", "aa305", "aa440", "aa3000", "aa4101", "aa4201", "aa4401", "aa540"}) {
    DYNAMIC_SECTION(model) {
      const bool small = model == "aa305";
      auto session = machine(model, small ? "201" : "311");
      run(*session, small ? 400 : 800);
      const auto video = session->core().video();
      REQUIRE(video.width == 832);
      // RISC OS 2.01 ends the lower border one line earlier than 3.11.
      REQUIRE(video.height == (small ? 287 : 288));
      const auto before = session->save_state();
      auto motion = session->make_input();
      motion.set_axis(session->controller().find_axis("Mouse X").value(), 24);
      const auto move = [&] {
        session->run_frame(motion);
        run(*session, 6);
      };
      const auto pointer = video.row(144)[416];
      move();
      const auto expected = session->digest();
      CHECK(session->core().video().row(144)[416] != pointer);
      session->load_state(before);
      move();
      REQUIRE(session->digest() == expected);
      press(*session, "F12");
      run(*session, 20);
      for (const auto* key : {"B", "A", "S", "I", "C", "Return"}) {
        press(*session, key);
      }
      run(*session, 30);
      if (!caps_lock(*session)) {
        press(*session, "Caps Lock");
      }
      CHECK(caps_lock(*session));
      for (const auto* key : {"P", "R", "I", "N", "T", "Space", "6", "KP *", "7", "Return"}) {
        press(*session, key);
      }
      run(*session, 10);
      CHECK(shows_answer(session->core().video()));
    }
  }
}

TEST_CASE("Archimedes Shift boot from ADF, APD and JFD (local)", "[archimedes][archdisc]") {
  for (const std::string format : {"adf", "apd", "jfd"}) {
    DYNAMIC_SECTION(format) {
      const auto root =
          kLocal / "archimedes" / (format == "apd" ? "mame-sl/archimedes" : "tosec/Acorn/Archimedes/Games");
      if (!std::filesystem::exists(root)) {
        SKIP("Local Archimedes discs unavailable");
      }
      const std::string name = format == "jfd"
                                   ? "Fireball II (1990)(Cambridge International Software)(GB)[F1015701].jfd"
                                   : "Repton 3 (1988)(Superior Software)." + format;
      std::filesystem::path file;
      for (const auto& entry : std::filesystem::recursive_directory_iterator(root)) {
        if (entry.path().filename() == name) {
          file = entry.path();
          break;
        }
      }
      if (file.empty()) {
        SKIP("Local disc unavailable");
      }
      auto session = machine("aa310", "201");
      std::ifstream stream(file, std::ios::binary);
      std::vector<std::uint8_t> bytes(static_cast<std::size_t>(std::filesystem::file_size(file)));
      REQUIRE(stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())));
      session->insert_media(0, std::move(bytes), name);
      run(*session, 180, "Left Shift");
      run(*session, format == "jfd" ? 720 : 820);
      const auto video = session->core().video();
      REQUIRE(video.width == 832);
      REQUIRE(video.height >= 256);
      if (format == "jfd") {
        // Fireball II has a shaded grey stripe behind the title and black top and bottom.
        CHECK((video.row(135)[110] & 255) >= 204);
        CHECK((video.row(16)[110] & 255) <= 34);
        CHECK(video.row(130)[300] != video.row(130)[110]);
      } else {
        // Repton 3. Sky and two colours in the title letters.
        CHECK(video.row(20)[100] == 0xff00bbff);
        CHECK(video.row(32)[165] == 0xffffee00);
        CHECK(video.row(40)[320] == 0xffffbb00);
      }
    }
  }
}
// *CAT of the 1stWord+ disc from the command line (F12): whether its listing fills the command window.
// The pixel rows of the white command window (F12's, below the desktop) with black text on them.
int command_window_rows(const emu::VideoView& video) {
  int inked = 0;
  for (int y = 0; y < static_cast<int>(video.height); ++y) {
    const auto row = video.row(y);
    int white = 0;
    int black = 0;
    for (int x = 0; x < video.width; ++x) {
      white += row[x] == 0xffffffff ? 1 : 0;
      black += row[x] == 0xff000000 ? 1 : 0;
    }
    inked += white > 400 && black > 0 ? 1 : 0;
  }
  return inked;
}

void check_catalogue(const char* model) {
  const auto file = kLocal / "archimedes/mame-sl/archimedes/archimedes/1stwordp/1stWordPlus (Acorn).adf";
  if (!std::filesystem::exists(file)) {
    SKIP("Local disc unavailable");
  }
  auto session = machine(model, "311");
  std::ifstream stream(file, std::ios::binary);
  std::vector<std::uint8_t> bytes(static_cast<std::size_t>(std::filesystem::file_size(file)));
  REQUIRE(stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())));
  session->insert_media(0, std::move(bytes), file.filename().string());
  run(*session, 900);
  press(*session, "F12");
  run(*session, 20);
  for (const auto* key : {"C", "A", "T", "Return"}) {
    press(*session, key);
  }
  run(*session, 400);
  // The listing (directory, CSD, library, URD and three rows of files) fills far more text rows of the white
  // command window than an error ("Disc not understood", "Drive empty") does.
  CHECK(command_window_rows(session->core().video()) >= 50);
}
TEST_CASE("A5000 catalogues a double-density disc through the 82C710 (local)", "[archimedes][a5000]") {
  // RISC OS 3.11's ADFS waits for the controller's reset interrupt (C0 to C3), needs the index pulse on IOC's IF,
  // tries 500 kbit/s first (a double-density disc must read nothing there) and moves the sector by DMA under FIQ.
  check_catalogue("aa5000");
}
TEST_CASE("A3010 types at the command line and catalogues a disc through the 82C711 (local)", "[archimedes][a3010]") {
  check_catalogue("aa3010");
}
// *CAT with no disc in the drive gives ADFS's "Drive empty" and the prompt again: three text rows in the command
// window (*cat, the error and *), where a hang leaves the one. The Super I/O machines hung here while the Digital
// Input Register's disk-changed bit read as set with no disc (MAME's upc82c710 dir_r: an absent disc reads 0).
void check_empty_drive(const char* model) {
  auto session = machine(model, "311");
  run(*session, 900);
  press(*session, "F12");
  run(*session, 20);
  for (const auto* key : {"C", "A", "T", "Return"}) {
    press(*session, key);
  }
  run(*session, 600);
  const int rows = command_window_rows(session->core().video());
  CHECK(rows >= 14);
  CHECK(rows < 50);
}
TEST_CASE("A310: *CAT on an empty drive returns to the prompt (local)", "[archimedes][emptydrive]") {
  check_empty_drive("aa310");
}
TEST_CASE("A5000: *CAT on an empty drive returns to the prompt (82C710) (local)", "[archimedes][a5000][emptydrive]") {
  check_empty_drive("aa5000");
}
TEST_CASE("A3010: *CAT on an empty drive returns to the prompt (82C711) (local)", "[archimedes][a3010][emptydrive]") {
  check_empty_drive("aa3010");
}
TEST_CASE("A3010 boots its own RISC OS 3.11 to the A5000's desktop (local)", "[archimedes][a3010]") {
  // The ARM250 machines: 12 MHz memory, the 82C711 found by its UART scratch register. The desktop the two machines
  // draw: the icon bar with the drive and Apps.
  auto a3010 = machine("aa3010", "311");
  auto a5000 = machine("aa5000", "311");
  run(*a3010, 900);
  run(*a5000, 900);
  const auto left = a3010->core().video();
  const auto right = a5000->core().video();
  REQUIRE(left.width == right.width);
  REQUIRE(left.height == right.height);
  // the icon bar's two rows of icons, the drive and Apps
  for (const int y : {left.height - 40, left.height - 20}) {
    const auto row = left.row(y);
    CHECK(std::equal(row.begin(), row.end(), right.row(y).begin()));
    CHECK(std::ranges::count(row, row[0]) < static_cast<std::ptrdiff_t>(row.size()));
  }
}
} // namespace

namespace {

bool picture_shows(const vitrine::emu::VideoView& video) {
  for (int y = 0; y < video.height; ++y) {
    for (const std::uint32_t pixel : video.row(y)) {
      if (pixel != 0xff000000u) {
        return true;
      }
    }
  }
  return false;
}

TEST_CASE("A310: the desktop's 15 kHz mode shows on a multiscan, not on a VGA monitor (local)", "[archimedes][monitor]") {
  auto a310 = machine("aa310", "311");
  run(*a310, 900);
  CHECK(picture_shows(a310->core().video())); // the AKF18, the default
  const auto& factory = cores::archimedes_factory();
  emu::SettingsValues settings(factory.settings_schema());
  settings.set("monitor", "vga");
  a310->put_settings(settings);
  run(*a310, 2);
  CHECK_FALSE(picture_shows(a310->core().video()));
  settings.set("monitor", "standard");
  a310->put_settings(settings);
  run(*a310, 2);
  CHECK(picture_shows(a310->core().video()));
}

TEST_CASE("Archimedes: every mode fills the same tube (local)", "[archimedes][monitor]") {
  // A multiscan sizes each mode to its screen, so the presenter fills the same 4:3 tube in every mode, and the picture
  // keeps its place and scale across a mode change (backlog 21): the A310's desktop (a 15 kHz mode of 256 lines and
  // its border) and the A5000's (a VGA mode of 480) differ in lines, not in display size.
  auto a310 = machine("aa310", "311");
  auto a5000 = machine("aa5000", "311");
  run(*a310, 900);
  run(*a5000, 900);
  const auto low = a310->core().video();
  const auto high = a5000->core().video();
  CHECK(high.height > low.height + 150);
  CHECK(high.virtual_width == low.virtual_width);
  CHECK(high.virtual_height == low.virtual_height);
  CHECK(low.virtual_width * 3 == low.virtual_height * 4);
}

// Every machine with a hard disk: ADFS finds a formatted one by itself, and a file saved on it is there after a
// restart.
TEST_CASE("Archimedes: a file on a hard disk (local)", "[archimedes][archhard]") {
  struct Machine {
    std::string model;
    std::string rom;
    std::string_view disk;
  };
  const auto one = GENERATE(Machine{"aa440", "311", "adfs-st506"}, Machine{"aa4401", "201", "adfs-st506"},
                            Machine{"aa5000", "311", "adfs-hard-disk"}, Machine{"aa4000", "311", "adfs-hard-disk"});
  INFO(one.model << " " << one.rom);
  auto session = machine(one.model, one.rom);
  auto image = media::make_blank(*media::find_blank(one.disk), {.label = "Vitrine", .megabytes = 20});
  constexpr std::size_t kSlot = 1;
  session->insert_media(kSlot, std::move(image), "disk.hdf");
  const auto type = [&](const char* text, int frames) {
    host::Typist typist(session->core(), "archimedes");
    typist.type(text);
    auto input = session->make_input();
    for (int frame = 0; frame < frames; ++frame) {
      typist.fill(input);
      session->run_frame(input);
    }
  };
  const auto on_disk = [&](std::string_view name) {
    const auto written = session->core().service<emu::MediaBay>()->written(kSlot, 0);
    const auto same = [](int a, char b) { return std::tolower(a) == b; };
    return written && !std::ranges::search(written->image, name, same).empty();
  };
  type("~900{F12}~60SAVE remember 3800000 3801000", 1300);
  type("{Return}", 20);
  const auto before = session->save_state(); // in the middle of the command
  type("~1", 200);
  CHECK(on_disk("remember"));
  const auto digest = session->digest();
  session->load_state(before);
  type("~1", 200);
  CHECK(session->digest() == digest);
  type("{Reset}~900{F12}~60RENAME remember changed\n", 1500);
  CHECK(on_disk("changed"));
}

} // namespace
