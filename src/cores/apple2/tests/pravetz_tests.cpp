// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/apple2/firmware.h"
#include "cores/apple2/keyboard.h"
#include "cores/registry.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <string>

using namespace vitrine;

namespace {

const auto kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

std::unique_ptr<host::Session> machine(std::string_view model, bool disk_card = false) {
  const auto* factory = cores::find_core("apple2");
  REQUIRE(factory != nullptr);
  static host::FirmwareManager firmware(kLocal / "firmware", {});
  host::SessionOptions options;
  options.firmware = firmware.provider(factory->firmware());
  if (disk_card && !options.firmware("apple2.disk2")) {
    SKIP("No local Disk II boot PROM");
  }
  emu::SettingsValues sync(factory->sync_schema());
  emu::SettingsValues settings(factory->settings_schema());
  sync.set_from_string("model", model);
  sync.set("disk_card", disk_card);
  settings.set_from_string("colour", "White");
  try {
    return std::make_unique<host::Session>(*factory, sync, settings, options);
  } catch (const std::runtime_error& error) {
    if (std::string_view(error.what()).starts_with("Apple II requires ")) {
      SKIP(error.what());
    }
    throw;
  }
}

void run(host::Session& session, int frames) {
  const auto idle = session.make_input();
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(idle);
  }
}

void press(host::Session& session, const std::string& name, bool shift = false) {
  auto input = session.make_input();
  const auto key = session.core().controller().find_button(name);
  INFO(name);
  REQUIRE(key);
  input.set_pressed(*key, true);
  if (shift) {
    input.set_pressed(session.core().controller().find_button("Key Shift").value(), true);
  }
  session.run_frame(input);
  run(session, 2);
}

void type(host::Session& session, std::string_view text) {
  for (const char c : text) {
    press(session, c == ' '    ? "Key Space"
                   : c == '\n' ? "Key Return"
                               : std::string("Key ") + c);
  }
}

// The text page as the codes behind the characters, with bit 7 cleared.
std::string screen(host::Session& session) {
  const auto* ram = session.core().service<emu::MemoryDomains>()->main_memory();
  std::string text;
  for (int row = 0; row < 24; ++row) {
    for (int column = 0; column < 40; ++column) {
      const int address = 0x400 + 128 * (row % 8) + 40 * (row / 8) + column;
      text.push_back(static_cast<char>(ram->peek(static_cast<std::size_t>(address)) & 0x7F));
    }
    text.push_back('\n');
  }
  return text;
}

} // namespace

TEST_CASE("The Pravetz keys give KOI-7 codes, with the 82's letters on the signs' codes", "[apple2][pravetz]") {
  using namespace cores::apple2;
  const auto key = [](std::string_view name) {
    return *std::find_if(std::begin(kPravetzKeys), std::end(kPravetzKeys),
                         [&](const PravetzKey& candidate) { return candidate.name == name; });
  };
  // The 8M's keys give Latin letters until KIR or its lock is down.
  CHECK(pravetz_code(key("A"), false, false, false, false) == 'A');
  CHECK(pravetz_code(key("A"), false, true, false, false) == 'a');
  CHECK(pravetz_code(key("A"), false, false, true, false) == 'a');
  CHECK(pravetz_code(key("A"), false, true, true, false) == 'a');
  CHECK(pravetz_code(key("Left Bracket"), false, false, false, false) == '[');
  CHECK(pravetz_code(key("Left Bracket"), false, true, false, false) == '{');
  // The 82's give Cyrillic until LAT or its lock is.
  CHECK(pravetz_code(key("A"), true, false, false, false) == 'a');
  CHECK(pravetz_code(key("A"), true, true, false, false) == 'A');
  CHECK(pravetz_code(key("A"), true, false, true, false) == 'A');
  CHECK(pravetz_code(key("Left Bracket"), true, false, false, false) == '[');
  CHECK(pravetz_code(key("Left Bracket"), true, true, false, false) == '{');
  CHECK(pravetz_code(key("C"), true, false, false, true) == 3);
  CHECK(pravetz_code(key("1"), true, true, false, false) == '!');
}

TEST_CASE("The Pravetz keyboards show every key they have", "[apple2][pravetz]") {
  using namespace cores::apple2;
  for (const bool pravetz_82 : {true, false}) {
    std::set<std::string> shown;
    for (const auto& row : pravetz_keyboard_rows(pravetz_82)) {
      for (const auto& cap : row.keys) {
        shown.insert(cap.control);
      }
    }
    for (const auto& key : kPravetzKeys) {
      const bool arrow = std::string_view(key.name) == "Left" || std::string_view(key.name) == "Right";
      if ((pravetz_82 ? key.on_82 : key.on_8m) && !(pravetz_82 && arrow)) {
        INFO(key.name);
        CHECK(shown.contains(key_name(key.name)));
      }
    }
    CHECK(shown.contains("Reset"));
    CHECK(shown.contains("Key Shift Lock"));
    CHECK(shown.contains("Key Repeat") == pravetz_82);
  }
}

TEST_CASE("The Pravetz 82 and 8M start with their Cyrillic banner and answer BASIC (local)",
          "[apple2][pravetz][local]") {
  for (const std::string model : {"Pravetz82", "Pravetz8M"}) {
    DYNAMIC_SECTION(model) {
      auto session = machine(model);
      run(*session, 90);
      INFO(screen(*session));
      // PRAVETS in Cyrillic, which KOI-7 has at the lower-case codes
      CHECK(screen(*session).find("prawec") != std::string::npos);
      REQUIRE(screen(*session).find(']') != std::string::npos);
      type(*session, "PRINT 6");
      press(*session, "Key Colon", true); // the asterisk
      type(*session, "7\n");
      run(*session, 10);
      INFO(screen(*session));
      CHECK(screen(*session).find("\n42") != std::string::npos);
      // A Cyrillic string goes in and comes back out of a PRINT.
      const auto state = session->save_state();
      type(*session, "PRINT ");
      press(*session, "Key 2", true);
      press(*session, "Key Shift Lock");
      type(*session, "BGD");
      press(*session, "Key 2", true);
      type(*session, "\n");
      run(*session, 10);
      INFO(screen(*session));
      CHECK(screen(*session).find("\nbgd") != std::string::npos);
      const auto digest = session->digest();
      session->load_state(state);
      type(*session, "PRINT ");
      press(*session, "Key 2", true);
      press(*session, "Key Shift Lock");
      type(*session, "BGD");
      press(*session, "Key 2", true);
      type(*session, "\n");
      run(*session, 10);
      CHECK(session->digest() == digest);
    }
  }
}

TEST_CASE("DOS 3.3 catalogues on the Pravetz 82 and 8M (local)", "[apple2][pravetz][local]") {
  const auto path = kLocal / "apple2/os/Apple DOS v3.3 (1980)(Apple).do";
  if (!std::filesystem::exists(path)) {
    SKIP("No local DOS 3.3 disk");
  }
  for (const std::string model : {"Pravetz82", "Pravetz8M"}) {
    DYNAMIC_SECTION(model) {
      auto session = machine(model, true);
      std::ifstream file(path, std::ios::binary);
      const std::vector<std::uint8_t> data{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
      session->insert_media(0, data, path.filename().string());
      run(*session, 60 * 20);
      INFO(screen(*session));
      REQUIRE(screen(*session).find(']') != std::string::npos);
      type(*session, "CATALOG\n");
      run(*session, 60 * 5);
      INFO(screen(*session));
      CHECK(screen(*session).find("DISK VOLUME") != std::string::npos);
      CHECK(screen(*session).find("HELLO") != std::string::npos);
    }
  }
}
