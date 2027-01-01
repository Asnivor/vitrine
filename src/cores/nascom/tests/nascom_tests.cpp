// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

const auto kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
const auto kFirmware = kLocal / "firmware";
const auto kTosec = kLocal / "nascom/tosec-2025/Nascom/I & II";

std::unique_ptr<host::Session> boot(const std::string& model = "Nascom 2", const std::string& monitor = "Nas-Sys 3",
                                    std::vector<std::pair<std::string, std::string>> extra = {}) {
  const auto* factory = cores::find_core("nascom");
  REQUIRE(factory != nullptr);
  static host::FirmwareManager firmware(kFirmware, {});
  host::SessionOptions options;
  options.firmware = firmware.provider(factory->firmware());
  for (const auto& requirement : factory->firmware()) {
    if (requirement.required && !firmware.resolve(requirement).found()) {
      SKIP("Local Nascom firmware is missing");
    }
  }
  emu::SettingsValues sync(factory->sync_schema());
  sync.set("model", model);
  sync.set("monitor", monitor);
  for (const auto& [key, value] : extra) {
    sync.set_from_string(key, value);
  }
  return std::make_unique<host::Session>(*factory, sync, emu::SettingsValues(factory->settings_schema()), options);
}

void run(host::Session& session, int frames) {
  const auto input = session.make_input();
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(input);
  }
}

void button(host::Session& session, std::string_view name, int hold = 6, int release = 6) {
  auto input = session.make_input();
  const auto index = session.controller().find_button(name);
  REQUIRE(index.has_value());
  input.set_pressed(*index, true);
  for (int frame = 0; frame < hold; ++frame) {
    session.run_frame(input);
  }
  input.set_pressed(*index, false);
  for (int frame = 0; frame < release; ++frame) {
    session.run_frame(input);
  }
}

void shifted_button(host::Session& session, std::string_view shift, std::string_view name, int hold = 6,
                    int release = 6) {
  auto input = session.make_input();
  const auto shift_index = session.controller().find_button(shift);
  const auto index = session.controller().find_button(name);
  REQUIRE(shift_index.has_value());
  REQUIRE(index.has_value());
  input.set_pressed(*shift_index, true);
  for (int frame = 0; frame < 2; ++frame) {
    session.run_frame(input);
  }
  input.set_pressed(*index, true);
  for (int frame = 0; frame < hold; ++frame) {
    session.run_frame(input);
  }
  input.set_pressed(*index, false);
  input.set_pressed(*shift_index, false);
  for (int frame = 0; frame < release; ++frame) {
    session.run_frame(input);
  }
}

void type(host::Session& session, std::string_view text) {
  for (const char c : text) {
    if (c == ' ') {
      button(session, "Key Space");
    } else if (c == '*') {
      shifted_button(session, "Key Shift", "Key Colon");
    } else if (c == '"') {
      shifted_button(session, "Key Shift", "Key 2");
    } else if (c == '!') {
      shifted_button(session, "Key Shift", "Key 1");
    } else if (c == '/') {
      button(session, "Key Slash");
    } else if (c == '.') {
      button(session, "Key Period");
    } else if (c == ',') {
      button(session, "Key Comma");
    } else if (c == '-') {
      button(session, "Key Minus");
    } else if (c == ';') {
      button(session, "Key Semicolon");
    } else {
      button(session, std::string("Key ") + static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    }
  }
}

std::string screen_text(host::Session& session) {
  auto* bus = session.core().service<emu::MemoryDomains>()->find("System Bus");
  std::string text;
  for (int row = 0; row < 16; ++row) {
    const std::uint64_t base = row == 0 ? 0x800 + 0x3CA : 0x800 + 0x00A + static_cast<std::uint64_t>(row - 1) * 64;
    for (int column = 0; column < 48; ++column) {
      const std::uint8_t code = bus->peek(base + static_cast<std::uint64_t>(column));
      text.push_back(code >= 32 && code < 127 ? static_cast<char>(code) : ' ');
    }
    text.push_back('\n');
  }
  return text;
}

bool screen_has(host::Session& session, std::string_view words) {
  return screen_text(session).find(words) != std::string::npos;
}

void enter_basic(host::Session& session) {
  button(session, "Key J");
  button(session, "Key Enter");
  run(session, 40);
  button(session, "Key Enter");
  run(session, 90);
}

std::optional<std::vector<std::uint8_t>> read_binary(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    return std::nullopt;
  }
  return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

void insert_file(host::Session& session, std::size_t slot, const std::filesystem::path& path) {
  const auto image = read_binary(path);
  if (!image) {
    SKIP("Missing local file " << path.string());
  }
  session.insert_media(slot, *image, path.filename().string());
}

} // namespace

