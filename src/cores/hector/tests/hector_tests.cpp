// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Micronique Hector core: every model boots to its menu; the keyboard types through the
// controller's buttons; the video modes and palette register draw into the border; the cassette
// loads real Interact/Hector tapes, records BASIC and loads it back on a fresh machine; the
// SN76477 and one-bit sound play; the Disc II and mini-disc controller paths read and write; and
// every model replays a savestate identically.

#include "cores/hector/hector.h"
#include "devices/storage/tape/formats/hector_tape/hector_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

namespace {

using namespace vitrine;

const auto kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
const auto kFirmware = kLocal / "firmware/hector";

const char* main_firmware_id(const std::string& model) {
  if (model == "interact") {
    return "hector.interact_interact.rom";
  }
  if (model == "hector1") {
    return "hector.hector1_hector1.rom";
  }
  if (model == "hec2hr") {
    return "hector.hec2hr_2hr.bin";
  }
  if (model == "victor") {
    return "hector.victor_victor.rom";
  }
  if (model == "hec2hrx") {
    return "hector.hec2hrx_hector2hrx.rom";
  }
  if (model == "hec2mdhrx") {
    return "hector.hec2mdhrx_mdic1.bin";
  }
  if (model == "hec2mx40") {
    return "hector.hec2mx40_mx40c_page0.rom";
  }
  if (model == "hec2mx80") {
    return "hector.hec2mx80_mx80c_page0.rom";
  }
  return "hector.hec2hrp_hector2hrp.rom";
}

bool have_fonts() { return std::filesystem::exists(kFirmware / "hec2hrp_hector2hrp.rom"); }

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::unique_ptr<host::Session> boot(const std::string& model = "hec2hrp", bool printer = false) {
  const auto& factory = cores::hector_factory();
  static host::FirmwareManager manager(kLocal / "firmware", {});
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  if (!options.firmware(main_firmware_id(model))) {
    SKIP("Missing local Hector firmware");
  }
  emu::SettingsValues sync(factory.sync_schema());
  sync.set("model", model);
  sync.set("printer", printer);
  return std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
}

void run(host::Session& session, int frames) {
  const auto input = session.make_input();
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(input, {true, true});
  }
}

void press(host::Session& session, const std::string& name, int frames = 5) {
  auto input = session.make_input();
  const auto button = session.controller().find_button(name);
  REQUIRE(button.has_value());
  input.set_pressed(*button, true);
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(input, {true, true});
  }
  input.set_pressed(*button, false);
  for (int frame = 0; frame < 4; ++frame) {
    session.run_frame(input, {true, true});
  }
}

void press_chord(host::Session& session, const std::vector<std::string>& names, int frames = 5) {
  auto input = session.make_input();
  for (const auto& name : names) {
    const auto button = session.controller().find_button(name);
    REQUIRE(button.has_value());
    input.set_pressed(*button, true);
  }
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(input, {true, true});
  }
  input.clear();
  for (int frame = 0; frame < 4; ++frame) {
    session.run_frame(input, {true, true});
  }
}

