// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Sinclair ZX80 core: each model boots its ROM (local firmware) to the K cursor and draws the television
// picture; the keyboard enters a line into the display file; a run is deterministic and a savestate halfway
// carries on to the same frames; the tape goes in and out through the ROM's own routines.

#include "cores/registry.h"
#include "cores/zx80/zx_tape.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

bool have_firmware(const char* model = "ZX80") {
  const auto* f = cores::find_core("zx80");
  host::FirmwareManager fw(kLocal / "firmware", {});
  const char* id = std::string(model) == "ZX80-8K" ? "zx80.rom8k" : "zx80.rom";
  for (const auto& r : f->firmware()) {
    if (r.id == id) {
      return fw.resolve(r).found();
    }
  }
  return false;
}

std::unique_ptr<host::Session> boot(const std::string& model = "ZX80",
                                    std::initializer_list<std::pair<const char*, const char*>> settings = {}) {
  const auto* f = cores::find_core("zx80");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw(kLocal / "firmware", std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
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
  return std::make_unique<host::Session>(*f, sync, emu::SettingsValues(f->settings_schema()), o);
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

// Presses keys together for a few frames.
void press(host::Session& s, std::initializer_list<std::string> names, int frames = 5) {
  auto in = s.make_input();
  for (const auto& n : names) {
    const auto b = s.controller().find_button(n);
    REQUIRE(b.has_value());
    in.set_pressed(*b, true);
  }
  for (int i = 0; i < frames; ++i) {
    s.run_frame(in);
  }
  in.clear();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(in);
  }
}

// Types text: letters and digits as themselves, RETURN as NewLine, and the symbols with SHIFT.
void type(host::Session& s, const std::string& text) {
  for (const char c : text) {
    if (c == '\n') {
      press(s, {"Key NewLine"});
    } else if (c == ' ') {
      press(s, {"Key Space"});
    } else if (c == '+') {
      press(s, {"Key Shift", "Key K"});
    } else if (c == '-') {
      press(s, {"Key Shift", "Key J"});
    } else if (c == '*') {
      press(s, {"Key Shift", "Key B"});
    } else if (c == '/') {
      press(s, {"Key Shift", "Key V"});
    } else if (c == '=') {
      press(s, {"Key Shift", "Key L"});
    } else if (c == '"') {
      press(s, {"Key Shift", "Key P"});
    } else {
      press(s, {std::string("Key ") + static_cast<char>(std::toupper(static_cast<unsigned char>(c)))});
    }
  }
  run(s, 10);
}

std::uint32_t pixel(host::Session& s, int x, int y) { return s.core().video().row(y)[static_cast<std::size_t>(x)]; }

// Whether the character stands on the screen somewhere, all eight lines of it as the ROM has them.
bool shows(host::Session& s, std::uint32_t font, std::uint32_t code, bool inverse) {
  auto* bus = s.core().service<emu::MemoryDomains>()->find("System Bus");
  std::array<std::uint8_t, 8> shape{};
  for (std::uint32_t i = 0; i < 8; ++i) {
    shape[i] = bus->peek(font + code * 8 + i);
  }
  const auto v = s.core().video();
  for (int y = 0; y + 8 <= v.height; ++y) {
    for (int x = 0; x + 8 <= v.width; ++x) {
      bool same = true;
      for (int i = 0; same && i < 64; ++i) {
        const bool ink = ((shape[static_cast<std::size_t>(i / 8)] >> (7 - i % 8)) & 1) != inverse;
        same = (pixel(s, x + i % 8, y + i / 8) == 0xFF000000u) == ink;
      }
      if (same) {
        return true;
      }
    }
  }
  return false;
}

// The 256x192 paper window: this many pixels are the paper's colour.
int paper_pixels(host::Session& s) {
  const auto v = s.core().video();
  int n = 0;
  for (int y = 0; y < v.height; ++y) {
    for (const auto p : v.row(y)) {
      n += p == 0xFFFFFFFFu;
    }
  }
  return n;
}

bool ram_has(host::Session& s, std::uint8_t byte, int from, int to) {
  auto* ram = s.core().service<emu::MemoryDomains>()->find("RAM");
  for (int i = from; i < to; ++i) {
    if (ram->peek(static_cast<std::uint64_t>(i)) == byte) {
      return true;
    }
  }
  return false;
}

// The display file as text, from D_FILE (&400C) to its end (24 lines of up to 32 characters, each ended by
// &76): the ZX80's character set (&00 space, &1C-&25 digits, &26-&3F letters), inverse shown plain.
std::string display_text(host::Session& s) {
  auto* bus = s.core().service<emu::MemoryDomains>()->find("System Bus");
  const auto d_file = static_cast<std::uint16_t>(bus->peek(0x400C) | (bus->peek(0x400D) << 8));
  std::string out;
  int lines = 0;
  for (std::uint16_t a = static_cast<std::uint16_t>(d_file + 1); lines < 24 && a < 0x8000; ++a) {
    const auto raw = bus->peek(a);
    const auto c = static_cast<std::uint8_t>(raw == 0x76 ? raw : raw & 0x7F);  // (bit 7: inverse)
    if (c == 0x76) {
      out += '|';
      ++lines;
    } else if (c >= 0x1C && c <= 0x25) {
      out += static_cast<char>('0' + c - 0x1C);
    } else if (c >= 0x26 && c <= 0x3F) {
      out += static_cast<char>('A' + c - 0x26);
    } else if (c == 0x00) {
      out += ' ';
    } else {
      out += '.';
    }
  }
  return out;
}

const std::filesystem::path kGames = kLocal / "zx80/games";
const std::filesystem::path kZp = kLocal / "zx81/games";

} // namespace