TEST_CASE("Nascom: a .chr character set replaces and restores the character ROM", "[nascom][local]") {
  auto session = boot();
  auto* bay = session->core().service<emu::MediaBay>();
  const auto slots = bay->slots();
  const auto found = std::ranges::find_if(slots, [](const emu::MediaSlot& slot) { return slot.id == "character"; });
  REQUIRE(found != slots.end());
  const std::size_t slot = static_cast<std::size_t>(found - slots.begin());
  std::vector<std::uint8_t> characters(2048, 0xAA);
  session->insert_media(slot, characters, "test.chr");
  auto* domains = session->core().service<emu::MemoryDomains>();
  CHECK(domains->find("Character ROM")->peek(0) == 0xAA);
  session->eject_media(slot);
  CHECK(domains->find("Character ROM")->peek(0) != 0xAA);

  std::vector<std::uint8_t> graphics(4096, 0x55);
  session->insert_media(slot, graphics, "test-graphics.chr");
  CHECK(domains->find("Character ROM")->peek(2048) == 0x55);
}

TEST_CASE("Nascom: every model and monitor ROM boots to its prompt (local)", "[nascom][local]") {
  struct Case {
    const char* model;
    const char* monitor;
    const char* expected;
  };
  for (const auto& c : {Case{"Nascom 2", "Nas-Sys 3", "NAS-SYS 3"},
                        Case{"Nascom 2", "Nas-Sys 1", "NAS-SYS 1"},
                        Case{"Nascom 2", "Nas-Sys 3 (AVC)", "NAS-SYS 3"},
                        Case{"Nascom 1", "NasBug T4", "NASBUG 4"},
                        Case{"Nascom 1", "NasBug T1", ">"},
                        Case{"Nascom 1", "NasBug T2", ">"},
                        Case{"Nascom 1", "B-Bug", ">"}}) {
    DYNAMIC_SECTION(c.model << " " << c.monitor) {
      auto session = boot(c.model, c.monitor);
      run(*session, 150);
      INFO(screen_text(*session));
      CHECK(screen_has(*session, c.expected));
    }
  }
}

TEST_CASE("Nascom: a typed line is answered on both models (local)", "[nascom][local]") {
  SECTION("Nascom 2 BASIC") {
    auto session = boot("Nascom 2", "Nas-Sys 3");
    run(*session, 100);
    enter_basic(*session);
    type(*session, "PRINT 6*7");
    button(*session, "Key Enter");
    run(*session, 40);
    INFO(screen_text(*session));
    CHECK(screen_has(*session, "PRINT 6*7"));
    CHECK(screen_has(*session, "42"));
  }
  SECTION("Nascom 1 monitor: 15h + 15h = 2Ah (42)") {
    for (const char* monitor : {"NasBug T4", "B-Bug"}) {
      CAPTURE(monitor);
      auto session = boot("Nascom 1", monitor);
      run(*session, 120);
      type(*session, "A 15 15");
      button(*session, "Key Enter");
      run(*session, 30);
      INFO(screen_text(*session));
      CHECK(screen_has(*session, "002A"));
    }
  }
}