void type_line(host::Session& session, const std::string& line) {
  for (const char c : line) {
    if (c == ' ') {
      press(session, "Key Space");
    } else if (c == '"') {
      press_chord(session, {"Key Shift", "Key 2"});
    } else if (c == '*') {
      press(session, "Key *");
    } else {
      press(session, std::string("Key ") + static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    }
  }
}

// ---- the ROM fonts and the picture as text ----

std::map<std::string, char> font_low() {
  static const auto table = [] {
    std::map<std::string, char> out;
    const auto rom = read_file(kFirmware / "hec2hrp_hector2hrp.rom");
    if (rom.size() < 0x1000) {
      return out;
    }
    constexpr std::size_t kBase = 0x5da; // 5 bytes a character, five bits a row (left aligned)
    for (int code = 0x20; code < 0x60; ++code) {
      std::string key;
      for (int row = 0; row < 5; ++row) {
        key.push_back(static_cast<char>(rom[kBase + static_cast<std::size_t>(code) * 5 + row] >> 3));
      }
      out[key] = static_cast<char>(code);
    }
    return out;
  }();
  return table;
}

std::map<std::string, char> font_high() {
  static const auto table = [] {
    std::map<std::string, char> out;
    const auto rom = read_file(kFirmware / "hec2hrp_hector2hrp.rom");
    if (rom.size() < 0x1000) {
      return out;
    }
    constexpr std::size_t kBase = 0x7ce; // 9 bytes a character, seven rows of five bits
    for (int code = 0x20; code < 0x60; ++code) {
      std::string key;
      for (int row = 0; row < 7; ++row) {
        key.push_back(static_cast<char>(rom[kBase + static_cast<std::size_t>(code) * 9 + row] >> 3));
      }
      out[key] = static_cast<char>(code);
    }
    return out;
  }();
  return table;
}

std::map<std::string, char> font_wide() {
  static const auto table = [] {
    std::map<std::string, char> out;
    const auto rom = read_file(kFirmware / "hec2hrx_hector2hrx.rom");
    if (rom.size() < 0x3000) {
      return out;
    }
    constexpr std::size_t kBase = 0x1a78; // 7 bytes a character, seven bits a row
    for (int code = 0x20; code < 0x60; ++code) {
      std::string key;
      for (int row = 0; row < 7; ++row) {
        key.push_back(static_cast<char>(rom[kBase + static_cast<std::size_t>(code) * 7 + row] >> 1));
      }
      out[key] = static_cast<char>(code);
    }
    return out;
  }();
  return table;
}

enum class ScreenFont { Low, High, Wide };

std::string screen_text(host::Session& session, ScreenFont font_kind) {
  const auto view = session.core().video();
  constexpr int kBorder = 16;
  const bool high_resolution = font_kind != ScreenFont::Low;
  const bool wide = font_kind == ScreenFont::Wide;
  const int active_width = high_resolution ? 244 : 113;
  const int active_height = high_resolution ? 228 : 78;
  const int glyph_height = high_resolution ? 7 : 5;
  const int glyph_width = wide ? 7 : 5;
  const int cell_width = glyph_width + 1;
  if (view.width < kBorder + active_width || view.height < kBorder + active_height) {
    return {};
  }
  std::map<std::uint32_t, int> counts;
  for (int y = 0; y < active_height; ++y) {
    for (int x = 0; x < active_width; ++x) {
      ++counts[view.row(kBorder + y)[static_cast<std::size_t>(kBorder + x)]];
    }
  }
  std::uint32_t background = 0;
  int best = -1;
  for (const auto& [colour, count] : counts) {
    if (count > best) {
      best = count;
      background = colour;
    }
  }
  std::vector<std::vector<int>> grid(static_cast<std::size_t>(active_height),
                                     std::vector<int>(static_cast<std::size_t>(active_width), 0));
  for (int y = 0; y < active_height; ++y) {
    for (int x = 0; x < active_width; ++x) {
      grid[static_cast<std::size_t>(y)][static_cast<std::size_t>(x)] =
          view.row(kBorder + y)[static_cast<std::size_t>(kBorder + x)] != background ? 1 : 0;
    }
  }
  const auto& font = wide ? font_wide() : (high_resolution ? font_high() : font_low());
  std::string out;
  int y = 0;
  while (y < active_height) {
    bool blank = true;
    for (int x = 0; x < active_width && blank; ++x) {
      blank = grid[static_cast<std::size_t>(y)][static_cast<std::size_t>(x)] == 0;
    }
    if (blank) {
      ++y;
      continue;
    }
    const int top = y;
    while (y < active_height) {
      bool row_blank = true;
      for (int x = 0; x < active_width && row_blank; ++x) {
        row_blank = grid[static_cast<std::size_t>(y)][static_cast<std::size_t>(x)] == 0;
      }
      if (row_blank) {
        break;
      }
      ++y;
    }
    const int height = y - top;
    const int row_scale = wide && height >= 12 ? 2 : 1;
    if (height < glyph_height * row_scale) {
      continue;
    }
    std::string line;
    int best_matches = -1;
    for (int origin = 0; origin < cell_width; ++origin) {
      std::string candidate;
      int matches = 0;
      bool valid = true;
      for (int cell = origin; cell + glyph_width <= active_width; cell += cell_width) {
        std::string key;
        bool any = false;
        for (int row = 0; row < glyph_height; ++row) {
          int bits = 0;
          const int screen_row = top + row * row_scale;
          for (int column = 0; column < glyph_width; ++column) {
            const int bit = grid[static_cast<std::size_t>(screen_row)][static_cast<std::size_t>(cell + column)];
            bits = (bits << 1) | bit;
            any = any || bit != 0;
          }
          key.push_back(static_cast<char>(bits));
        }
        if (!any) {
          candidate += ' ';
          continue;
        }
        const auto it = font.find(key);
        if (it == font.end()) {
          valid = false;
          break;
        }
        candidate += it->second;
        ++matches;
      }
      if (valid && matches > best_matches) {
        best_matches = matches;
        line = candidate;
      }
    }
    while (!line.empty() && line.back() == ' ') {
      line.pop_back();
    }
    if (!line.empty()) {
      out += line;
      out += '\n';
    }
  }
  return out;
}

std::string screen_auto(host::Session& session, bool wide_model = false) {
  const auto view = session.core().video();
  if (view.width < 200) {
    return screen_text(session, ScreenFont::Low);
  }
  return screen_text(session, wide_model ? ScreenFont::Wide : ScreenFont::High);
}

void poke_program(host::Session& session, std::uint16_t address, const std::vector<std::uint8_t>& code) {
  auto* bus = session.core().service<emu::MemoryDomains>()->find("System Bus");
  REQUIRE(bus != nullptr);
  for (std::size_t i = 0; i < code.size(); ++i) {
    bus->poke(address + i, code[i]);
  }
  auto* debug = session.core().service<emu::Debuggable>();
  debug->set_register("IFF1", 0);
  debug->set_register("IFF2", 0);
  REQUIRE(debug->set_register("PC", address));
  REQUIRE(debug->set_register("Halted", 0));
}

void run_program(host::Session& session, const std::vector<std::uint8_t>& code, int frames,
                 std::vector<std::int16_t>* audio = nullptr, std::size_t* sample_frames = nullptr) {
  poke_program(session, 0x8000, code);
  auto input = session.make_input();
  if (audio != nullptr) {
    audio->clear();
  }
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(input, {true, true});
    if (audio != nullptr) {
      const auto view = session.core().audio();
      audio->insert(audio->end(), view.samples.begin(), view.samples.end());
      if (sample_frames != nullptr) {
        *sample_frames += view.frames();
      }
    }
  }
}

double rms(const std::vector<std::int16_t>& samples) {
  if (samples.empty()) {
    return 0.0;
  }
  double sum = 0;
  for (const auto sample : samples) {
    sum += static_cast<double>(sample) * sample;
  }
  return std::sqrt(sum / static_cast<double>(samples.size()));
}

std::uint32_t pixel(host::Session& session, int x, int y) {
  return session.core().video().row(y)[static_cast<std::size_t>(x)];
}

} // namespace