TEST_CASE("ZX80: the 4K model boots to the K cursor (local)", "[zx80][local]") {
  if (!have_firmware()) {
    SKIP("the ZX80 ROM is not in tests/data/local/firmware");
  }
  auto s = boot();
  run(*s, 300);
  const auto v = s->core().video();
  // the television's visible window, as the ZX81 core shows it, with the picture's white border around the paper
  CHECK(v.width == 336);
  CHECK(v.height == 256);
  CHECK(paper_pixels(*s) > 256 * 190);
  CHECK(pixel(*s, 0, 0) == 0xFFFFFFFFu);
  CHECK(pixel(*s, 335, 255) == 0xFFFFFFFFu);
  CHECK(ram_has(*s, 0xB0, 0, 0x400));  // the cursor, the inverse K, in the display file
  CHECK(s->core().counters().frame == 300);
}

TEST_CASE("ZX80: typed keys reach the display file (local)", "[zx80][local]") {
  if (!have_firmware()) {
    SKIP("the ZX80 ROM is not in tests/data/local/firmware");
  }
  auto s = boot();
  run(*s, 300);
  type(*s, "PRINT 7");
  run(*s, 100);
  // the line is entered: the PRINT token (0xF5, displayed as an inverse 'P') and the '7' (0x23)
  CHECK(ram_has(*s, 0xF5, 0, 0x400));
  CHECK(ram_has(*s, 0x23, 0, 0x400));
  CHECK(paper_pixels(*s) > 256 * 190);
}

// NEWLINE runs the typed command: PRINT is one key on the ZX80 (O, in K mode: its keywords aren't the ZX81's), so
// "O7" is PRINT 7. It runs, its answer is the screen's first line, and the editor is empty again.
TEST_CASE("ZX80: BASIC runs a typed command (local)", "[zx80][local]") {
  if (!have_firmware()) {
    SKIP("the ZX80 ROM is not in tests/data/local/firmware");
  }
  auto s = boot();
  run(*s, 300);
  type(*s, "O7");
  run(*s, 20);
  CHECK(display_text(*s).find("PRINT 7") != std::string::npos);
  type(*s, "\n");
  run(*s, 100);
  const auto text = display_text(*s);
  INFO(text);
  CHECK(text.rfind("7|", 0) == 0);  // (the answer, on the first line)
  CHECK(shows(*s, 0x0E00, 0x1C + 7, false)); // and drawn
  CHECK(text.find("PRINT") == std::string::npos);
}