TEST_CASE("Nascom: the on-screen keyboard follows the machine's rows", "[nascom]") {
  for (const bool nascom2 : {true, false}) {
    CAPTURE(nascom2);
    auto session = boot(nascom2 ? "Nascom 2" : "Nascom 1", nascom2 ? "Nas-Sys 3" : "NasBug T4");
    const auto& controller = session->controller();
    auto* osk = session->core().service<emu::OnScreenKeyboard>();
    REQUIRE(osk != nullptr);
    const auto rows = osk->keyboard_layout();
    REQUIRE(rows.size() == 5);
    CHECK(osk->keyboard_style().shape == "nascom");
    REQUIRE(rows[0].keys.size() == 13);
    CHECK(rows[0].keys.front().label == "1");
    CHECK(rows[0].keys[9].label == "0");
    CHECK(rows[0].keys.back().label == (nascom2 ? "BACK" : "BACK SPACE"));
    REQUIRE(rows[1].keys.size() == (nascom2 ? 13u : 11u));
    CHECK(rows[1].keys.front().label == "Q");
    CHECK(rows[1].keys[9].label == "P");
    CHECK(rows[1].keys.back().label == (nascom2 ? "ENTER" : "NEW LINE"));
    CHECK(rows[2].keys.size() == 11);
    CHECK(rows[2].keys.front().label == "A");
    CHECK(rows[2].keys.back().label == ":");
    CHECK(rows[3].keys.size() == 11);
    CHECK(rows[3].keys.front().label == "SHIFT");
    CHECK(rows[3].keys.front().width > 1.5f);
    CHECK(rows[3].keys.back().label == "/");
    CHECK(rows[4].keys.back().label == "\xE2\x86\x92");
    const auto space = std::find_if(rows[4].keys.begin(), rows[4].keys.end(),
                                    [](const emu::KeyCap& key) { return key.control == "Key Space"; });
    REQUIRE(space != rows[4].keys.end());
    CHECK(space->width > 2.0f);
    int keys = 0;
    for (const auto& row : rows) {
      for (const auto& key : row.keys) {
        if (!key.control.empty()) {
          CHECK(controller.find_button(key.control).has_value());
          ++keys;
        }
      }
    }
    CHECK(keys == (nascom2 ? 54 : 51));
    const auto bindings = cores::find_core("nascom")->default_bindings();
    for (const auto& row : rows) {
      for (const auto& key : row.keys) {
        if (!key.control.empty()) {
          CHECK(bindings.contains(key.control));
        }
      }
    }
    CHECK(controller.find_button("Reset").has_value());
    CHECK(controller.find_button("Power").has_value());
    CHECK(controller.find_button("Play Tape").has_value());
  }
}

TEST_CASE("Nascom: the display has the machine's border and aspect (local)", "[nascom][local]") {
  auto session = boot("Nascom 2", "Nas-Sys 3");
  run(*session, 100);
  const auto picture = session->core().video();
  INFO("size " << picture.width << "x" << picture.height << " virtual " << picture.virtual_width << "x"
               << picture.virtual_height);
  CHECK(picture.width > 400);
  CHECK(picture.height > 280);
  CHECK(std::abs(picture.virtual_width * 3 - picture.virtual_height * 4) <= 4);
  int white = 0;
  int min_x = picture.width, max_x = -1, min_y = picture.height, max_y = -1;
  for (int y = 0; y < picture.height; ++y) {
    const auto row = picture.row(y);
    for (int x = 0; x < picture.width; ++x) {
      if (row[x] == 0xFFFFFFFFu) {
        ++white;
        min_x = std::min(min_x, x);
        max_x = std::max(max_x, x);
        min_y = std::min(min_y, y);
        max_y = std::max(max_y, y);
      }
    }
  }
  CAPTURE(white, min_x, min_y, max_x, max_y);
  CHECK(white > 200);
  // the boot banner sits inside the raster, with the black border around it
  CHECK(min_x > 8);
  CHECK(min_y > 8);
  CHECK(max_x < picture.width - 8);
  CHECK(max_y < picture.height - 8);
  CHECK(picture.row(0)[0] == 0xFF000000u);
  CHECK(picture.row(picture.height - 1)[picture.width - 1] == 0xFF000000u);
}

TEST_CASE("Nascom: RAM sizes, BASIC ROM mapping and video RAM (local)", "[nascom][local]") {
  auto small = boot("Nascom 2", "Nas-Sys 3", {{"ram", "8"}});
  auto* bus = small->core().service<emu::MemoryDomains>()->find("System Bus");
  bus->poke(0x1000, 0x5A);
  CHECK(bus->peek(0x1000) == 0x5A);
  bus->poke(0x2FFF, 0xA5);
  CHECK(bus->peek(0x2FFF) == 0xA5);
  CHECK(bus->peek(0x3000) == 0xFF);
  bus->poke(0x0800, 0x41);
  CHECK(bus->peek(0x0800) == 0x41);
  bus->poke(0x0000, 0x99);
  CHECK(bus->peek(0x0000) == 0x31);  // ROM ignores writes
  CHECK(bus->peek(0xE000) != 0xFF);  // BASIC ROM on the Nascom 2

  auto large = boot("Nascom 2", "Nas-Sys 3", {{"ram", "48"}});
  auto* large_bus = large->core().service<emu::MemoryDomains>()->find("System Bus");
  large_bus->poke(0x3000, 0x77);
  CHECK(large_bus->peek(0x3000) == 0x77);
  large_bus->poke(0xCFFF, 0x66);
  CHECK(large_bus->peek(0xCFFF) == 0x66);
  CHECK(large_bus->peek(0xD000) == 0xFF);

  auto one = boot("Nascom 1", "NasBug T4");
  auto* one_bus = one->core().service<emu::MemoryDomains>()->find("System Bus");
  CHECK(one_bus->peek(0xE000) == 0xFF);  // no BASIC ROM on the Nascom 1
}