TEST_CASE("Hector models boot to their menus (local)", "[hector][hectorboot]") {
  if (!have_fonts()) {
    SKIP("Missing local Hector firmware");
  }
  struct Case {
    const char* model;
    ScreenFont font;
    std::vector<const char*> expect;
    int width;
    int height;
  };
  const Case cases[] = {
      {"interact", ScreenFont::Low, {"DEPRESS", "L TO LOAD TAPE"}, 145, 110},
      {"hector1", ScreenFont::Low, {"TAPEZ", "L:LECTURE K7", "M:MONITEUR"}, 145, 110},
      {"hec2hr", ScreenFont::High, {"HECTOR/ 2", "1 CASSETTE", "2 HECTOR/ 1", "MICRONIQUE"}, 276, 260},
      {"victor", ScreenFont::High, {"VICTOR II", "TAPEZ", "CASSETTE"}, 276, 260},
      {"hec2hrp", ScreenFont::High, {"HECTOR/ 2", "1 CASSETTE", "3 BASIC III", "MICRONIQUE"}, 276, 260},
      {"hec2hrx", ScreenFont::Wide, {"HECTOR HRX", "4 DISQUETTE", "5 HECTOR 1"}, 276, 260},
      {"hec2mdhrx", ScreenFont::Wide, {"HECTOR HRX", "4 DISQUETTE", "5 HECTOR 1"}, 276, 260},
      {"hec2mx40", ScreenFont::Wide, {"HECTOR MX", "7 BASIC 3X", "8 MONITRIX"}, 276, 260},
      {"hec2mx80", ScreenFont::Wide, {"HECTOR HRX", "5 ASSEMBLEX Z80", "7 MONITRIX"}, 276, 260},
  };
  for (const auto& c : cases) {
    DYNAMIC_SECTION(c.model) {
      auto session = boot(c.model);
      run(*session, 180);
      const auto text = screen_text(*session, c.font);
      INFO(text);
      for (const char* part : c.expect) {
        CHECK(text.find(part) != std::string::npos);
      }
      const auto view = session->core().video();
      CHECK(view.width == c.width);
      CHECK(view.height == c.height);
      CHECK(pixel(*session, 0, 0) == 0xFF000000u);
      CHECK(pixel(*session, view.width - 1, view.height - 1) == 0xFF000000u);
    }
  }
}

TEST_CASE("Hector BASIC printer output and BUSY state (local)", "[hector][printer]") {
  if (!have_fonts()) {
    SKIP("Missing local Hector firmware");
  }
  const auto print_hello = [](bool fitted) {
    auto session = boot("hec2hrp", fitted);
    REQUIRE((session->core().service<emu::Printer>() != nullptr) == fitted);
    run(*session, 180);
    press(*session, "Key 3");
    run(*session, 120);
    type_line(*session, "LPRINT \"HELLO\"");
    // The printer service keeps one frame's bytes: collect them frame by frame, from the Return that runs LPRINT.
    const auto* printer = session->core().service<emu::Printer>();
    std::string out;
    auto enter = session->make_input();
    enter.set_pressed(*session->controller().find_button("Key Return"), true);
    const auto idle = session->make_input();
    for (int frame = 0; frame < 120; ++frame) {
      session->run_frame(frame < 5 ? enter : idle);
      if (printer != nullptr) {
        for (const auto byte : printer->printed()) {
          out.push_back(static_cast<char>(byte));
        }
      }
    }
    return out;
  };
  // (the typed letters reach BASIC in lower case, and LPRINT ends the line with a carriage return)
  CHECK(print_hello(true) == "hello\r");
  CHECK(print_hello(false).empty());

  auto interact = boot("interact", true);
  CHECK(interact->core().service<emu::Printer>() == nullptr);
  run(*interact, 30);
}

TEST_CASE("Hector keyboard types through the controller on every model (local)", "[hector][hectorkeyboard]") {
  {
    auto session = boot("hec2hrp");
    run(*session, 180);
    press(*session, "Key 3");
    run(*session, 120);
    auto text = screen_text(*session, ScreenFont::High);
    REQUIRE(text.find("BASIC III") != std::string::npos);
    type_line(*session, "PRINT 6*7");
    press(*session, "Key Return");
    run(*session, 60);
    text = screen_text(*session, ScreenFont::High);
    INFO(text);
    CHECK(text.find("42") != std::string::npos);
  }
  {
    auto session = boot("hec2hr");
    run(*session, 180);
    press(*session, "Key 2");
    run(*session, 60);
    const auto text = screen_auto(*session);
    INFO(text);
    CHECK(text.find("HECTOR/ 1") != std::string::npos);
    CHECK(text.find("1 CASSETTE") != std::string::npos);
  }
  {
    auto session = boot("victor");
    run(*session, 180);
    press(*session, "Key R");
    run(*session, 60);
    const auto text = screen_auto(*session);
    INFO(text);
    CHECK(text.find("TAPEZ") != std::string::npos);
    CHECK(text.find("L POUR LIRE K7") != std::string::npos);
  }
  {
    auto session = boot("hector1");
    run(*session, 180);
    press(*session, "Key M");
    run(*session, 60);
    const auto text = screen_text(*session, ScreenFont::Low);
    INFO(text);
    CHECK(text.find("MONITEUR") != std::string::npos);
  }
  {
    const auto tape =
        kLocal / "hector/mame-sl/interact/interact/dogfight/dogfight (19xx)(interact electronics inc.).cin";
    if (!std::filesystem::exists(tape)) {
      SKIP("Missing local Interact tape");
    }
    auto session = boot("interact");
    run(*session, 180);
    session->insert_media(0, read_file(tape), tape.filename().string());
    press(*session, "Key L");
    run(*session, 30);
    CHECK(session->core().service<emu::TapeDeckStatus>()->playing());
  }
  for (const char* model : {"hec2hrx", "hec2mdhrx", "hec2mx40"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      run(*session, 180);
      press(*session, "Key 5");
      run(*session, 60);
      const auto text = screen_auto(*session, true);
      INFO(text);
      CHECK(text.find("HECTOR 1") != std::string::npos);
      CHECK(text.find("1 CASSETTE") != std::string::npos);
    }
  }
  {
    auto session = boot("hec2mx80");
    run(*session, 180);
    const auto before = session->digest();
    press(*session, "Key 5");
    run(*session, 60);
    CHECK(session->digest() != before);
  }
}

