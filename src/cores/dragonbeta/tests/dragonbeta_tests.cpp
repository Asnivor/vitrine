// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Dragon Beta: its picture and its keyboard's shift registers without its ROMs; and with them (local only,
// tests/data/local/firmware/dragonbeta and tests/data/local/dragonbeta) OS-9 Level 2 from its own disk.

#include "cores/dragonbeta/keyboard.h"
#include "cores/dragonbeta/machine.h"
#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/runner.h"
#include "host/session.h"
#include "host/typing/typist.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;
using cores::dragonbeta::Machine;

// ---- the machine without its ROMs ----

// A ROM whose processor does nothing, and a character ROM with one character, 1, whose lines are &F0.
cores::dragonbeta::Config idle_config() {
  cores::dragonbeta::Config config;
  config.boot_rom.assign(0x4000, 0x12);  // NOP
  config.boot_rom[0x3FFE] = 0xE0;        // reset: &E000
  config.boot_rom[0x3FFF] = 0x00;
  config.boot_rom[0x2000] = 0x20;  // BRA to itself
  config.boot_rom[0x2001] = 0xFE;
  config.character_rom.assign(0x2000, 0);
  std::fill_n(config.character_rom.begin() + 16, 16, std::uint8_t{0xF0});
  return config;
}

void poke(Machine& machine, std::uint16_t address, std::uint8_t value) { machine.cpu_write(0, address, value); }

void set_video(Machine& machine, std::uint8_t mode, const std::array<std::uint8_t, 14>& registers) {
  poke(machine, 0xFCC3, 0x00);
  poke(machine, 0xFCC2, 0xFF);  // port B's directions
  poke(machine, 0xFCC3, 0x04);
  poke(machine, 0xFCC2, mode);
  for (std::size_t i = 0; i < registers.size(); ++i) {
    poke(machine, 0xFC80, static_cast<std::uint8_t>(i));
    poke(machine, 0xFC81, registers[i]);
  }
}

void run_fields(Machine& machine, int count) {
  for (int i = 0; i < count; ++i) {
    machine.execute_frame(true);
    (void)machine.end_audio_frame();
  }
}

std::uint32_t dot(const Machine& machine, int x, int y) {
  const auto at = static_cast<std::size_t>(y) * Machine::kPictureWidth + static_cast<std::size_t>(x);
  return machine.picture()[at] & 0xFFFFFF;
}

constexpr std::uint32_t kBlack = 0x000000, kDarkRed = 0x800000, kDarkGreen = 0x008000, kRed = 0xFF0000,
                        kGreen = 0x00FF00, kBlue = 0x0000FF;
// the graphics' screens start at the 40th line after the vertical sync, the text's at the 42nd
constexpr int kGraphicsTop = 2 * (40 - Machine::kPictureTop);
constexpr int kTextTop = 2 * (42 - Machine::kPictureTop);
constexpr int kLeft40 = 16;
constexpr int kTextLeft40 = 32, kTextLeft80 = 40; // a character later

constexpr std::array<std::uint8_t, 14> kText40 = {55, 40, 46, 0x35, 30, 2, 25, 27, 0x50, 9, 0x20, 9, 0, 0};
constexpr std::array<std::uint8_t, 14> kText80 = {111, 80, 90, 0x3A, 30, 2, 25, 27, 0x50, 9, 0x20, 9, 0, 0};
constexpr std::array<std::uint8_t, 14> kGraphics40 = {55, 40, 46, 0x35, 38, 0, 32, 34, 0, 7, 0x20, 0, 0, 0};
constexpr std::array<std::uint8_t, 14> kInterlaced40 = {55, 40, 46, 0x35, 76, 4, 64, 68, 3, 6, 0x20, 0, 0, 0};

} // namespace