// LOAD (W, in K mode) reads a .O from the tape through the 4K ROM, in real time and flash-loaded: memory from
// &4028 (past the system variables the load itself changes) is the file's.
TEST_CASE("ZX80: LOAD reads a .O game through the ROM (local)", "[zx80][tape][local]") {
  if (!have_firmware() || !std::filesystem::exists(kGames)) {
    SKIP("needs the ZX80 ROM and tests/data/local/zx80/games");
  }
  std::filesystem::path game;
  for (const auto& e : std::filesystem::directory_iterator(kGames)) {
    if (game.empty() || e.file_size() < std::filesystem::file_size(game)) {
      game = e.path();  // (the smallest: the quickest real-time load)
    }
  }
  const auto image = read_file(game);
  struct Way {
    const char* flash;
    const char* accelerate;
  };
  std::vector<std::uint64_t> frames;
  for (const Way way : {Way{"false", "false"}, Way{"false", "true"}, Way{"true", "true"}}) {
    INFO(game.filename().string() << ", flash " << way.flash << ", accelerate " << way.accelerate);
    auto s = boot("ZX80", {{"ram", "16"}, {"flash_load", way.flash}, {"accelerate", way.accelerate}});
    run(*s, 300);
    s->insert_media(0, image, game.filename().string());
    type(*s, "W\n");
    const auto* deck = s->core().service<emu::TapeDeckStatus>();
    for (int f = 0; f < 12000 && (f < 50 || deck->playing()); f += 50) {
      run(*s, 50);  // (until the tape stops: about 150 s of tape at the ROM's speed)
    }
    frames.push_back(s->core().counters().frame);
    run(*s, 50);
    auto* bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
    int same = 0, total = 0;
    for (std::size_t i = 0x28; i < image.size(); ++i, ++total) {
      same += bus->peek(0x4000 + i) == image[i];
    }
    INFO("tape at " << deck->position_seconds() << " of " << deck->length_seconds() << " s, playing "
                    << deck->playing() << ", frames " << s->core().counters().frame);
    CHECK(total > 0);
    CHECK(same == total);
  }
  INFO("frames " << frames[0] << " and " << frames[1]);
  CHECK(frames[1] * 2 < frames[0]);
}

TEST_CASE("ZX80: the 8K model boots (local)", "[zx80][local]") {
  if (!have_firmware("ZX80-8K")) {
    SKIP("the ZX81 8K ROM is not in tests/data/local/firmware");
  }
  auto s = boot("ZX80-8K");
  run(*s, 300);
  const auto v = s->core().video();
  CHECK(v.height == 256);
  // the ZX81's screen: 24 rows of paper white, and its K cursor in the display file
  CHECK(paper_pixels(*s) > 256 * 180);
  CHECK(ram_has(*s, 0x76, 0, 0x4000));  // the display file's HALTs
  CHECK(shows(*s, 0x1E00, 0x26 + 'K' - 'A', true));
}

TEST_CASE("ZX80: the 8K model's editor changes a line of a program (local)", "[zx80][local]") {
  if (!have_firmware("ZX80-8K")) {
    SKIP("the ZX81 8K ROM is not in tests/data/local/firmware");
  }
  auto s = boot("ZX80-8K");
  run(*s, 300);
  const auto keys = [&](std::initializer_list<std::initializer_list<std::string>> list) {
    for (const auto& names : list) {
      press(*s, names);
      run(*s, 30); // the screen goes for each
    }
  };
  // 10 PRINT 6*7; its line fetched with EDIT, the 7 rubbed out and a 9 put there
  keys({{"Key 1"}, {"Key 0"}, {"Key P"}, {"Key 6"}, {"Key Shift", "Key B"}, {"Key 7"}, {"Key NewLine"}});
  keys({{"Key Shift", "Key 1"}});
  for (int i = 0; i < 6; ++i) {
    keys({{"Key Shift", "Key 8"}});
  }
  keys({{"Key Shift", "Key 0"}, {"Key 9"}, {"Key NewLine"}});
  keys({{"Key R"}, {"Key NewLine"}});
  run(*s, 100);
  const auto text = display_text(*s);
  INFO(text);
  CHECK(text.find("54") != std::string::npos);
}

TEST_CASE("ZX80: a run is deterministic and a savestate halfway replays it (local)", "[zx80][local]") {
  if (!have_firmware()) {
    SKIP("the ZX80 ROM is not in tests/data/local/firmware");
  }
  auto a = boot();
  run(*a, 100);
  const auto state = a->save_state();
  run(*a, 100);
  const auto expected = a->digest();
  CHECK(a->digest() == expected);

  auto b = boot();
  run(*b, 200);
  CHECK(b->digest() == expected);

  auto c = boot();
  c->load_state(state);
  run(*c, 100);
  CHECK(c->digest() == expected);
}

TEST_CASE("ZX80: a .O file becomes a tape and the deck plays it (local)", "[zx80][tape][local]") {
  if (!have_firmware() || !std::filesystem::exists(kGames)) {
    SKIP("the ZX80 ROM or tests/data/local/zx80/games are not present");
  }
  std::filesystem::path game;
  for (const auto& e : std::filesystem::directory_iterator(kGames)) {
    if (e.path().extension() == ".o") {
      game = e.path();
      break;
    }
  }
  REQUIRE(!game.empty());
  const auto data = read_file(game);
  const auto blocks = cores::zx80::rom_tape(data, false, game.filename().string());
  REQUIRE(blocks.size() == 1);
  CHECK(blocks[0].data == data);
  CHECK(blocks[0].periods.size() > data.size() * 2);

  auto s = boot();
  s->insert_media(0, data, game.filename().string());
  const auto* deck = s->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  CHECK(deck->loaded());
  CHECK(deck->length_seconds() > 1.0);
  CHECK(deck->blocks().size() == 1);
}