TEST_CASE("Hector video modes and palette register (local)", "[hector][hectorvideo]") {
  {
    auto session = boot("hector1");
    const std::vector<std::uint8_t> code{0xF3, 0x3E, 0x21, 0x32, 0x00, 0x10, 0x3E, 0x3A, 0x32,
                                         0x00, 0x18, 0x3E, 0xE4, 0x32, 0x00, 0x40, 0x18, 0xFE};
    run_program(*session, code, 10);
    const auto view = session->core().video();
    REQUIRE(view.width == 145);
    REQUIRE(view.height == 110);
    CHECK(pixel(*session, 16 + 0, 16 + 0) == 0xFFFF0000u);
    CHECK(pixel(*session, 16 + 1, 16 + 0) == 0xFF00FF00u);
    CHECK(pixel(*session, 16 + 2, 16 + 0) == 0xFF0000FFu);
    CHECK(pixel(*session, 16 + 3, 16 + 0) == 0xFFFFFFFFu);
    CHECK(pixel(*session, 0, 0) == 0xFF000000u);
  }
  {
    auto session = boot("hec2hrp");
    const std::vector<std::uint8_t> high_code{0xF3, 0x3E, 0x21, 0x32, 0x00, 0x10, 0x3E, 0x3A, 0x32,
                                              0x00, 0x18, 0x3E, 0xE4, 0x32, 0x00, 0xC0, 0x18, 0xFE};
    run_program(*session, high_code, 10);
    const auto view = session->core().video();
    REQUIRE(view.width == 276);
    REQUIRE(view.height == 260);
    CHECK(pixel(*session, 16 + 0, 16 + 0) == 0xFFFF0000u);
    CHECK(pixel(*session, 16 + 1, 16 + 0) == 0xFF00FF00u);
    CHECK(pixel(*session, 16 + 2, 16 + 0) == 0xFF0000FFu);
    CHECK(pixel(*session, 16 + 3, 16 + 0) == 0xFFFFFFFFu);
    CHECK(pixel(*session, 0, 0) == 0xFF000000u);
  }
  {
    auto session = boot("hec2hrp");
    // The BR switch at 0x0804 selects the 1.75 MHz low-resolution screen at 0x4000.
    const std::vector<std::uint8_t> low_code{0xF3, 0xAF, 0x32, 0x04, 0x08, 0x3E, 0x21, 0x32, 0x00, 0x10, 0x3E,
                                             0x3A, 0x32, 0x00, 0x18, 0x3E, 0xE4, 0x32, 0x00, 0x40, 0x18, 0xFE};
    run_program(*session, low_code, 10);
    const auto view = session->core().video();
    REQUIRE(view.width == 145);
    REQUIRE(view.height == 110);
    CHECK(pixel(*session, 16 + 0, 16 + 0) == 0xFFFF0000u);
    CHECK(pixel(*session, 16 + 3, 16 + 0) == 0xFFFFFFFFu);
  }
}

TEST_CASE("Hector MX 80c and MX 40c picture layouts (local)", "[hector][hector80c][hectorvideo]") {
  {
    auto session = boot("hec2mx80");
    run(*session, 180);
    const auto boot_view = session->core().video();
    REQUIRE(boot_view.width == 276);
    REQUIRE(boot_view.height == 260);
    const auto boot_text = screen_text(*session, ScreenFont::Wide);
    INFO(boot_text);
    CHECK(boot_text.find("HECTOR") != std::string::npos);
    CHECK(session->digest().video != 0);
  }

  {
    auto session = boot("hec2mx80");
    const std::vector<std::uint8_t> mode80_code{0xF3, 0x3E, 0x00, 0x32, 0x00, 0x08, 0x3E, 0x01,
                                                0xD3, 0x49, 0x18, 0xFE};
    run_program(*session, mode80_code, 10);

    auto* bus = session->core().service<emu::MemoryDomains>()->find("System Bus");
    REQUIRE(bus != nullptr);
    for (int y = 0; y < 228; ++y) {
      for (int x_byte = 0; x_byte < 64; ++x_byte) {
        const std::uint8_t gfx =
            (x_byte & 1) != 0 ? static_cast<std::uint8_t>(0xAA) : static_cast<std::uint8_t>(0x55);
        bus->poke(static_cast<std::uint16_t>(0xC000 + static_cast<std::size_t>(y) * 64 + x_byte), gfx);
      }
    }
    run(*session, 1);

    const auto view = session->core().video();
    REQUIRE(view.width == 519);
    REQUIRE(view.height == 260);
    CHECK(pixel(*session, 16 + 0, 16 + 0) == 0xFFFFFFFFu);
    CHECK(pixel(*session, 16 + 1, 16 + 0) == 0xFF000000u);
    CHECK(pixel(*session, 16 + 2, 16 + 0) == 0xFFFFFFFFu);
    CHECK(pixel(*session, 16 + 7, 16 + 0) == 0xFF000000u);
    CHECK(pixel(*session, 16 + 8, 16 + 0) == 0xFF000000u);
    CHECK(pixel(*session, 0, 0) == 0xFF000000u);
    CHECK(session->digest().video == 0x8c18ea29ad36bc94u);
  }

  {
    auto session = boot("hec2mx40");
    run(*session, 180);
    const auto boot_view = session->core().video();
    REQUIRE(boot_view.width == 276);
    REQUIRE(boot_view.height == 260);
    const auto boot_text = screen_text(*session, ScreenFont::Wide);
    INFO(boot_text);
    CHECK(boot_text.find("HECTOR") != std::string::npos);
    CHECK(boot_view.virtual_width == boot_view.width);
  }

  {
    auto session = boot("hec2mx40");
    const std::vector<std::uint8_t> mode40_code{0xF3, 0x3E, 0x00, 0x32, 0x00, 0x08, 0x18, 0xFE};
    run_program(*session, mode40_code, 10);
    auto* bus = session->core().service<emu::MemoryDomains>()->find("System Bus");
    REQUIRE(bus != nullptr);
    for (int x_byte = 0; x_byte < 64; ++x_byte) {
      bus->poke(static_cast<std::uint16_t>(0xC000 + x_byte),
                (x_byte & 1) != 0 ? static_cast<std::uint8_t>(0xAA) : static_cast<std::uint8_t>(0x55));
    }
    run(*session, 1);
    const auto view = session->core().video();
    REQUIRE(view.width == 276);
    REQUIRE(view.height == 260);
    CHECK(pixel(*session, 16 + 243, 16 + 227) == 0xFF000000u);
  }

  {
    auto session = boot("hec2mx80");
    run(*session, 180);
    press(*session, "Key 7");
    run(*session, 120);
    const std::string long_line(45, 'A');
    type_line(*session, long_line);
    press(*session, "Key Return");
    run(*session, 120);
    const auto view = session->core().video();
    REQUIRE(view.width == 519);
    REQUIRE(view.height == 260);
    int ink_after_column_40 = 0;
    for (int y = 16; y < 16 + 228; ++y) {
      for (int x = 16 + 240; x < 16 + 487; ++x) {
        ink_after_column_40 += (pixel(*session, x, y) & 0xFFFFFFu) != 0u ? 1 : 0;
      }
    }
    CHECK(ink_after_column_40 > 50);
  }

  {
    auto session = boot("hec2mx40");
    run(*session, 180);
    press(*session, "Key 8");
    run(*session, 120);
    type_line(*session, std::string(45, 'A'));
    press(*session, "Key Return");
    run(*session, 120);
    const auto view = session->core().video();
    REQUIRE(view.width == 276);
    REQUIRE(view.height == 260);
    const auto text = screen_text(*session, ScreenFont::Wide);
    INFO(text);
    CHECK(text.find(std::string(45, 'A')) == std::string::npos);
  }
}