TEST_CASE("Dragon Beta: text in 40 and 80 columns, with its attributes", "[dragonbeta]") {
  Machine machine(idle_config());
  machine.ram[0] = 1;
  machine.ram[1] = 1 << 3 | 2;  // red on green
  machine.ram[2] = 0;
  machine.ram[3] = 0x40 | 1 << 3 | 2;  // underlined
  set_video(machine, 0x08, kText40);
  run_fields(machine, 3);
  CHECK(dot(machine, kTextLeft40, kTextTop) == kDarkRed);
  CHECK(dot(machine, kTextLeft40 + 7, kTextTop + 19) == kDarkRed);
  CHECK(dot(machine, kTextLeft40 + 8, kTextTop) == kDarkGreen);
  CHECK(dot(machine, kTextLeft40 - 1, kTextTop) == kBlack);
  CHECK(dot(machine, kTextLeft40, kTextTop - 1) == kBlack);
  CHECK(dot(machine, kTextLeft40 + 16, kTextTop + 17) == kDarkGreen);
  CHECK(dot(machine, kTextLeft40 + 16, kTextTop + 18) == kDarkRed);
  CHECK(machine.last_frame_ticks() / Machine::kLineTicks == 312);

  set_video(machine, 0x28, kText80);
  run_fields(machine, 3);
  CHECK(dot(machine, kTextLeft80, kTextTop) == kDarkRed);
  CHECK(dot(machine, kTextLeft80 + 3, kTextTop) == kDarkRed);
  CHECK(dot(machine, kTextLeft80 + 4, kTextTop) == kDarkGreen);
  CHECK(dot(machine, kTextLeft80 + 8, kTextTop + 18) == kDarkRed);
  CHECK(dot(machine, kTextLeft80 - 1, kTextTop) == kBlack);
}

TEST_CASE("Dragon Beta: a flashing character changes every ten fields", "[dragonbeta]") {
  Machine machine(idle_config());
  machine.ram[0] = 1;
  machine.ram[1] = 0x80 | 1 << 3 | 2;
  set_video(machine, 0x08, kText40);
  run_fields(machine, 2);
  int changes = 0;
  auto before = dot(machine, kTextLeft40, kTextTop);
  for (int i = 0; i < 40; ++i) {
    run_fields(machine, 1);
    const auto now = dot(machine, kTextLeft40, kTextTop);
    changes += now != before ? 1 : 0;
    before = now;
  }
  CHECK(changes == 4);
}

TEST_CASE("Dragon Beta: graphics of two, four and sixteen colours", "[dragonbeta]") {
  Machine machine(idle_config());
  poke(machine, 0xFCA0, 0);
  poke(machine, 0xFCA1, 9);
  poke(machine, 0xFCA2, 10);
  poke(machine, 0xFCA3, 12);

  // four: a dot's low bit is the first byte's
  machine.ram[0] = 0b1010'0000;
  machine.ram[1] = 0b1100'0000;
  set_video(machine, 0x10, kGraphics40);
  run_fields(machine, 3);
  CHECK(dot(machine, kLeft40, kGraphicsTop) == kBlue);
  CHECK(dot(machine, kLeft40 + 2, kGraphicsTop) == kGreen);
  CHECK(dot(machine, kLeft40 + 4, kGraphicsTop) == kRed);
  CHECK(dot(machine, kLeft40 + 6, kGraphicsTop) == kBlack);

  // two: the first byte's dots come first
  machine.ram[0] = 0b1000'0000;
  machine.ram[1] = 0b0000'0001;
  set_video(machine, 0x14, kGraphics40);
  run_fields(machine, 3);
  CHECK(dot(machine, kLeft40, kGraphicsTop) == kRed);
  CHECK(dot(machine, kLeft40 + 1, kGraphicsTop) == kBlack);
  CHECK(dot(machine, kLeft40 + 14, kGraphicsTop) == kBlack);
  CHECK(dot(machine, kLeft40 + 15, kGraphicsTop) == kRed);

  // sixteen: colour 9 (bits 0 and 3), then 10 (bits 1 and 3)
  machine.ram[0] = 0b0100'1000;
  machine.ram[1] = 0b1100'0000;
  set_video(machine, 0x00, kGraphics40);
  run_fields(machine, 3);
  CHECK(dot(machine, kLeft40, kGraphicsTop) == kRed);
  CHECK(dot(machine, kLeft40 + 3, kGraphicsTop) == kRed);
  CHECK(dot(machine, kLeft40 + 4, kGraphicsTop) == kGreen);
}

