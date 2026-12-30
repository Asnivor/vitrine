// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Galaksija core: both models boot to BASIC's prompt (local firmware), BASIC answers a typed
// line, states round-trip and replay deterministically, and a cassette loads through the ROM's OLD
// command (local TOSEC media).

#include "cores/galaksija/galaksija.h"
#include "cores/galaksija/tape.h"
#include "cores/shared/tests/local_session.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdio>
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <initializer_list>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace vitrine;

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

std::unique_ptr<host::Session> boot(const std::string& model = "Galaksija",
                                    std::initializer_list<std::pair<const char*, const char*>> settings = {}) {
  const auto* f = cores::find_core("galaksija");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw(kLocal / "firmware", {});
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", model);
  for (const auto& [k, v] : f->model_sync_defaults(model)) {
    sync.set(k, v);
  }
  for (const auto& [k, v] : settings) {
    sync.set_from_string(k, v);
  }
  return cores::start_or_skip(*f, sync, o);
}

void run(host::Session& session, int frames) {
  const auto idle = session.make_input();
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(idle);
  }
}

void press(host::Session& session, std::initializer_list<std::string> names, int frames = 4) {
  auto input = session.make_input();
  for (const auto& name : names) {
    const auto button = session.controller().find_button(name);
    REQUIRE(button.has_value());
    input.set_pressed(*button, true);
  }
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(input);
  }
  input.clear();
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(input);
  }
}

void type(host::Session& session, const std::string& text) {
  for (char c : text) {
    if (c == '\n') {
      press(session, {"Key Enter"});
    } else if (c == ' ') {
      press(session, {"Key Space"});
    } else if (c == '*') {
      press(session, {"Key Shift", "Key :"});
    } else if (c == '"') {
      press(session, {"Key Shift", "Key 2"});
    } else if (c >= 'a' && c <= 'z') {
      press(session, {std::string("Key ") + static_cast<char>(c - 'a' + 'A')});
    } else {
      press(session, {std::string("Key ") + c});
    }
  }
}

std::string screen_text(host::Session& session) {
  auto* bus = session.core().service<emu::MemoryDomains>()->find("System Bus");
  std::string text;
  for (int row = 0; row < 16; ++row) {
    for (int col = 0; col < 32; ++col) {
      const std::uint8_t value = bus->peek(0x2800 + row * 32 + col);
      text += value >= 0x20 && value < 0x7F ? static_cast<char>(value) : ' ';
    }
    text += '\n';
  }
  return text;
}

std::size_t slot_of(host::Session& session, std::string_view id) {
  const auto slots = session.core().service<emu::MediaBay>()->slots();
  for (std::size_t index = 0; index < slots.size(); ++index) {
    if (slots[index].id == id) {
      return index;
    }
  }
  FAIL("no media slot " << id);
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::uint8_t peek(host::Session& session, std::uint16_t address) {
  return session.core().service<emu::MemoryDomains>()->find("System Bus")->peek(address);
}

void press_button(host::Session& session, std::string_view name, int frames = 4) {
  auto input = session.make_input();
  const auto button = session.controller().find_button(name);
  REQUIRE(button.has_value());
  input.set_pressed(*button, true);
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(input);
  }
  input.clear();
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(input);
  }
}

void insert_tape(host::Session& session, const std::filesystem::path& path) {
  auto* bay = session.core().service<emu::MediaBay>();
  const auto slot = slot_of(session, "tape");
  auto image = read_file(path);
  session.insert_media(slot, std::move(image), path.filename().string(), path.string());
  (void)bay;
}

} // namespace

TEST_CASE("Galaksija models boot to BASIC's prompt (local)", "[galaksija]") {
  for (const std::string model : {"Galaksija", "Galaksija Plus"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      run(*session, 150);
      const auto text = screen_text(*session);
      INFO(text);
      REQUIRE(text.find("READY") != std::string::npos);
      if (model == "Galaksija") {
        CHECK(text.find('>') != std::string::npos);
      }
      if (model == "Galaksija Plus") {
        CHECK(text.find("GALAKSIJA PLUS") != std::string::npos);
      }
      const auto picture = session->core().video();
      bool any_white = false;
      for (int y = 0; y < picture.height && !any_white; ++y) {
        for (std::uint32_t pixel : picture.row(y)) {
          if (pixel == 0xFFFFFFFFu) {
            any_white = true;
            break;
          }
        }
      }
      CHECK(any_white);
    }
  }
}