TEST_CASE("Hector loads real Interact and Hector 1 cassettes (local)", "[hector][hectortape]") {
  const auto tape = kLocal / "hector/mame-sl/interact/interact/dogfight/dogfight (19xx)(interact electronics inc.).cin";
  if (!have_fonts() || !std::filesystem::exists(tape)) {
    SKIP("Missing local Hector firmware or tape");
  }
  for (const char* model : {"interact", "hector1"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      run(*session, 120);
      session->insert_media(0, read_file(tape), tape.filename().string());
      auto* deck = session->core().service<emu::TapeDeckStatus>();
      REQUIRE(deck->loaded());
      press(*session, "Key L");
      bool started = false;
      for (int frame = 0; frame < 4500; ++frame) {
        session->run_frame(session->make_input(), {true, true});
        if (deck->playing()) {
          started = true;
        } else if (started) {
          break;
        }
      }
      CHECK(started);
      run(*session, 60);
      const auto text = screen_text(*session, ScreenFont::Low);
      INFO(text);
      CHECK(text.find("LEFT PLAYER") != std::string::npos);
      CHECK(text.find("TYPE YOUR NAME") != std::string::npos);
    }
  }
}

TEST_CASE("Interact tapes load when L is typed (local)", "[hector][hectortape]") {
  const auto folder = kLocal / "hector/mame-sl/interact/interact";
  if (!have_fonts() || !std::filesystem::exists(folder)) {
    SKIP("Missing local Hector firmware or tapes");
  }
  for (const char* title : {"breakthr", "hangman", "knockdwn", "trailblz"}) {
    DYNAMIC_SECTION(title) {
      if (!std::filesystem::exists(folder / title)) {
        SKIP("Missing local Interact tape");
      }
      auto session = boot("interact");
      run(*session, 120);
      for (const auto& file : std::filesystem::directory_iterator(folder / title)) {
        session->insert_media(0, read_file(file.path()), file.path().filename().string());
        break;
      }
      const auto* deck = session->core().service<emu::TapeDeckStatus>();
      REQUIRE(deck->loaded());
      press(*session, "Key L");
      bool started = false;
      for (int frame = 0; frame < 60 * 240 && (deck->playing() || !started); ++frame) {
        session->run_frame(session->make_input(), {true, true});
        started = started || deck->playing();
        if (!started && frame > 600) {
          break;
        }
      }
      CHECK(started);
      run(*session, 60);
      const auto text = screen_text(*session, ScreenFont::Low);
      INFO(text);
      CHECK(text.find("DEPRESS") == std::string::npos);
    }
  }
}

TEST_CASE("Hector 2HR+ loads a TOSEC Hector 2HR .k7 to its title (local)", "[hector][hectortape]") {
  const auto tape = kLocal / "hector/tosec/Hector/2HR/Games/[K7]/Cross Bomber (2024-11-17)(Caruso, Fabrizio)/Cross "
                             "Bomber (2024-11-17)(Caruso, Fabrizio).k7";
  const auto bin = kLocal / "hector/tosec/Hector/2HR/Games/[BIN]/Cross Bomber (2024-11-17)(Caruso, Fabrizio)/Cross "
                            "Bomber (2024-11-17)(Caruso, Fabrizio).bin";
  if (!std::filesystem::exists(kFirmware / "hec2hrp_hector2hrp.rom") || !std::filesystem::exists(tape) ||
      !std::filesystem::exists(bin)) {
    SKIP("Missing local Hector 2HR+ firmware or tape");
  }
  auto session = boot("hec2hrp");
  run(*session, 180);
  session->insert_media(0, read_file(tape), tape.filename().string());
  auto* deck = session->core().service<emu::TapeDeckStatus>();
  press(*session, "Key 1");
  bool started = false;
  for (int frame = 0; frame < 3600; ++frame) {
    session->run_frame(session->make_input(), {true, true});
    if (deck->playing()) {
      started = true;
    } else if (started) {
      break;
    }
  }
  CHECK(started);
  run(*session, 60);
  auto* bus = session->core().service<emu::MemoryDomains>()->find("System Bus");
  const auto image = read_file(bin);
  CHECK(bus->peek(0x6000) == image[0]);
  CHECK(bus->peek(0x6001) == image[1]);
  CHECK(bus->peek(0x6002) == image[2]);
  int red = 0, cyan = 0;
  const auto view = session->core().video();
  for (int y = 0; y < view.height; ++y) {
    for (int x = 0; x < view.width; ++x) {
      const auto p = pixel(*session, x, y) & 0xFFFFFFu;
      red += p == 0xFF0000u ? 1 : 0;
      cyan += p == 0x00FFFFu ? 1 : 0;
    }
  }
  CHECK(red > 50);
  CHECK(cyan > 50);
}