TEST_CASE("Dragon Beta: an interlaced screen's two fields have rows of their own", "[dragonbeta]") {
  Machine machine(idle_config());
  poke(machine, 0xFCA0, 0);
  poke(machine, 0xFCA1, 9);
  std::ranges::fill(machine.ram, std::uint8_t{0});
  machine.ram[0] = 0xFF;  // the first line
  machine.ram[6] = 0xFF;  // and the fourth
  set_video(machine, 0x14, kInterlaced40);
  run_fields(machine, 6);
  std::vector<int> lit;
  for (int y = 0; y < Machine::kPictureHeight; ++y) {
    if (dot(machine, kLeft40, y) == kRed) {
      lit.push_back(y);
    }
  }
  REQUIRE(lit.size() == 2);
  CHECK(lit[0] == kGraphicsTop);
  CHECK(lit[1] == kGraphicsTop + 3);
}

TEST_CASE("Dragon Beta: every key is at a place of its own, and on the on-screen keyboard", "[dragonbeta]") {
  std::vector<int> places;
  std::vector<std::string> names;
  for (const auto& key : cores::dragonbeta::keys()) {
    places.push_back(key.row * 7 + key.bit);
    names.emplace_back(key.control);
  }
  std::ranges::sort(places);
  CHECK(std::ranges::adjacent_find(places) == places.end());
  CHECK(places.back() == 69);
  for (const auto& row : cores::dragonbeta::keyboard_rows()) {
    for (const auto& cap : row.keys) {
      INFO(cap.control);
      CHECK((cap.control.empty() || std::ranges::find(names, cap.control) != names.end()));
      std::erase(names, cap.control);
      names.emplace_back(cap.control);  // (SHIFT is there twice)
    }
  }
}

// ---- with them ----