TEST_CASE("Galaksija BASIC answers a typed line on every model (local)", "[galaksija]") {
  for (const std::string model : {"Galaksija", "Galaksija Plus"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      run(*session, 150);
      type(*session, "PRINT 6*7\n");
      run(*session, 80);
      const auto text = screen_text(*session);
      INFO(text);
      CHECK(text.find("42") != std::string::npos);
    }
  }
}

TEST_CASE("Galaksija variants boot (local)", "[galaksija]") {
  const struct {
    const char* name;
    std::initializer_list<std::pair<const char*, const char*>> settings;
  } variants[] = {
      {"v29 Eling", {{"chargen", "Eling"}}},
      {"v28p", {{"rom_a", "v28p"}}},
      {"v28 without ROM B", {{"rom_a", "v28"}, {"rom_b", "false"}}},
      {"2K", {{"ram", "2"}}},
      {"54K", {{"ram", "54"}}},
  };
  for (const auto& variant : variants) {
    DYNAMIC_SECTION(variant.name) {
      auto session = boot("Galaksija", variant.settings);
      run(*session, 180);
      const auto text = screen_text(*session);
      INFO(text);
      REQUIRE(text.find("READY") != std::string::npos);
    }
  }
}

TEST_CASE("Galaksija states round-trip and replay deterministically (local)", "[galaksija]") {
  auto session = boot("Galaksija");
  run(*session, 80);
  const auto state = session->save_state();
  run(*session, 40);
  const auto expected = session->digest();
  session->load_state(state);
  run(*session, 40);
  CHECK(session->digest() == expected);
  session->load_state(state);
  run(*session, 5);
  const auto after = session->digest();
  session->load_state(state);
  run(*session, 5);
  CHECK(session->digest() == after);
}

TEST_CASE("Galaksija records BASIC SAVE and reloads it with OLD (local)",
          "[galaksija][galaksijatape][galaksijarecord]") {
  auto session = boot("Galaksija");
  run(*session, 150);
  auto* deck = session->core().service<emu::TapeDeckStatus>();
  const auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  const auto slot = slot_of(*session, "tape");
  session->insert_media(slot, blank->image, "blank.csw");

  press(*session, {"Record Tape"}, 6);
  type(*session, "10 PRINT 6*7\n");
  run(*session, 100);
  type(*session, "SAVE\n");
  run(*session, 200);
  const auto state = session->save_state();
  run(*session, 600);
  session->load_state(state);
  run(*session, 600);
  press(*session, {"Stop Tape"}, 6);

  auto* bay = session->core().service<emu::MediaBay>();
  const auto written = bay->written(slot, bay->current(slot).value_or(0));
  REQUIRE(written.has_value());

  auto fresh = boot("Galaksija");
  run(*fresh, 150);
  fresh->insert_media(slot, written->image, "saved.csw");
  type(*fresh, "OLD\n");
  run(*fresh, 20);
  press(*fresh, {"Play Tape"}, 6);
  run(*fresh, 900); // (the whole recording plays; OLD returns to READY at its end)
  INFO(screen_text(*fresh));
  type(*fresh, "RUN\n");
  run(*fresh, 100);
  const std::string screen = screen_text(*fresh);
  CHECK(screen.find("42") != std::string::npos);
}

TEST_CASE("Galaksija Plus records QSAVE and reloads it with QLOAD (local)", "[galaksija][galaksijatape]") {
  auto session = boot("Galaksija Plus");
  run(*session, 150);
  const auto blank = session->core().service<emu::TapeDeckStatus>()->blank_tape();
  REQUIRE(blank.has_value());
  const auto slot = slot_of(*session, "tape");
  session->insert_media(slot, blank->image, "blank.csw");
  press(*session, {"Record Tape"}, 6);
  type(*session, "10 PRINT 6*7\n");
  run(*session, 100);
  type(*session, "QSAVE \"T\"\n");
  run(*session, 1200);
  press(*session, {"Stop Tape"}, 6);
  auto* bay = session->core().service<emu::MediaBay>();
  const auto written = bay->written(slot, bay->current(slot).value_or(0));
  REQUIRE(written.has_value());

  auto fresh = boot("Galaksija Plus");
  run(*fresh, 150);
  fresh->insert_media(slot, written->image, "saved.csw");
  type(*fresh, "QLOAD\n");
  run(*fresh, 20);
  press(*fresh, {"Play Tape"}, 6);
  run(*fresh, 1300);
  type(*fresh, "RUN\n");
  run(*fresh, 100);
  CHECK(screen_text(*fresh).find("42") != std::string::npos);
}