TEST_CASE("Hector 2HR+ loads an Interact cassette with 2 then 1 (local)", "[hector][hectortape]") {
  const auto tape = kLocal / "hector/mame-sl/interact/interact/dogfight/dogfight (19xx)(interact electronics inc.).cin";
  if (!have_fonts() || !std::filesystem::exists(tape)) {
    SKIP("Missing local Hector firmware or tape");
  }
  auto session = boot("hec2hrp");
  run(*session, 180);
  session->insert_media(0, read_file(tape), tape.filename().string());
  auto* deck = session->core().service<emu::TapeDeckStatus>();
  press(*session, "Key 2");
  run(*session, 60);
  press(*session, "Key 1");
  bool started = false;
  for (int frame = 0; frame < 4500; ++frame) {
    session->run_frame(session->make_input(), {true, true});
    if (deck->playing()) {
      started = true;
    } else if (started) {
      break;
    }
  }
  CHECK(started);
  run(*session, 60);
  const auto text = screen_auto(*session);
  INFO(text);
  CHECK(text.find("LEFT PLAYER") != std::string::npos);
  CHECK(text.find("TYPE YOUR NAME") != std::string::npos);
}

TEST_CASE("Hector BASIC SAVE records a cassette that loads and runs on a fresh machine (local)",
          "[hector][hectorrecord]") {
  if (!have_fonts() || !std::filesystem::exists(kFirmware / "hec2hrp_hector2hrp.rom")) {
    SKIP("Missing local Hector firmware");
  }
  auto writer = boot("hec2hrp");
  run(*writer, 180);
  press(*writer, "Key 3");
  run(*writer, 120);
  auto* deck = writer->core().service<emu::TapeDeckStatus>();
  auto blank = deck->blank_tape();
  REQUIRE(blank);
  REQUIRE(blank->extension == "csw");
  writer->insert_media(0, blank->image, "blank.csw");
  type_line(*writer, "10 PRINT 6*7");
  press(*writer, "Key Return");
  run(*writer, 30);
  press(*writer, "Record Tape");
  type_line(*writer, "SAVE \"TEST\"");
  press(*writer, "Key Return");
  for (int frame = 0; frame < 2400 && deck->tape_recording(); ++frame) {
    writer->run_frame(writer->make_input(), {true, true});
  }
  REQUIRE_FALSE(deck->tape_recording());
  press(*writer, "Stop Tape");
  const auto written = writer->written_media();
  REQUIRE(written.size() == 1);
  REQUIRE(written.front().extension == "csw");
  REQUIRE(written.front().image.size() > 500);

  auto reader = boot("hec2hrp");
  run(*reader, 180);
  press(*reader, "Key 3");
  run(*reader, 120);
  reader->insert_media(0, written.front().image, "readback.csw");
  auto* read_deck = reader->core().service<emu::TapeDeckStatus>();
  type_line(*reader, "LOAD \"TEST\"");
  press(*reader, "Key Return");
  bool started = false;
  for (int frame = 0; frame < 3600; ++frame) {
    reader->run_frame(reader->make_input(), {true, true});
    if (read_deck->playing()) {
      started = true;
    } else if (started) {
      break;
    }
  }
  REQUIRE(started);
  run(*reader, 60);
  type_line(*reader, "RUN");
  press(*reader, "Key Return");
  run(*reader, 60);
  const auto text = screen_text(*reader, ScreenFont::High);
  INFO(text);
  CHECK(text.find("42") != std::string::npos);
}

TEST_CASE("Hector sound: SN76477, one-bit sound and frame length (local)", "[hector][hectorsound]") {
  if (!have_fonts()) {
    SKIP("Missing local Hector firmware");
  }
  const std::vector<std::uint8_t> beeper_code{0xF3, 0xAF, 0x32, 0x00, 0x18, 0x06, 0x14, 0x10, 0xFE, 0x3E, 0x80,
                                              0x32, 0x00, 0x18, 0x06, 0x14, 0x10, 0xFE, 0xC3, 0x01, 0x80};
  auto beeper_session = boot("hec2hrp");
  std::vector<std::int16_t> beeper_audio;
  run_program(*beeper_session, beeper_code, 30, &beeper_audio);
  CHECK(rms(beeper_audio) > 100.0);

  const std::vector<std::uint8_t> sn_code{0xF3, 0x3E, 0x40, 0x32, 0x02, 0x28, 0xAF, 0x32, 0x02, 0x28, 0x18, 0xFE};
  auto sn_session = boot("hec2hrp");
  std::vector<std::int16_t> sn_audio;
  run_program(*sn_session, sn_code, 30, &sn_audio);
  CHECK(rms(sn_audio) > 100.0);

  auto timing = boot("hec2hrp");
  const auto idle = timing->make_input();
  std::size_t frames50 = 0;
  for (int frame = 0; frame < 600; ++frame) {
    timing->run_frame(idle, {false, true});
    frames50 += timing->core().audio().frames();
  }
  CHECK(frames50 == 576000);
  auto interact = boot("interact");
  const auto idle60 = interact->make_input();
  std::size_t frames60 = 0;
  for (int frame = 0; frame < 600; ++frame) {
    interact->run_frame(idle60, {false, true});
    frames60 += interact->core().audio().frames();
  }
  CHECK(frames60 == 480000);
}