TEST_CASE("Nascom: determinism and states round-trip (local)", "[nascom][local]") {
  auto first = boot("Nascom 2", "Nas-Sys 3");
  auto second = boot("Nascom 2", "Nas-Sys 3");
  run(*first, 70);
  const auto state = first->save_state();
  enter_basic(*first);
  type(*first, "PRINT 6*7");
  button(*first, "Key Enter");
  run(*first, 30);
  run(*second, 70);
  enter_basic(*second);
  type(*second, "PRINT 6*7");
  button(*second, "Key Enter");
  run(*second, 30);
  CHECK(first->digest() == second->digest());
  second->load_state(state);
  enter_basic(*second);
  type(*second, "PRINT 6*7");
  button(*second, "Key Enter");
  run(*second, 30);
  CHECK(first->digest() == second->digest());
  CHECK(first->save_state() == second->save_state());
}

TEST_CASE("Nascom: the silence has the right length and no sound (local)", "[nascom][local]") {
  auto session = boot("Nascom 2", "Nas-Sys 3");
  run(*session, 1);
  const auto audio = session->core().audio();
  CHECK(audio.frames() >= 956);
  CHECK(audio.frames() <= 960);
  for (const auto sample : audio.samples) {
    CHECK(sample == 0);
  }
}

TEST_CASE("Nascom: monitor R loads a TOSEC .cas and the program runs (local)", "[nascom][local]") {
  const auto path =
      kTosec / "Games/[CAS]/Breakout (1980)(Blue Label Software)/Breakout (1980)(Blue Label Software).cas";
  for (const char* baud : {"300", "1200"}) {
    DYNAMIC_SECTION("baud " << baud) {
      auto session = boot("Nascom 2", "Nas-Sys 3", {{"baud", baud}});
      run(*session, 100);
      insert_file(*session, 0, path);
      button(*session, "Key R");
      button(*session, "Key Enter");
      run(*session, 600);
      INFO(screen_text(*session));
      CHECK(screen_has(*session, "1000 0500"));
      auto* bus = session->core().service<emu::MemoryDomains>()->find("System Bus");
      CHECK(bus->peek(0x1000) == 0xEF);
      CHECK(bus->peek(0x1001) == 0x0C);
      CHECK(bus->peek(0x1500) == 0x3C);
      type(*session, "E1000");
      button(*session, "Key Enter");
      run(*session, 100);
      INFO(screen_text(*session));
      CHECK(screen_has(*session, "BLUE LABEL SOFTWARE"));
    }
  }
}

TEST_CASE("Nascom 1: monitor R loads a TOSEC .cas (local)", "[nascom][local]") {
  const auto path =
      kTosec / "Games/[CAS]/Breakout (1980)(Blue Label Software)/Breakout (1980)(Blue Label Software).cas";
  auto session = boot("Nascom 1", "NasBug T4");
  run(*session, 120);
  insert_file(*session, 0, path);
  button(*session, "Key R");
  button(*session, "Key Enter");
  run(*session, 400);
  INFO(screen_text(*session));
  CHECK(screen_has(*session, "1000 0500"));
  auto* bus = session->core().service<emu::MemoryDomains>()->find("System Bus");
  CHECK(bus->peek(0x1000) == 0xEF);
  CHECK(bus->peek(0x1001) == 0x0C);
  CHECK(bus->peek(0x1500) == 0x3C);
}

TEST_CASE("Nascom: accelerated and real-time loads give the same memory (local)", "[nascom][local]") {
  const auto path = kTosec / "Games/[CAS]/Intro (19xx)(-)/Intro (19xx)(-).cas";
  auto load = [&](bool accelerate) {
    auto session = boot("Nascom 2", "Nas-Sys 3", {{"accelerate", accelerate ? "true" : "false"}});
    run(*session, 100);
    insert_file(*session, 0, path);
    button(*session, "Key R");
    button(*session, "Key Enter");
    run(*session, accelerate ? 60 : 350);
    auto* bus = session->core().service<emu::MemoryDomains>()->find("System Bus");
    std::vector<std::uint8_t> data;
    for (std::uint64_t address = 0x10D6; address < 0x10D6 + 79; ++address) {
      data.push_back(bus->peek(address));
    }
    return data;
  };
  const auto fast = load(true);
  const auto real = load(false);
  REQUIRE(std::any_of(fast.begin(), fast.end(), [](std::uint8_t value) { return value != 0; }));
  CHECK(fast == real);
}