TEST_CASE("ZX80: recording on the deck is kept as a CSW (local)", "[zx80][tape][local]") {
  if (!have_firmware()) {
    SKIP("the ZX80 ROM is not in tests/data/local/firmware");
  }
  auto s = boot();
  run(*s, 300);
  // a blank tape in, then RECORD: the ROM's tape output (port &FF) goes onto it
  const auto* deck = s->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  const auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  s->insert_media(0, blank->image, "blank." + blank->extension);
  const auto rec = s->controller().find_button("Record Tape");
  REQUIRE(rec.has_value());
  auto in = s->make_input();
  in.set_pressed(*rec, true);
  s->run_frame(in);
  in.clear();
  run(*s, 200);
  CHECK(deck->tape_recording());
  const auto* bay = s->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  // stop: the recording becomes a block on the tape
  const auto stop = s->controller().find_button("Stop Tape");
  in.set_pressed(*stop, true);
  s->run_frame(in);
  in.clear();
  run(*s, 5);
  const auto cur = bay->current(0);
  REQUIRE(cur.has_value());
  CHECK(deck->loaded());
  const auto written = s->written_media();
  CHECK(!written.empty());
  if (!written.empty()) {
    CHECK(written[0].extension == "csw");
    CHECK(!written[0].image.empty());
  }
}

TEST_CASE("ZX80: a .P file on the 8K model (local)", "[zx80][tape][local]") {
  if (!have_firmware("ZX80-8K") || !std::filesystem::exists(kZp)) {
    SKIP("the 8K ROM or tests/data/local/zx81/games are not present");
  }
  std::filesystem::path game;
  for (const auto& e : std::filesystem::directory_iterator(kZp)) {
    if (e.path().extension() == ".p") {
      game = e.path();
      break;
    }
  }
  REQUIRE(!game.empty());
  const auto data = read_file(game);
  const auto blocks = cores::zx80::rom_tape(data, true, game.filename().string());
  REQUIRE(blocks.size() == 1);
  CHECK(blocks[0].data == data);

  auto s = boot("ZX80-8K");
  s->insert_media(0, data, game.filename().string());
  const auto* deck = s->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  CHECK(deck->loaded());
  CHECK(deck->blocks().size() == 1);
}

// A tool (hidden): types PRINT 7 and shows the editor's state (E_LINE's bytes, ERR_NR, FLAGS, X_PTR) before and
// after NEWLINE.
TEST_CASE("ZX80: editor state around NEWLINE (tool)", "[.zx80dbg]") {
  auto s = boot(std::getenv("ZX80_MODEL") != nullptr ? std::getenv("ZX80_MODEL") : "ZX80",
                {{"ram", std::getenv("ZX80_RAM") != nullptr ? std::getenv("ZX80_RAM") : "1"}});
  run(*s, 300);
  auto* bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
  const auto word = [&](std::uint16_t a) { return static_cast<int>(bus->peek(a) | (bus->peek(a + 1) << 8)); };
  const auto dump = [&](const char* when) {
    const int e_line = word(0x400A), d_file = word(0x400C);
    std::printf("%s: ERR_NR %02X FLAGS %02X X_PTR %04X E_LINE %04X D_FILE %04X  E_LINE:", when, bus->peek(0x4000),
                bus->peek(0x4001), word(0x4015), e_line, d_file);
    for (int a = e_line; a < e_line + 16 && a < d_file; ++a) {
      std::printf(" %02X", bus->peek(static_cast<std::uint64_t>(a)));
    }
    std::printf("\n  screen: %s\n  D_FILE tail:", display_text(*s).c_str());
    const int df_end = word(0x4010);
    for (int a = std::max(d_file, df_end - 12); a < df_end; ++a) {
      std::printf(" %02X", bus->peek(static_cast<std::uint64_t>(a)));
    }
    std::printf("\n");
  };
  dump("start");
  type(*s, std::getenv("ZX80_KEYS") != nullptr ? std::getenv("ZX80_KEYS") : "P7");
  run(*s, 50);
  dump("typed");
  type(*s, "\n");
  run(*s, 100);
  dump("after NEWLINE");
}