TEST_CASE("Hector controls: the on-screen keyboard, paddles and bindings (local)", "[hector][hectorosk]") {
  auto session = boot("hec2hrp");
  const auto* osk = session->core().service<emu::OnScreenKeyboard>();
  REQUIRE(osk != nullptr);
  const auto rows = osk->keyboard_layout();
  REQUIRE(rows.size() == 5);
  CHECK(rows[0].keys.size() == 13);
  CHECK(rows[1].keys.size() == 14);
  CHECK(rows[2].keys.size() == 12);
  CHECK(rows[3].keys.size() == 12);
  CHECK(rows[4].keys.size() == 2);
  CHECK(rows[0].keys.front().label == "1");
  CHECK(rows[0].keys[0].alt == ">");
  CHECK(rows[0].keys[1].label == "2");
  CHECK(rows[0].keys[1].alt == "\"");
  CHECK(rows[0].keys.back().label == "<--");
  CHECK(rows[1].keys.front().label == "TAB");
  CHECK(rows[1].keys[1].label == "A");
  CHECK(rows[1].keys[2].label == "Z");
  CHECK(rows[2].keys.front().label == "CAPS LOCK");
  CHECK(rows[2].keys[1].label == "Q");
  CHECK(rows[2].keys.back().label == "RETURN");
  CHECK(rows[3].keys.front().label == "SHIFT");
  CHECK(rows[3].keys[1].label == "W");
  CHECK(rows[3].keys[9].label == "/");
  CHECK(rows[3].keys[10].label == ";");
  CHECK(rows[4].keys[1].label == "SPACE");
  CHECK(rows[4].keys[1].width == 8.0f);
  CHECK(rows[0].keys.back().width == 1.5f);
  CHECK(rows[3].keys.front().sticky);
  CHECK(rows[3].keys.front().modifier);
  for (const auto& row : rows) {
    for (const auto& key : row.keys) {
      if (!key.control.empty()) {
        INFO(key.control);
        CHECK(session->controller().find_button(key.control).has_value());
      }
    }
  }
  for (const char* control : {"Key A",    "Key Z",    "Key W",   "Key M",    "Key /",     "Key .",      "Key ,",
                              "Key +",    "P1 Up",    "P1 Fire", "P1 Pot +", "P1 Pot -",  "P2 Up",      "P2 Fire",
                              "P2 Pot +", "P2 Pot -", "Reset",   "Power",    "Play Tape", "Record Tape"}) {
    INFO(control);
    CHECK(session->controller().find_button(control).has_value());
  }
  auto interact = boot("interact");
  const auto interact_rows = interact->core().service<emu::OnScreenKeyboard>()->keyboard_layout();
  for (const auto& row : interact_rows) {
    for (const auto& key : row.keys) {
      if (key.label == "/" || key.label == "." || key.label == ",") {
        CHECK(key.alt.empty());
      }
    }
  }
  REQUIRE(interact_rows.size() == 5);
  CHECK(interact_rows[1].keys.front().label == "Q"); // the French machines' is A, after Tab
  CHECK(interact_rows[2].keys.front().label == "A");
  CHECK(interact_rows[4].keys[2].label == "SPACE");

  const auto bindings = cores::hector_factory().default_bindings();
  for (const auto& button : session->controller().buttons()) {
    if (button.category == "Keyboard" || button.category == "Joystick 1" || button.category == "Joystick 2") {
      INFO(button.name);
      CHECK(bindings.contains(button.name));
    }
  }
  CHECK(bindings.at("Key A") == "Q");
  CHECK(bindings.at("Key Q") == "A");
  CHECK(bindings.at("Key M") == ";");
  CHECK(bindings.at("Key Shift") == "Left Shift, Right Shift");
  CHECK(bindings.at("Key Space") == "Space");

  auto* bus = session->core().service<emu::MemoryDomains>()->find("System Bus");
  // DI; loop: LD A,(3807h); LD A,10h; LD (3000h),A; LD A,(3000h); LD (8100h),A;
  //          LD A,08h; LD (3000h),A; LD A,(3000h); LD (8101h),A; JR loop
  const std::vector<std::uint8_t> code{0xF3, 0x3A, 0x07, 0x38, 0x3E, 0x10, 0x32, 0x00, 0x30, 0x3A,
                                       0x00, 0x30, 0x32, 0x00, 0x81, 0x3E, 0x08, 0x32, 0x00, 0x30,
                                       0x3A, 0x00, 0x30, 0x32, 0x01, 0x81, 0x18, 0xE5};
  poke_program(*session, 0x8000, code);
  auto input = session->make_input();
  input.set_pressed(*session->controller().find_button("P1 Pot +"), true);
  input.set_pressed(*session->controller().find_button("P1 Fire"), true);
  for (int frame = 0; frame < 4; ++frame) {
    session->run_frame(input, {true, true});
  }
  CHECK(bus->peek(0x8100) >= 100);
  CHECK((bus->peek(0x8101) & 0x80) != 0);
}

TEST_CASE("Hector disks: the Disc II and mini-disc controller paths (local)", "[hector][hectordisk]") {
  if (!have_fonts()) {
    SKIP("Missing local Hector firmware");
  }
  {
    auto hrx = boot("hec2hrx");
    run(*hrx, 180);
    hrx->insert_media(1, std::vector<std::uint8_t>(200 * 1024, 0), "blank.he2");
    press(*hrx, "Key 4");
    run(*hrx, 600);
    auto* info = hrx->core().service<emu::DiskInfo>();
    REQUIRE(info != nullptr);
    const auto report = info->disk_report(0);
    REQUIRE(report);
    CHECK(report->layout == "10 sectors of 512 bytes");
    CHECK(info->disk_live(0).motor);
    CHECK(info->disk_report(1) == std::nullopt);
    const auto text = screen_text(*hrx, ScreenFont::High);
    INFO(text);
    CHECK(text.find("DISQUETTE") != std::string::npos);
    CHECK(text.find("MAUVAISE") != std::string::npos);
  }
  {
    auto md = boot("hec2mdhrx");
    run(*md, 180);
    md->insert_media(1, std::vector<std::uint8_t>(70 * 2 * 9 * 512, 0), "blank.hmd");
    press(*md, "Key 4");
    run(*md, 300);
    auto* info = md->core().service<emu::DiskInfo>();
    REQUIRE(info != nullptr);
    const auto report = info->disk_report(0);
    REQUIRE(report);
    CHECK(report->layout == "9 sectors of 512 bytes");
    const auto menu = screen_text(*md, ScreenFont::Wide);
    INFO(menu);
    CHECK(menu.find("SYSTEME DISQUETTE") != std::string::npos);
    const std::vector<std::uint8_t> read_code{0xF3, 0x3E, 0x40, 0xD3, 0x08, 0x3E, 0xC0, 0xD3, 0x04, 0x06, 0x20, 0x10,
                                              0xFE, 0xDB, 0x07, 0x32, 0x00, 0x81, 0xDB, 0x07, 0x32, 0x01, 0x81, 0xDB,
                                              0x07, 0x32, 0x02, 0x81, 0xDB, 0x07, 0x32, 0x03, 0x81, 0xDB, 0x07, 0x32,
                                              0x04, 0x81, 0xDB, 0x07, 0x32, 0x05, 0x81, 0x18, 0xFE};
    poke_program(*md, 0x8000, read_code);
    run(*md, 30);
    auto* bus = md->core().service<emu::MemoryDomains>()->find("System Bus");
    CHECK(bus->peek(0x8100) == 0);
    CHECK(bus->peek(0x8101) == 0);
    CHECK(bus->peek(0x8102) == 1);
    CHECK(bus->peek(0x8103) == 2);
    CHECK(info->disk_live(0).motor);

    const std::vector<std::uint8_t> write_code{0xF3, 0x3E, 0x40, 0xD3, 0x08, 0xAF, 0xD3, 0x05, 0x3E, 0x01, 0xD3, 0x06,
                                               0x3E, 0xA0, 0xD3, 0x04, 0x21, 0x00, 0x82, 0x1E, 0x02, 0x06, 0x00, 0x7E,
                                               0xD3, 0x07, 0x23, 0x10, 0xFA, 0x1D, 0x20, 0xF5, 0x18, 0xFE};
    for (int i = 0; i < 512; ++i) {
      bus->poke(0x8200 + i, static_cast<std::uint8_t>(i & 0xFF));
    }
    poke_program(*md, 0x8000, write_code);
    run(*md, 30);
    const auto written = md->written_media();
    REQUIRE(written.size() == 1);
    REQUIRE(written.front().extension == "hmd");
    REQUIRE(written.front().image.size() == 70u * 2u * 9u * 512u);
    bool same = true;
    for (int i = 0; i < 512; ++i) {
      same = same && written.front().image[static_cast<std::size_t>(i)] == static_cast<std::uint8_t>(i & 0xFF);
    }
    CHECK(same);
  }
}