TEST_CASE("Galaksija Plus QLOAD reads a fast tape, at once or as it plays (local)", "[galaksija][galaksijatape]") {
  const auto path = kLocal / "galaksija/tosec-2025/Galaksija/Galaksija Plus/Games/[GTP]/"
                             "Tetris (1988-07-21)(Obradovic, Dragoljub)(YU)(en)/"
                             "Tetris (1988-07-21)(Obradovic, Dragoljub)(YU)(en).gtp";
  if (!std::filesystem::exists(path)) {
    SKIP("Missing local Galaksija Plus tape");
  }
  const auto blocks = cores::galaksija::read_gtp(read_file(path));
  REQUIRE(blocks.size() == 2);
  const auto& program = blocks[1].data; // A5h, the block's number, the bytes and a checksum
  for (const bool at_once : {true, false}) {
    INFO(at_once);
    auto session = boot("Galaksija Plus", {{"accelerate", at_once ? "true" : "false"}});
    insert_tape(*session, path);
    run(*session, 150);
    type(*session, "QLOAD\n");
    run(*session, 20);
    press_button(*session, "Play Tape", 6);
    auto* bus = session->core().service<emu::MemoryDomains>()->find("System Bus");
    const auto loaded = [&] { return bus->peek(0x36A9) == program[2 + 0x36A9 - 0x2C36]; };
    int frame = 0;
    for (; frame < 2500 && !loaded(); ++frame) {
      run(*session, 1);
    }
    CHECK(loaded());
    CHECK((at_once ? frame < 700 : frame > 700));
  }
}

TEST_CASE("Galaksija OLD loads a TOSEC program (local)", "[galaksija]") {
  const auto path = kLocal / "galaksija/tosec-2025/Galaksija/Galaksija/Games/[GTP]/"
                              "Tetris (1988-07-21)(Obradovic, Dragoljub)(YU)(en)/"
                              "Tetris (1988-07-21)(Obradovic, Dragoljub)(YU)(en).gtp";
  if (!std::filesystem::exists(path)) {
    SKIP("Missing local Galaksija tape");
  }
  auto session = boot("Galaksija");
  const auto slot = slot_of(*session, "tape");
  std::vector<std::uint8_t> image;
  {
    std::ifstream file(path, std::ios::binary);
    image.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    REQUIRE_FALSE(image.empty());
  }
  session->insert_media(slot, std::move(image), path.filename().string(), path.string());
  run(*session, 150);
  type(*session, "OLD\n");
  run(*session, 20);
  press(*session, {"Play Tape"}, 6);
  auto* bus = session->core().service<emu::MemoryDomains>()->find("System Bus");
  bool loaded = false;
  for (int frame = 0; frame < 600 && !loaded; ++frame) {
    run(*session, 1);
    loaded = bus->peek(0x2C3A) == 0xC3; // Tetris's BASIC machine code at 0x2C3A
  }
  CHECK(loaded);
}


TEST_CASE("Galaksija Plus hi-res GRAPH and PLOT draw into the bitmap, and SOUND drives the AY (local)", "[galaksija]") {
  auto session = boot("Galaksija Plus");
  run(*session, 150);
  type(*session, "GRAPH\n");
  run(*session, 30);
  auto* bus = session->core().service<emu::MemoryDomains>()->find("System Bus");
  const std::uint16_t top = static_cast<std::uint16_t>(bus->peek(0x2A6A) | (bus->peek(0x2A6B) << 8));
  REQUIRE(top != 0);
  const std::uint16_t buffer = static_cast<std::uint16_t>(top + 0x20);
  // The Plus's GRAPH command leaves the display in hi-res mode: byte &FF is black, byte &00 white.
  bus->poke(buffer, 0xFF);
  run(*session, 2);
  CHECK(session->core().video().row(0)[64] == 0xFF000000u);
  bus->poke(buffer, 0x00);
  run(*session, 2);
  CHECK(session->core().video().row(0)[64] == 0xFFFFFFFFu);
  std::vector<std::uint8_t> before(0x1A00);
  for (std::size_t i = 0; i < before.size(); ++i) {
    before[i] = bus->peek(static_cast<std::uint64_t>(buffer + i));
  }
  type(*session, "PLOT 100,100\n");
  run(*session, 30);
  bool changed = false;
  for (std::size_t i = 0; i < before.size() && !changed; ++i) {
    changed = before[i] != bus->peek(static_cast<std::uint64_t>(buffer + i));
  }
  CHECK(changed);

  type(*session, "SOUND 7,62\n");
  type(*session, "SOUND 0,200\n");
  type(*session, "SOUND 8,15\n");
  run(*session, 20);
  int peak = 0;
  for (int frame = 0; frame < 10; ++frame) {
    run(*session, 1);
    for (std::int16_t sample : session->core().audio().samples) {
      peak = std::max(peak, std::abs(static_cast<int>(sample)));
    }
  }
  CHECK(peak > 100);
}

