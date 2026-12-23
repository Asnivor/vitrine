// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/pc98/pc98.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>

namespace vitrine::cores {
namespace {

using Settings = std::vector<std::pair<std::string, std::string>>;

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
constexpr std::size_t kTrackBytes = 8 * 1024;

host::SessionOptions options() {
  static host::FirmwareManager manager(kLocal / "firmware", {});
  host::SessionOptions result;
  result.firmware = manager.provider(pc98_factory().firmware());
  return result;
}

bool has_firmware() {
  const auto firmware = options().firmware;
  return std::ranges::all_of(pc98_factory().firmware(), [&](const emu::FirmwareRequirement& file) {
    return !file.required || firmware(file.id).has_value();
  });
}

std::unique_ptr<host::Session> make(const Settings& settings) {
  const auto& factory = pc98_factory();
  emu::SettingsValues sync(factory.sync_schema());
  for (const auto& [name, value] : settings) {
    sync.set(name, value);
  }
  return std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options());
}

std::vector<std::uint8_t> load(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

void run(host::Session& session, int frames) {
  const auto input = session.make_input();
  for (int i = 0; i < frames; ++i) {
    session.run_frame(input, {});
  }
}

void type(host::Session& session, std::string_view text) {
  for (const char letter : text) {
    const std::string name = letter == ' ' ? "Key SPACE" : letter == '\n' ? "Key RETURN" : std::string("Key ") + letter;
    const auto button = session.core().controller().find_button(name);
    REQUIRE(button.has_value());
    auto input = session.make_input();
    input.set_pressed(*button, true);
    for (int i = 0; i < 4; ++i) {
      session.run_frame(input, {});
    }
    run(session, 6);
  }
}

std::uint32_t peek(host::Session& session, std::uint32_t address) {
  return session.core().service<emu::MemoryDomains>()->find("System Bus")->peek(address);
}

// The text screen's 8-bit characters, 80 a line; everything else is a full stop.
std::string text_screen(host::Session& session) {
  std::string result;
  for (std::uint32_t cell = 0; cell < 80 * 25; ++cell) {
    const std::uint32_t low = peek(session, 0xA0000 + cell * 2);
    const std::uint32_t high = peek(session, 0xA0001 + cell * 2);
    result += high == 0 && low >= 0x20 && low < 0x7F ? static_cast<char>(low) : '.';
  }
  return result;
}

// Each way that a processor of the machines can be had.
std::vector<Settings> machines() {
  return {{{"model", "vm"}, {"speed", "10"}},
          {{"model", "vm"}, {"speed", "8"}},
          {{"model", "ux"}, {"processor", "286"}},
          {{"model", "ux"}, {"processor", "v30"}}};
}

// A 1.2 MB disk that copies its first sector to the second, then puts each key typed on the screen. The BIOS loads the
// first sector at 1FC0:0000.
std::vector<std::uint8_t> boot_disk() {
  constexpr std::uint8_t kProgram[] = {
      0x8C, 0xC8, 0x8E, 0xC0, 0x8E, 0xD8, // mov ax,cs; mov es,ax; mov ds,ax
      0x31, 0xED,                         // xor bp,bp
      0xBB, 0x00, 0x04,                   // mov bx,1024 bytes
      0xB9, 0x00, 0x03,                   // mov cx,sector size 3, cylinder 0
      0xBA, 0x02, 0x00,                   // mov dx,head 0, sector 2
      0xB8, 0x90, 0x55,                   // mov ax,write with a seek, drive 0
      0xCD, 0x1B,                         // int 1Bh
      0x9C, 0x58, 0xA3, 0x00, 0x03,       // pushf; pop ax; mov [300h],ax
      0xB4, 0x0C, 0xCD, 0x18,             // text display on
      0x31, 0xFF,                         // xor di,di
      0xB8, 0x00, 0xA0, 0x8E, 0xC0,       // mov ax,A000h; mov es,ax
      0xB4, 0x00, 0xCD, 0x18,             // wait for a key
      0x30, 0xE4, 0xAB, 0xEB, 0xF7,       // xor ah,ah; stosw; again
  };
  std::vector<std::uint8_t> image(77 * 2 * kTrackBytes);
  std::ranges::copy(kProgram, image.begin());
  return image;
}

std::string name_of(const Settings& settings) {
  std::string result;
  for (const auto& [name, value] : settings) {
    result += name + "=" + value + " ";
  }
  return result;
}

} // namespace

TEST_CASE("Each PC-98 starts to BASIC and runs a typed line (local)", "[pc98]") {
  if (!has_firmware()) {
    SKIP("Local PC-98 ROMs unavailable");
  }
  for (const Settings& settings : machines()) {
    CAPTURE(name_of(settings));
    auto session = make(settings);
    run(*session, 1200);
    // It asks how many files there may be before it says what it is.
    type(*session, "\n");
    run(*session, 60);
    const std::string start = text_screen(*session);
    CAPTURE(start);
    CHECK(start.find("BASIC") != std::string::npos);
    type(*session, "PRINT 12345-345\n");
    run(*session, 30);
    const std::string answer = text_screen(*session);
    CAPTURE(answer);
    CHECK(answer.find(" 12000") != std::string::npos);
  }
}

TEST_CASE("Each PC-98 starts a disk, writes to it and reads the keyboard (local)", "[pc98]") {
  if (!has_firmware()) {
    SKIP("Local PC-98 ROMs unavailable");
  }
  const auto image = boot_disk();
  for (const Settings& settings : machines()) {
    CAPTURE(name_of(settings));
    auto session = make(settings);
    session->insert_media(0, image, "boot.hdm");
    run(*session, 1200);
    constexpr std::uint32_t kFlags = 0x1FF00;
    CHECK((peek(*session, kFlags) & 1) == 0);
    type(*session, "HELLO 98");
    CHECK(text_screen(*session).starts_with("hello 98"));
    const auto saved = session->core().service<emu::MediaBay>()->written(0, 0);
    REQUIRE(saved.has_value());
    REQUIRE(saved->image.size() == image.size());
    CHECK(std::equal(image.begin(), image.begin() + 1024, saved->image.begin() + 1024));
    CHECK(std::equal(image.begin(), image.begin() + 1024, saved->image.begin()));
  }
}

TEST_CASE("Each PC-98 replays exactly from a state (local)", "[pc98]") {
  if (!has_firmware()) {
    SKIP("Local PC-98 ROMs unavailable");
  }
  const auto disk = kLocal / "pc98/extracted/ys/ys.d88";
  for (Settings settings : machines()) {
    settings.emplace_back("sound", settings[1].second == "286" ? "86" : "26k");
    CAPTURE(name_of(settings));
    auto session = make(settings);
    if (std::filesystem::exists(disk)) {
      session->insert_media(0, load(disk), "ys.d88");
    }
    run(*session, 700);
    const auto state = session->save_state();
    const auto play = [&] {
      auto input = session->make_input();
      for (int i = 0; i < 400; ++i) {
        input.set_pressed(i % input.button_count(), i % 7 < 3);
        session->run_frame(input, {});
      }
      return session->digest();
    };
    const auto first = play();
    session->load_state(state);
    CHECK(play() == first);
  }
}

} // namespace vitrine::cores
