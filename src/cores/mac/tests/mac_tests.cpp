// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/mac/mac.h"
#include "host/core_settings.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

constexpr int kWidth = 512;
constexpr int kHeight = 342;
constexpr std::uint32_t kWhite = 0xffffffff;

// The system's own variables (Inside Macintosh volume III, "Global Variables").
constexpr std::uint32_t kMouseY = 0x830;
constexpr std::uint32_t kMouseX = 0x832;
constexpr std::uint32_t kApplicationName = 0x910;

constexpr std::size_t kDriveA = 0;
constexpr std::size_t kDriveB = 1;
constexpr std::size_t kHardDisk = 2;

const char* const kSystem11 = "mac_flop/sys11/System Disk.img";
const char* const kSystem30 = "mac_flop/sys30/System Tools.img";
const char* const kSystem603 = "mac_flop/sys603/system tools.img";

std::vector<std::uint8_t> local_file(const std::string& name) {
  const auto path = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/mac" / name;
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    SKIP("No local file " + name);
  }
  return {std::istreambuf_iterator<char>(file), {}};
}

std::unique_ptr<host::Session> make_session(const std::string& model) {
  const auto& factory = mac_factory();
  static host::FirmwareManager manager(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/firmware", {});
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  emu::SettingsValues sync(factory.sync_schema());
  sync.set("model", model);
  host::apply_model_defaults(factory, sync);
  try {
    return std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
  } catch (const std::exception& error) {
    SKIP(std::string("No local Macintosh ROMs: ") + error.what());
  }
}

// Somebody at the machine.
struct User {
  host::Session& session;
  emu::InputFrame input;

  explicit User(host::Session& machine) : session(machine), input(machine.make_input()) {}

  void wait(int frames) {
    for (int i = 0; i < frames; ++i) {
      session.run_frame(input, {});
    }
  }
  void hold(const std::string& button, bool down) {
    input.set_pressed(session.controller().find_button(button).value(), down);
  }
  void press(const std::string& button) {
    hold(button, true);
    wait(4);
    hold(button, false);
    wait(4);
  }
  void type(std::string_view text) {
    for (const char letter : text) {
      const std::string key = letter == ' ' ? "Space" : std::string(1, static_cast<char>(std::toupper(letter)));
      const bool shift = std::isupper(static_cast<unsigned char>(letter)) != 0;
      hold("Key Shift", shift);
      wait(shift ? 3 : 0);
      press("Key " + key);
      hold("Key Shift", false);
      wait(shift ? 3 : 0);
    }
  }
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    return session.core().service<emu::MemoryDomains>()->main_memory()->peek(address);
  }
  [[nodiscard]] int word(std::uint32_t address) const {
    return static_cast<std::int16_t>((peek(address) << 8) | peek(address + 1));
  }
  // Steers the pointer, watching where the system has it.
  void point_at(int x, int y) {
    const auto& definition = session.controller();
    const auto step = [](int away) {
      const int size = std::abs(away) > 80 ? 12 : std::abs(away) > 20 ? 4 : std::min(std::abs(away), 1);
      return away < 0 ? -size : size;
    };
    for (int tries = 0; tries < 900 && (word(kMouseX) != x || word(kMouseY) != y); ++tries) {
      input.set_axis(definition.find_axis("Mouse X").value(), step(x - word(kMouseX)));
      input.set_axis(definition.find_axis("Mouse Y").value(), step(y - word(kMouseY)));
      wait(1);
      input.set_axis(definition.find_axis("Mouse X").value(), 0);
      input.set_axis(definition.find_axis("Mouse Y").value(), 0);
      wait(3);
    }
    CHECK(word(kMouseX) == x);
    CHECK(word(kMouseY) == y);
  }
  void click(int times = 1) {
    for (int i = 0; i < times; ++i) {
      press("Mouse Left");
    }
  }
  [[nodiscard]] std::string application() const {
    std::string name;
    for (int i = 0; i < std::min<int>(peek(kApplicationName), 31); ++i) {
      name.push_back(static_cast<char>(peek(kApplicationName + 1 + static_cast<std::uint32_t>(i))));
    }
    return name;
  }
  // Until that program runs and has had time to draw.
  bool wait_for(const std::string& name, int longest) {
    constexpr int kStep = 20;
    constexpr int kDrawing = 900;
    for (int frames = 0; frames < longest; frames += kStep) {
      if (application() == name) {
        wait(kDrawing);
        return true;
      }
      wait(kStep);
    }
    return false;
  }
};

std::ptrdiff_t whites(const host::Session& session, int row, int from, int count) {
  return std::ranges::count(session.core().video().row(row).subspan(static_cast<std::size_t>(from),
                                                                    static_cast<std::size_t>(count)),
                            kWhite);
}

// The Finder's screen: a white menu bar with a line under it, and the grey desktop, a pixel on and a pixel off.
void check_desktop(const host::Session& session) {
  CHECK(session.core().video().width == kWidth);
  CHECK(session.core().video().height == kHeight);
  CHECK(whites(session, 2, 250, 200) == 200);
  CHECK(whites(session, 19, 250, 200) == 0);
  CHECK(whites(session, 330, 200, 200) == 100);
}