TEST_CASE("Galaksija accelerated and real-time tape loads give the same memory (local)", "[galaksija]") {
  const auto path = kLocal / "galaksija/tosec-2025/Galaksija/Galaksija/Demos/"
                              "Chariots of Fire (19xx)(Vujkov, Dragan)(YU)(en)/"
                              "Chariots of Fire (19xx)(Vujkov, Dragan)(YU)(en).gtp";
  if (!std::filesystem::exists(path)) {
    SKIP("Missing local Galaksija tape");
  }
  const auto image = read_file(path);
  REQUIRE(image.size() > 20);
  // The first block's 5-byte header, then the ROM loader's A5 start end header.
  const std::size_t length = image[1] | (static_cast<std::size_t>(image[2]) << 8);
  REQUIRE(length >= 5);
  const auto payload = std::span(image).subspan(5, length);
  REQUIRE(payload[0] == 0xA5);
  const std::uint16_t start = static_cast<std::uint16_t>(payload[1] | (payload[2] << 8));
  const std::uint16_t end = static_cast<std::uint16_t>(payload[3] | (payload[4] << 8));
  REQUIRE(end > start);

  const auto load = [&](bool accelerate, int frames) {
    auto session = boot("Galaksija", {{"accelerate", accelerate ? "true" : "false"}});
    insert_tape(*session, path);
    run(*session, 150);
    type(*session, "OLD\n");
    run(*session, 20);
    press_button(*session, "Play Tape", 6);
    run(*session, frames);
    return session;
  };
  auto fast = load(true, 120);
  auto slow = load(false, 1000);
  auto* fast_bus = fast->core().service<emu::MemoryDomains>()->find("System Bus");
  auto* slow_bus = slow->core().service<emu::MemoryDomains>()->find("System Bus");
  REQUIRE(fast_bus->peek(start) != 0x00);
  for (std::uint32_t address = start; address < end; ++address) {
    INFO("address " << std::hex << address);
    REQUIRE(fast_bus->peek(address) == slow_bus->peek(address));
  }
}

TEST_CASE("Galaksija accepts WAV and CSW tapes (local)", "[galaksija]") {
  const auto wav = kLocal / "galaksija/tosec-2025/Galaksija/Galaksija/Games/[WAV]/"
                            "Cross Chase (2018-10-29)(Caruso, Fabrizio)[6K][tiny]/"
                            "Cross Chase (2018-10-29)(Caruso, Fabrizio)[6K][tiny].wav";
  if (std::filesystem::exists(wav)) {
    auto session = boot("Galaksija");
    insert_tape(*session, wav);
    auto* deck = session->core().service<emu::TapeDeckStatus>();
    REQUIRE(deck != nullptr);
    CHECK(deck->loaded());
    CHECK(!deck->blocks().empty());
    press_button(*session, "Play Tape", 6);
    run(*session, 20);
    CHECK(deck->playing());
    CHECK(deck->position_seconds() > 0.0);
  } else {
    WARN("Missing local WAV tape");
  }

  const auto gtp = kLocal / "galaksija/tosec-2025/Galaksija/Galaksija/Demos/"
                            "Chariots of Fire (19xx)(Vujkov, Dragan)(YU)(en)/"
                            "Chariots of Fire (19xx)(Vujkov, Dragan)(YU)(en).gtp";
  if (std::filesystem::exists(gtp)) {
    const auto blocks = cores::galaksija::read_gtp(read_file(gtp));
    const auto csw = devices::write_csw(blocks);
    auto session = boot("Galaksija");
    auto* bay = session->core().service<emu::MediaBay>();
    const auto slot = slot_of(*session, "tape");
    session->insert_media(slot, csw, "chariots.csw", "chariots.csw");
    CHECK(bay->queue(slot).size() == 1);
    CHECK(session->core().service<emu::TapeDeckStatus>()->loaded());
  } else {
    WARN("Missing local GTP tape for the CSW test");
  }
}