namespace {

std::filesystem::path local(const char* folder) {
  return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local" / folder;
}

std::filesystem::path disk_named(std::string_view part) {
  if (std::filesystem::is_directory(local("dragonbeta"))) {
    for (const auto& file : std::filesystem::directory_iterator(local("dragonbeta"))) {
      if (file.path().filename().string().find(part) != std::string::npos) {
        return file.path();
      }
    }
  }
  return {};
}

bool have_all() {
  return std::filesystem::exists(local("firmware/dragonbeta") / "beta_bt.rom") && !disk_named("System Disk").empty();
}

std::vector<std::uint8_t> bytes_of(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

host::SessionOptions options() {
  static host::FirmwareManager firmware(local("firmware/dragonbeta"),
                                        std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions session_options;
  session_options.firmware = firmware.provider(cores::find_core("dragonbeta")->firmware());
  return session_options;
}

std::unique_ptr<host::Session> machine_with_system(const char* ram = "256K") {
  const auto* factory = cores::find_core("dragonbeta");
  emu::SettingsValues sync(factory->sync_schema());
  sync.set("ram", ram);
  sync.set("printer", true);
  auto session =
      std::make_unique<host::Session>(*factory, sync, emu::SettingsValues(factory->settings_schema()), options());
  auto* bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  (void)bay->add(0, bytes_of(disk_named("System Disk")), "system.dmk");
  return session;
}

void run(host::Session& session, int frames) {
  const auto idle = session.make_input();
  for (int i = 0; i < frames; ++i) {
    session.run_frame(idle);
  }
}

// Whether the memory has a run of characters as the text screen keeps them, an attribute after each.
bool shows(host::Session& session, std::string_view text) {
  auto* ram = session.core().service<emu::MemoryDomains>()->find("RAM");
  REQUIRE(ram != nullptr);
  for (std::uint64_t at = 0; at + 2 * text.size() <= ram->size(); at += 2) {
    std::size_t matched = 0;
    while (matched < text.size() && ram->peek(at + 2 * matched) == static_cast<std::uint8_t>(text[matched])) {
      ++matched;
    }
    if (matched == text.size()) {
      return true;
    }
  }
  return false;
}

bool wait_for(host::Session& session, std::string_view text, int frames) {
  for (int i = 0; i < frames; i += 25) {
    if (shows(session, text)) {
      return true;
    }
    run(session, 25);
  }
  return shows(session, text);
}

void type(host::Session& session, std::string_view script) {
  host::Typist typist(session.core(), "dragonbeta");
  typist.type(script);
  auto input = session.make_input();
  while (typist.busy()) {
    typist.fill(input);
    session.run_frame(input);
  }
}

} // namespace

TEST_CASE("Dragon Beta: OS-9 Level 2 starts, runs commands, prints and writes to its disk (local)", "[dragonbeta]") {
  if (!have_all()) {
    SKIP("The Dragon Beta's ROMs and disks are not in tests/data/local");
  }
  auto session = machine_with_system();
  REQUIRE(wait_for(*session, "Time ?", 3000));
  CHECK(shows(*session, "OS-9 Level 2 V1.2"));
  type(*session, "84/12/01 10:00:00\n");
  REQUIRE(wait_for(*session, "Shell", 300));
  REQUIRE(wait_for(*session, "OS9:", 300));

  type(*session, "mfree\n");
  CHECK(wait_for(*session, "Total:   33   204k", 1500));

  type(*session, "echo a;echo b_=+*?\n");
  CHECK(wait_for(*session, "b_=+*?", 1500));

  auto* printer = session->core().service<emu::Printer>();
  REQUIRE(printer != nullptr);
  type(*session, "echo hello>/p\n");
  std::string printed;
  constexpr int kLongest = 1500; // the image has its sectors in plain order, and OS-9 reads one in each turn
  for (int i = 0; i < kLongest && printed.size() < 5; ++i) {
    run(*session, 1);
    for (const auto byte : printer->printed()) {
      printed.push_back(static_cast<char>(byte));
    }
  }
  CHECK(printed.starts_with("hello"));

  // a new folder: the second processor writes the disk
  type(*session, "makdir vitrine\n");
  run(*session, 1500);
  auto* bay = session->core().service<emu::MediaBay>();
  const auto written = bay->written(0, 0);
  REQUIRE(written.has_value());
  CHECK(written->extension == "hfe");
  const auto medium = media::open_medium(written->image, "system.hfe");
  REQUIRE(!medium.volumes.empty());
  REQUIRE(medium.volumes[0].files != nullptr);
  const auto files = medium.volumes[0].files->list();
  CHECK(std::ranges::any_of(files, [](const auto& file) { return file.name == "vitrine" && file.folder; }));
  // and the second drive reads what was saved
  (void)bay->add(1, written->image, "copy.hfe");
  type(*session, "dir /d1\n");
  CHECK(wait_for(*session, "vitrine", 1500));
}

TEST_CASE("Dragon Beta: OS-9 starts in 128K and in 768K (local)", "[dragonbeta]") {
  if (!have_all()) {
    SKIP("The Dragon Beta's ROMs and disks are not in tests/data/local");
  }
  for (const char* ram : {"128K", "768K"}) {
    INFO(ram);
    auto session = machine_with_system(ram);
    CHECK(wait_for(*session, "Time ?", 2500));
  }
}

TEST_CASE("Dragon Beta: replays deterministically from a savestate (local)", "[dragonbeta]") {
  if (!have_all()) {
    SKIP("The Dragon Beta's ROMs and disks are not in tests/data/local");
  }
  const auto* factory = cores::find_core("dragonbeta");
  const emu::SettingsValues sync(factory->sync_schema());
  const auto report = host::verify_determinism(*factory, sync, 300, 1, options());
  INFO(report.check << " at frame " << report.frame << ": " << report.detail);
  CHECK(report.passed);

  // and in the middle of loading OS-9
  auto session = machine_with_system();
  run(*session, 420);
  const auto state = session->save_state();
  const auto hash = [&] {
    std::uint64_t sum = 14695981039346656037ull;
    for (int i = 0; i < 300; ++i) {
      run(*session, 1);
      const auto picture = session->core().video();
      for (int n = 0; n < picture.pitch * picture.height; n += 7) {
        sum = (sum ^ picture.pixels[n]) * 1099511628211ull;
      }
    }
    return sum;
  };
  const auto first = hash();
  session->load_state(state);
  CHECK(hash() == first);
  CHECK(wait_for(*session, "Time ?", 3000));
}