bool contains(const std::vector<std::uint8_t>& bytes, std::string_view text) {
  return !std::ranges::search(bytes, text, [](std::uint8_t byte, char letter) {
            return byte == static_cast<std::uint8_t>(letter);
          }).empty();
}

} // namespace

TEST_CASE("Macintosh: every model starts to the Finder, takes typing and repeats itself from a state (local)",
          "[mac]") {
  struct Case {
    const char* model;
    const char* system;
  };
  const Case machine = GENERATE(Case{"128k", kSystem11}, Case{"512k", kSystem11}, Case{"512ke", kSystem30},
                                Case{"plus", kSystem603}, Case{"se", kSystem603});
  CAPTURE(machine.model);
  auto session = make_session(machine.model);
  session->insert_media(kDriveA, local_file(std::string("sl/") + machine.system), "system.img");
  User user(*session);
  REQUIRE(user.wait_for("Finder", 4000));
  check_desktop(*session);

  // The disk's icon chosen, typing names the disk.
  user.point_at(470, 40);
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
  const auto* media = session->core().service<emu::MediaBay>();
  const auto written = media->written(kDriveA, 0);
  REQUIRE(written);
  CHECK(contains(written->image, "Vitrine 42"));

  session->load_state(state);
  CHECK(rename() == expected);
}

TEST_CASE("Macintosh: a frame is 130,240 clocks, and the sound is as long as the picture (local)", "[mac]") {
  for (const char* model : {"128k", "plus", "se"}) {
    CAPTURE(model);
    auto session = make_session(model);
    const auto* debug = session->core().service<emu::Debuggable>();
    User user(*session);
    user.wait(1);
    const auto start = debug->total_cycles();
    std::size_t samples = 0;
    constexpr int kFrames = 600;
    int loudest = 0;
    for (int i = 0; i < kFrames; ++i) {
      user.wait(1);
      const auto sound = session->core().audio();
      samples += sound.samples.size() / 2;
      for (const auto sample : sound.samples) {
        loudest = std::max(loudest, std::abs(static_cast<int>(sample)));
      }
    }
    // a frame ends at the end of an instruction
    constexpr long long kFrameClocks = 352 * 370;
    CHECK(std::llabs(static_cast<long long>(debug->total_cycles() - start) - kFrames * kFrameClocks) < 200);
    // 600 frames at 7,833,600 / 130,240 a second
    const auto rate = static_cast<long long>(emu::kAudioSampleRate);
    const long long expected = rate * kFrames * kFrameClocks / 7833600;
    CHECK(std::llabs(static_cast<long long>(samples) - expected) <= 2);
    CHECK(loudest > 10000);  // the beep at power-on
  }
}

TEST_CASE("Macintosh: original disks run past their protection (local)", "[mac]") {
  struct Case {
    const char* disk;
    const char* application;
  };
  const Case title = GENERATE(Case{"sl/mac_flop_orig/lodrun10/lode runner.moof", "Lode Runner"},
                              Case{"sl/mac_flop_orig/darkcstl10/dark castle v1.0 - disk 1.moof", "Data A"});
  CAPTURE(title.disk);
  auto session = make_session("512k");
  session->insert_media(kDriveA, local_file(title.disk), "original.moof");
  User user(*session);
  CHECK(user.wait_for(title.application, 3000));
  CHECK(session->core().service<emu::MediaBay>()->inserted(kDriveA));  // (one that fails puts its disk out)
}

TEST_CASE("Macintosh Plus: a program starts from the second drive (local)", "[mac][.slow]") {
  auto session = make_session("plus");
  session->insert_media(kDriveA, local_file(std::string("sl/") + kSystem603), "system.img");
  session->insert_media(kDriveB, local_file("sl/mac_flop_orig/mexcel100/microsoft excel v1.00 - disk 1.moof"),
                        "excel.moof");
  User user(*session);
  REQUIRE(user.wait_for("Finder", 4000));
  user.wait(800);
  user.point_at(470, 96);
  user.click(2);
  user.wait(700);
  user.point_at(60, 95);
  user.click(2);
  CHECK(user.wait_for("Microsoft Excel", 1500));
  CHECK(session->core().service<emu::MediaBay>()->inserted(kDriveB));
}

TEST_CASE("Macintosh: the Plus and the SE start from a SCSI hard disk (local)", "[mac]") {
  const std::string model = GENERATE("plus", "se");
  CAPTURE(model);
  auto session = make_session(model);
  session->insert_media(kHardDisk, local_file("vitrine-hd/system603.hda"), "system603.hda");
  User user(*session);
  REQUIRE(user.wait_for("Finder", 4000));
  check_desktop(*session);
  CHECK_FALSE(session->core().service<emu::MediaBay>()->inserted(kDriveA));
}

TEST_CASE("Macintosh: an 800K disk is refused by a machine with 400K drives (local)", "[mac]") {
  auto session = make_session("512k");
  CHECK_THROWS(session->insert_media(kDriveA, std::vector<std::uint8_t>(800 * 1024), "blank.img"));
  auto plus = make_session("plus");
  CHECK_NOTHROW(plus->insert_media(kDriveA, std::vector<std::uint8_t>(800 * 1024), "blank.img"));
}

} // namespace vitrine::cores