TEST_CASE("Galaksija loads a .gal snapshot (local)", "[galaksija]") {
  const auto path = kLocal / "galaksija/tosec-2025/Galaksija/Galaksija/Games/[GAL]/"
                              "Tetris (1988-07-21)(Obradovic, Dragoljub)(YU)(en)/"
                              "Tetris (1988-07-21)(Obradovic, Dragoljub)(YU)(en).gal";
  if (!std::filesystem::exists(path)) {
    SKIP("Missing local Galaksija snapshot");
  }
  auto session = boot("Galaksija");
  auto* bay = session->core().service<emu::MediaBay>();
  const auto slot = slot_of(*session, "snapshot");
  session->insert_media(slot, read_file(path), path.filename().string(), path.string());
  CHECK(bay->queue(slot).size() == 1);
  run(*session, 20);
  const auto text = screen_text(*session);
  INFO(text);
  CHECK(text.find("TETRIS") != std::string::npos);
}

TEST_CASE("Galaksija on-screen keyboard has the machine's rows and legends", "[galaksija]") {
  auto session = boot("Galaksija");
  auto* osk = session->core().service<emu::OnScreenKeyboard>();
  REQUIRE(osk != nullptr);
  CHECK(osk->keyboard_style().shape == "galaksija");
  const auto rows = osk->keyboard_layout();
  REQUIRE(rows.size() == 5);
  REQUIRE(rows[0].keys.size() == 13);
  CHECK(rows[0].keys[0].label == "1");
  CHECK(rows[0].keys[8].label == "9");
  CHECK(rows[0].keys[9].label == "0");
  bool space = false, shift = false, enter = false;
  for (const auto& row : rows) {
    for (const auto& key : row.keys) {
      if (!key.control.empty()) {
        CHECK(session->controller().find_button(key.control).has_value());
      }
      if (key.label == "SPACE") {
        space = true;
        CHECK(key.width >= 3.0f);
      }
      if (key.label == "SHIFT") {
        shift = true;
      }
      if (key.label == "ENTER") {
        enter = true;
      }
    }
  }
  CHECK(space);
  CHECK(shift);
  CHECK(enter);
}

TEST_CASE("Galaksija declares its firmware dumps with valid SHA-1s", "[galaksija]") {
  const auto* factory = cores::find_core("galaksija");
  REQUIRE(factory != nullptr);
  const auto firmware = factory->firmware();
  REQUIRE(firmware.size() >= 8);
  for (const auto& requirement : firmware) {
    CHECK(!requirement.id.empty());
    REQUIRE(!requirement.known_dumps.empty());
    for (const auto& dump : requirement.known_dumps) {
      CHECK(dump.sha1.size() == 40);
      for (char c : dump.sha1) {
        CHECK(((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')));
      }
      CHECK(dump.size > 0);
    }
  }
}


TEST_CASE("Galaksija Plus loads and runs a TOSEC game in its hi-res mode (local)", "[galaksija]") {
  const auto path = kLocal / "galaksija/tosec-2025/Galaksija/Galaksija Plus/Games/[GTP]/"
                              "Svetleci Bicikli Plus (1986)(Balint, Nenad)(YU)/"
                              "Svetleci Bicikli Plus (1986)(Balint, Nenad)(YU).gtp";
  if (!std::filesystem::exists(path)) {
    SKIP("Missing local Galaksija Plus tape");
  }
  auto session = boot("Galaksija Plus");
  insert_tape(*session, path);
  run(*session, 150);
  type(*session, "OLD\n");
  run(*session, 20);
  press_button(*session, "Play Tape", 6);
  run(*session, 200);
  type(*session, "RUN\n");
  run(*session, 80);
  bool white = false;
  const auto picture = session->core().video();
  for (int y = 0; y < picture.height && !white; ++y) {
    for (std::uint32_t pixel : picture.row(y)) {
      if (pixel == 0xFFFFFFFFu) {
        white = true;
        break;
      }
    }
  }
  CHECK(white);
  auto* debug = session->core().service<emu::Debuggable>();
  REQUIRE(debug != nullptr);
  for (const auto& reg : debug->registers()) {
    if (reg.name == "IM") {
      CHECK(reg.value == 2);
    }
  }
}