TEST_CASE("Nascom: a .nas snapshot loads into memory (local)", "[nascom][local]") {
  const auto path = kTosec / "Games/[NAS]/3D Maze (19xx)(-)/3D Maze (19xx)(-).nas";
  auto session = boot("Nascom 2", "Nas-Sys 3");
  run(*session, 100);
  insert_file(*session, 1, path);
  auto* bus = session->core().service<emu::MemoryDomains>()->find("System Bus");
  CHECK(bus->peek(0x1000) == 0x21);
  CHECK(bus->peek(0x1001) == 0xBF);
  CHECK(bus->peek(0x1002) == 0x1B);
  type(*session, "E1000");
  button(*session, "Key Enter");
  run(*session, 120);
  INFO(screen_text(*session));
  CHECK(screen_has(*session, "3D-MAZE"));
  CHECK(screen_has(*session, "LABYRENT"));
}

TEST_CASE("Nascom: monitor W records onto a blank tape and R reads it back (local)", "[nascom][local]") {
  const std::array<std::uint8_t, 16> payload{0xDE, 0xAD, 0xBE, 0xEF, 0x11, 0x22, 0x33, 0x44,
                                             0x55, 0x66, 0x77, 0x88, 0x99, 0xAA, 0xBB, 0xCC};
  auto source = boot("Nascom 2", "Nas-Sys 3", {{"baud", "1200"}});
  run(*source, 100);
  auto* bus = source->core().service<emu::MemoryDomains>()->find("System Bus");
  for (std::size_t index = 0; index < payload.size(); ++index) {
    bus->poke(0x1000 + index, payload[index]);
  }
  auto* deck = source->core().service<emu::TapeDeckStatus>();
  auto* bay = source->core().service<emu::MediaBay>();
  REQUIRE(deck != nullptr);
  REQUIRE(bay != nullptr);
  const auto slot = deck->media_slot();
  auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  source->insert_media(slot, blank->image, "blank.csw");
  button(*source, "Record Tape");
  REQUIRE(deck->tape_recording());
  type(*source, "W 1000 1010");
  button(*source, "Key Enter");
  run(*source, 500);
  button(*source, "Stop Tape");
  CHECK_FALSE(deck->tape_recording());
  const auto written = bay->written(slot, 0);
  REQUIRE(written.has_value());
  CHECK(written->extension == "csw");
  CHECK(written->image.size() > 100);

  auto target = boot("Nascom 2", "Nas-Sys 3", {{"baud", "1200"}});
  run(*target, 100);
  target->insert_media(slot, written->image, "saved.csw");
  button(*target, "Key R");
  button(*target, "Key Enter");
  run(*target, 400);
  INFO(screen_text(*target));
  auto* target_bus = target->core().service<emu::MemoryDomains>()->find("System Bus");
  for (std::size_t index = 0; index < payload.size(); ++index) {
    CHECK(target_bus->peek(0x1000 + index) == payload[index]);
  }
}

TEST_CASE("Nascom: BASIC CSAVE records a program and CLOAD reads it on a fresh machine (local)", "[nascom][local]") {
  auto source = boot("Nascom 2", "Nas-Sys 3", {{"baud", "1200"}});
  run(*source, 100);
  enter_basic(*source);
  type(*source, "10 PRINT 42");
  button(*source, "Key Enter");
  run(*source, 30);
  auto* deck = source->core().service<emu::TapeDeckStatus>();
  auto* bay = source->core().service<emu::MediaBay>();
  REQUIRE(deck != nullptr);
  REQUIRE(bay != nullptr);
  const auto slot = deck->media_slot();
  auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  source->insert_media(slot, blank->image, "blank.csw");
  button(*source, "Record Tape");
  CHECK(deck->tape_recording());
  type(*source, "CSAVE \"TEST\"");
  button(*source, "Key Enter");
  run(*source, 700);
  button(*source, "Stop Tape");
  CHECK_FALSE(deck->tape_recording());
  const auto written = bay->written(slot, 0);
  REQUIRE(written.has_value());
  CHECK(written->extension == "csw");

  auto target = boot("Nascom 2", "Nas-Sys 3", {{"baud", "1200"}});
  run(*target, 100);
  enter_basic(*target);
  target->insert_media(slot, written->image, "program.csw");
  type(*target, "CLOAD");
  button(*target, "Key Enter");
  run(*target, 700);
  INFO(screen_text(*target));
  type(*target, "RUN");
  button(*target, "Key Enter");
  run(*target, 60);
  INFO(screen_text(*target));
  CHECK(screen_has(*target, "42"));
}