TEST_CASE("Hector program images (TOSEC .bin) run from 0x6000 (local)", "[hector][hectorbin]") {
  const auto bin = kLocal / "hector/tosec/Hector/2HR/Games/[BIN]/Cross Bomber (2024-11-17)(Caruso, Fabrizio)/Cross "
                            "Bomber (2024-11-17)(Caruso, Fabrizio).bin";
  if (!std::filesystem::exists(kFirmware / "hec2hrp_hector2hrp.rom") || !std::filesystem::exists(bin)) {
    SKIP("Missing local Hector 2HR+ firmware or program");
  }
  auto session = boot("hec2hrp");
  run(*session, 180);
  auto* bay = session->core().service<emu::MediaBay>();
  std::size_t slot = 0;
  for (std::size_t i = 0; i < bay->slots().size(); ++i) {
    if (bay->slots()[i].id == "program") {
      slot = i;
    }
  }
  session->insert_media(slot, read_file(bin), bin.filename().string());
  run(*session, 180);
  int red = 0, cyan = 0;
  const auto view = session->core().video();
  for (int y = 0; y < view.height; ++y) {
    for (int x = 0; x < view.width; ++x) {
      const auto p = pixel(*session, x, y) & 0xFFFFFFu;
      red += p == 0xFF0000u ? 1 : 0;
      cyan += p == 0x00FFFFu ? 1 : 0;
    }
  }
  CHECK(red > 50);
  CHECK(cyan > 50);
}

TEST_CASE("Hector savestates replay identically on every model (local)", "[hector][hectorstate]") {
  if (!have_fonts()) {
    SKIP("Missing local Hector firmware");
  }
  for (const char* model :
       {"interact", "hector1", "hec2hr", "victor", "hec2hrp", "hec2hrx", "hec2mdhrx", "hec2mx40", "hec2mx80"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      run(*session, 60);
      const auto state = session->save_state();
      run(*session, 20);
      const auto expected = session->digest();
      session->load_state(state);
      CHECK(session->save_state() == state);
      run(*session, 20);
      CHECK(session->digest() == expected);
    }
  }
}

TEST_CASE("Hector cassette media slots accept WAV and CSW images (local)", "[hector][hectortape]") {
  auto session = boot("hec2hrp");
  auto* bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  const auto& tape_slot = bay->slots()[0];
  CHECK(tape_slot.id == "tape");
  for (const char* ext : {"k7", "cin", "for", "wav", "csw"}) {
    INFO(ext);
    CHECK(std::find(tape_slot.extensions.begin(), tape_slot.extensions.end(), ext) != tape_slot.extensions.end());
  }
  // Make a WAV from a small Hector tape image's pulses (48 kHz mono 16-bit) and insert it.
  const std::uint8_t image[]{2, 0x55, 0xAA};
  const auto runs = devices::tape_signal(devices::read_hector_tape(image, "x.k7"));
  std::vector<std::int16_t> samples;
  for (const auto& run : runs) {
    const auto count = static_cast<int>(std::llround(static_cast<double>(run.tstates) * 48000.0 / 3'500'000.0));
    for (int i = 0; i < count; ++i) {
      samples.push_back(run.level ? 20000 : -20000);
    }
  }
  std::vector<std::uint8_t> wav;
  const auto put16 = [&](int value) {
    wav.push_back(static_cast<std::uint8_t>(value & 0xFF));
    wav.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
  };
  const auto put32 = [&](std::uint32_t value) {
    for (int i = 0; i < 4; ++i) {
      wav.push_back(static_cast<std::uint8_t>((value >> (8 * i)) & 0xFF));
    }
  };
  const auto put_text = [&](const char* text) { wav.insert(wav.end(), text, text + 4); };
  const auto data_bytes = static_cast<std::uint32_t>(samples.size() * 2);
  put_text("RIFF");
  put32(36 + data_bytes);
  put_text("WAVE");
  put_text("fmt ");
  put32(16);
  put16(1);
  put16(1);
  put32(48000);
  put32(96000);
  put16(2);
  put16(16);
  put_text("data");
  put32(data_bytes);
  for (const auto sample : samples) {
    put16(sample);
  }
  session->insert_media(0, wav, "small.wav");
  auto* deck = session->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck->loaded());
  CHECK(deck->length_seconds() > 1.0);
  // A CSW written by the shared writer loads too.
  session->insert_media(0, devices::write_csw({}), "blank.csw");
  CHECK(deck->loaded());
}
