// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/kc85/kc85.h"
#include "cores/kc85/keyboard.h"
#include "devices/storage/tape/formats/kc_cas/kc_cas_format.h"
#include "host/firmware/firmware_manager.h"
#include "host/input/input_chain.h"
#include "host/session.h"
#include "host/shelf/start_game.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace {
using namespace vitrine;
const auto kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

const char* caos_file(const std::string& model) {
  if (model == "kc85_2") {
    return "kc85_2_caos__e0.852";
  }
  if (model == "kc85_4") {
    return "kc85_4_caos__e0.854";
  }
  if (model == "kc85_5") {
    return "kc85_5_caos__e0.855";
  }
  return "kc85_3_caos__e0.853";
}

std::unique_ptr<host::Session> boot(const std::string& model, const std::map<std::string, std::string>& extra = {}) {
  const auto& factory = cores::kc85_factory();
  static host::FirmwareManager manager(kLocal / "firmware", {});
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  for (const char* id :
       {"kc85.caos31", "kc85.basic", "kc85.caos42c", "kc85.caos42e", "kc85.caos44c", "kc85.caos44e", "kc85.basic855"}) {
    if (!options.firmware(id)) {
      SKIP("Missing local KC 85 firmware");
    }
  }
  emu::SettingsValues sync(factory.sync_schema());
  sync.set("model", model);
  for (const auto& [key, value] : extra) {
    sync.set(key, value);
  }
  return std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
}

void run(host::Session& session, int frames) {
  auto input = session.make_input();
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(input, {frame == frames - 1, true});
  }
}

void press(host::Session& session, std::string key, bool shift = false) {
  auto input = session.make_input();
  if (shift) {
    input.set_pressed(session.controller().find_button("Key SHIFT").value(), true);
    for (int frame = 0; frame < 3; ++frame) {
      session.run_frame(input, {false, true});
    }
  }
  const bool control =
      key == "Play Tape" || key == "Record Tape" || key == "Stop Tape" || key == "Reset" || key == "Power";
  input.set_pressed(session.controller().find_button(control ? key : "Key " + key).value(), true);
  for (int frame = 0; frame < 4; ++frame) {
    session.run_frame(input, {false, true});
  }
  input.set_pressed(session.controller().find_button(control ? key : "Key " + key).value(), false);
  for (int frame = 0; frame < 6; ++frame) {
    session.run_frame(input, {false, true});
  }
  input.set_pressed(session.controller().find_button("Key SHIFT").value(), false);
  run(session, 1);
}

void type(host::Session& session, std::string_view line) {
  for (const char key : line) {
    if (key == '*') {
      press(session, ":", true);
    } else if (key == '"') {
      press(session, "2", true);
    } else if (key == ' ') {
      press(session, "SPACE");
    } else {
      press(session, std::string(1, key));
    }
  }
}

void command(host::Session& session, std::string_view text) {
  type(session, text);
  press(session, "ENTER");
}

// Reads the 8 x 8 font the CAOS ROM draws with and turns the machine's 320 x 256 picture back into
// its 40 x 32 characters.
std::map<std::array<std::uint8_t, 8>, char> caos_font(const std::string& model) {
  const auto rom = read_file(kLocal / "firmware/kc85" / caos_file(model));
  const std::size_t base = model == "kc85_2" ? 0x500 : 0xD00;
  std::map<std::array<std::uint8_t, 8>, char> font;
  for (int c = 0x20; c < 0x7F; ++c) {
    std::array<std::uint8_t, 8> glyph{};
    std::copy_n(rom.begin() + static_cast<std::ptrdiff_t>(base + static_cast<std::size_t>(c) * 8), 8, glyph.begin());
    font.emplace(glyph, static_cast<char>(c));
  }
  return font;
}

std::string screen_text(host::Session& session, const std::string& model) {
  const auto font = caos_font(model);
  const auto view = session.core().video();
  constexpr int kBorder = 16;
  if (view.width < kBorder + 320 || view.height < kBorder + 256) {
    return {};
  }
  // The background is the most common colour of the picture.
  std::map<std::uint32_t, int> counts;
  for (int y = 0; y < 256; ++y) {
    for (int x = 0; x < 320; ++x) {
      ++counts[view.row(kBorder + y)[kBorder + x]];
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
  std::string out;
  for (int row = 0; row < 32; ++row) {
    std::string line;
    for (int col = 0; col < 40; ++col) {
      std::array<std::uint8_t, 8> glyph{};
      for (int y = 0; y < 8; ++y) {
        std::uint8_t bits = 0;
        for (int x = 0; x < 8; ++x) {
          if (view.row(kBorder + row * 8 + y)[kBorder + col * 8 + x] != background) {
            bits |= static_cast<std::uint8_t>(1 << (7 - x));
          }
        }
        glyph[static_cast<std::size_t>(y)] = bits;
      }
      auto it = font.find(glyph);
      if (it == font.end()) {
        std::array<std::uint8_t, 8> inverse{};
        for (std::size_t i = 0; i < 8; ++i) {
          inverse[i] = static_cast<std::uint8_t>(~glyph[i]);
        }
        it = font.find(inverse);
      }
      if (it != font.end()) {
        line += it->second;
      } else if (std::all_of(glyph.begin(), glyph.end(), [](std::uint8_t v) { return v == 0; })) {
        line += ' ';
      } else {
        line += '?';
      }
    }
    while (!line.empty() && line.back() == ' ') {
      line.pop_back();
    }
    out += line;
    out += '\n';
  }
  return out;
}
} // namespace

TEST_CASE("KC 85 .kcc: a clean encoded recording returns the same bytes", "[kc85][tape_write]") {
  std::vector<std::uint8_t> image(256, 0x20);
  const auto blocks = devices::read_kc_cas(image, "game.kcc");
  const auto written = devices::write_kcc(blocks);
  REQUIRE(written.has_value());
  CHECK(*written == image);
}

TEST_CASE("KC 85 .kcc: a damaged recording stays CSW", "[kc85][tape_write][damage]") {
  devices::TapeBlock block;
  block.recorded = true;
  block.type = devices::TapeBlockType::DirectRecording;
  block.add_period(100, true);
  block.add_period(100, false);
  CHECK_FALSE(devices::write_kcc(std::span<const devices::TapeBlock>{&block, 1}).has_value());
}

TEST_CASE("KC 85 boots to the CAOS menu on every model (local)", "[kc85][kc85boot]") {
  for (const std::string model : {"kc85_2", "kc85_3", "kc85_4", "kc85_5"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      run(*session, 450);
      const auto text = screen_text(*session, model);
      INFO(text);
      CHECK(text.find("CAOS") != std::string::npos);
      CHECK(text.find("LOAD") != std::string::npos);
      if (model != "kc85_2") {
        CHECK(text.find("BASIC") != std::string::npos);
      }
    }
  }
}

TEST_CASE("KC 85 BASIC answers a typed line (local)", "[kc85][kc85basic]") {
  for (const std::string model : {"kc85_3", "kc85_4", "kc85_5"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      run(*session, 450);
      command(*session, "BASIC");
      run(*session, 120);
      auto text = screen_text(*session, model);
      INFO(text);
      REQUIRE(text.find("BASIC") != std::string::npos);
      press(*session, "ENTER"); // accept BASIC's memory-end question
      run(*session, 150);
      command(*session, "PRINT 6*7");
      run(*session, 100);
      text = screen_text(*session, model);
      INFO(text);
      CHECK(text.find("42") != std::string::npos);
    }
  }
}

TEST_CASE("KC 85/2 runs BASIC from the M006 module (local)", "[kc85][kc85basic]") {
  const auto m006 = kLocal / "kc85/roms/m006.bin";
  if (!std::filesystem::exists(m006)) {
    SKIP("Missing local M006 BASIC ROM");
  }
  auto session = boot("kc85_2", {{"cart1", "m006"}});
  session->insert_media(1, read_file(m006), "m006.bin");
  run(*session, 450);
  command(*session, "JUMP 8");
  run(*session, 400);
  auto text = screen_text(*session, "kc85_2");
  INFO(text);
  REQUIRE(text.find("HC901-CAOS") != std::string::npos);
  command(*session, "BASIC");
  run(*session, 200);
  press(*session, "ENTER"); // accept BASIC's memory-end question
  run(*session, 150);
  command(*session, "PRINT 6*7");
  run(*session, 150);
  text = screen_text(*session, "kc85_2");
  INFO(text);
  CHECK(text.find("42") != std::string::npos);
}

namespace {
// Writes a small Z80 program into RAM and points the CPU at it (the CAOS workspace is left alone; the
// program runs with interrupts disabled and loops).
void run_program(host::Session& session, const std::vector<std::uint8_t>& code, std::uint16_t address = 0x0400) {
  auto* bus = session.core().service<emu::MemoryDomains>()->find("System Bus");
  for (std::size_t i = 0; i < code.size(); ++i) {
    bus->poke(static_cast<std::uint64_t>(address + i), code[static_cast<std::int64_t>(i)]);
  }
  session.core().service<emu::Debuggable>()->set_register("PC", address);
}

std::uint32_t active_pixel(host::Session& session, int x, int y) {
  const auto view = session.core().video();
  return view.row(16 + y)[16 + x];
}
} // namespace

TEST_CASE("KC 85 state round-trips and replays deterministically (local)", "[kc85][kc85state]") {
  auto session = boot("kc85_4");
  run(*session, 300);
  const auto state = session->save_state();
  run(*session, 60);
  const auto expected = session->digest();
  session->load_state(state);
  run(*session, 60);
  CHECK(session->digest() == expected);
  // Save half-way through a longer run: load and replay gives the same frame.
  run(*session, 120);
  const auto mid = session->save_state();
  run(*session, 120);
  const auto final_digest = session->digest();
  session->load_state(mid);
  run(*session, 120);
  CHECK(session->digest() == final_digest);
}

TEST_CASE("KC 85 keyboard: its own legends, the real rows and default bindings", "[kc85][kc85keys]") {
  auto session = boot("kc85_3");
  const auto* osk = session->core().service<emu::OnScreenKeyboard>();
  REQUIRE(osk != nullptr);
  const auto rows = osk->keyboard_layout();
  REQUIRE(rows.size() == 6);
  CHECK(rows[0].keys.size() == 12);
  CHECK(rows[0].keys.front().control == "Key F1");
  CHECK(rows[0].keys.back().control == "Key HOME");
  CHECK(rows[1].keys.front().control == "Key 1");
  CHECK(rows[2].keys.front().control == "Key Q");
  CHECK(rows[2].keys.back().control == "Key RIGHT");
  CHECK(rows[3].keys.front().control == "Key SHIFT LOCK");
  CHECK(rows[4].keys.front().control == "Key SHIFT");
  CHECK(rows[4].keys.front().sticky);
  CHECK(rows[5].keys.front().control == "Key SPACE");
  CHECK(rows[5].keys.front().width >= 5.0f);
  CHECK(rows[5].keys.back().control == "Key ENTER");
  for (const auto& row : rows) {
    for (const auto& key : row.keys) {
      if (!key.control.empty()) {
        INFO("missing control " << key.control);
        CHECK(session->controller().find_button(key.control).has_value());
      }
    }
  }
  const auto bindings = session->factory().default_bindings();
  CHECK(bindings.at("Key ENTER") == "Return");
  CHECK(bindings.at("Key SPACE") == "Space");
  CHECK(bindings.contains("Key SHIFT"));
  for (const auto& [control, text] : bindings) {
    INFO(control << " -> " << text);
    CHECK(session->controller().find_button(control).has_value());
    CHECK(!text.empty());
  }
  CHECK(session->controller().find_button("Play Tape").has_value());
  CHECK(session->controller().find_button("Record Tape").has_value());
  CHECK(session->controller().find_button("Reset").has_value());
  CHECK(session->controller().find_button("Power").has_value());
}

TEST_CASE("KC 85/3 video: 320x256 two-colour blocks in colour and pixels", "[kc85][kc85video]") {
  auto session = boot("kc85_3");
  run(*session, 100);
  run_program(*session, {
                            0xF3,                         // DI
                            0x3E, 0xAA, 0x32, 0x00, 0x80, // LD A,0AAh; LD (8000h),A   pixels row 0, cols 0-7
                            0x3E, 0x39, 0x32, 0x00, 0xA8, // LD A,39h;  LD (A800h),A  colour (block offset 0)
                            0x3E, 0x55, 0x32, 0x00, 0xA0, // LD A,55h;  LD (A000h),A  pixels cols 32-39
                            0x3E, 0xE1, 0x32, 0x00, 0xB0, // LD A,0E1h; LD (B000h),A  colour cols 32-39
                            0x18, 0xFE                    // JR $
                        });
  run(*session, 3);
  constexpr std::uint32_t kWhite = 0xFFFFFFFFu, kBlue = 0xFF0000A0u, kGreenBlue = 0xFF00FFA0u;
  // Block 0: 0xAA = 1 0 1 0 1 0 1 0, colour 0x39 = foreground 7 (white), background 1 (dark blue).
  CHECK(active_pixel(*session, 0, 0) == kWhite);
  CHECK(active_pixel(*session, 1, 0) == kBlue);
  CHECK(active_pixel(*session, 2, 0) == kWhite);
  CHECK(active_pixel(*session, 7, 0) == kBlue);
  // Columns 32-39 use the second half of the IRM: 0x55 = 0 1 0 1 0 1 0 1, colour 0xE1 = foreground 12.
  CHECK(active_pixel(*session, 32 * 8, 0) == kBlue);
  CHECK(active_pixel(*session, 32 * 8 + 1, 0) == kGreenBlue);
  CHECK(active_pixel(*session, 32 * 8 + 2, 0) == kBlue);
  // The border is black.
  CHECK(active_pixel(*session, 0, 0) == kWhite);
  const auto view = session->core().video();
  CHECK(view.row(0)[0] == 0xFF000000u);
  CHECK(view.width == 352);
  CHECK(view.height == 288);
}

TEST_CASE("KC 85/4 video: the high-resolution four-colour mode and the second screen", "[kc85][kc85video]") {
  auto session = boot("kc85_4");
  run(*session, 100);
  // Screen 0, pixel plane (port 84 BLA=0), high resolution (FPIX=0): 0xAA in the pixel byte, 0xCC in
  // the colour byte: black, red, cyan and white per pixel.
  run_program(*session, {
                            0xF3,                         // DI
                            0x3E, 0x00, 0xD3, 0x84,       // LD A,0; OUT (84h),A
                            0x3E, 0xAA, 0x32, 0x00, 0x80, // pixels (page 0)
                            0x3E, 0x02, 0xD3, 0x84,       // BLA=colour page 0 (bit 1)
                            0x3E, 0xCC, 0x32, 0x00, 0x80, // colour byte
                            0x3E, 0x00, 0xD3, 0x84,       // display screen 0, high resolution
                            0x18, 0xFE                    // JR $
                        });
  run(*session, 3);
  constexpr std::uint32_t kBlack = 0xFF000000u, kRed = 0xFFFF0000u, kCyan = 0xFF00FFFFu, kWhite = 0xFFFFFFFFu;
  CHECK(active_pixel(*session, 0, 0) == kWhite);
  CHECK(active_pixel(*session, 1, 0) == kCyan);
  CHECK(active_pixel(*session, 2, 0) == kRed);
  CHECK(active_pixel(*session, 3, 0) == kBlack);
  CHECK(active_pixel(*session, 4, 0) == kWhite);
  CHECK(active_pixel(*session, 7, 0) == kBlack);
  // Screen 1: pages 2 (pixels, BLA1) and 3 (colour, BLA1+BLA0); BILD=1 displays it.
  run_program(*session, {
                            0xF3,                         // DI
                            0x3E, 0x04, 0xD3, 0x84,       // pixels page 2
                            0x3E, 0x0F, 0x32, 0x00, 0x80, // pixels: first four 0, last four 1
                            0x3E, 0x06, 0xD3, 0x84,       // colour page 3
                            0x3E, 0xF0, 0x32, 0x00, 0x80, // colour: first four 1, last four 0
                            0x3E, 0x01, 0xD3, 0x84,       // BILD=1: display screen 1, high resolution
                            0x18, 0xFE                    // JR $
                        });
  run(*session, 3);
  CHECK(active_pixel(*session, 0, 0) == kCyan);
  CHECK(active_pixel(*session, 3, 0) == kCyan);
  CHECK(active_pixel(*session, 4, 0) == kRed);
  CHECK(active_pixel(*session, 7, 0) == kRed);
}

TEST_CASE("KC 85 sound: the CTC flips the DAC and 600 frames are 12 s at 50 Hz", "[kc85][kc85sound]") {
  for (const std::string model : {"kc85_3", "kc85_4"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      run(*session, 100);
      const std::uint8_t dac_pio = model == "kc85_3" ? 0xE0 : 0x00;
      // PIO B drives the DAC level; CTC channel 0 in timer mode (prescaler 256, TC 16) flips K0, which
      // the DAC and the speaker output: a square wave near 214 Hz.
      run_program(*session, {
                                0xF3,                      // DI
                                0x3E, dac_pio, 0xD3, 0x89, // PIO B data
                                0x3E, 0x17, 0xD3, 0x8C,    // CTC 0: timer, prescale 256, TC follows, reset
                                0x3E, 0x10, 0xD3, 0x8C,    // TC = 16
                                0x18, 0xFE                 // JR $
                            });
      run(*session, 2);
      const auto samples = session->core().audio().samples;
      REQUIRE(!samples.empty());
      CHECK(std::ranges::any_of(samples, [](std::int16_t s) { return s != 0; }));
      const auto state = session->save_state();
      run(*session, 1);
      const auto after_state = session->core().audio().samples;
      const std::vector<std::int16_t> expected(after_state.begin(), after_state.end());
      session->load_state(state);
      run(*session, 1);
      CHECK(std::ranges::equal(expected, session->core().audio().samples));
      // 600 frames at 50.08 Hz: about 12 s of 48 kHz audio.
      std::size_t total = 0;
      for (int frame = 0; frame < 600; ++frame) {
        session->run_frame(session->make_input(), {false, true});
        total += session->core().audio().frames();
      }
      const double seconds = static_cast<double>(total) / 48000.0;
      INFO("600 frames gave " << seconds << " s of audio");
      CHECK(seconds > 11.8);
      CHECK(seconds < 12.1);
      const double rate = static_cast<double>(session->core().refresh_rate().num) /
                          static_cast<double>(session->core().refresh_rate().den);
      CHECK(rate > 49.5);
      CHECK(rate < 50.5);
    }
  }
}

TEST_CASE("KC 85 modules: the M011 RAM is enabled by SWITCH and the M012 ROM answers its id", "[kc85][kc85modules]") {
  auto session = boot("kc85_3");
  run(*session, 450);
  auto* bus = session->core().service<emu::MemoryDomains>()->find("System Bus");
  CHECK(bus->peek(0x4000) == 0xFF);
  command(*session, "SWITCH 8 3");
  run(*session, 60);
  bus->poke(0x4321, 0x5A);
  CHECK(bus->peek(0x4321) == 0x5A);
  // A ROM module in the second cartridge slot (module address 0Ch): SWITCH C 0 reads its id.
  const auto rom = kLocal / "kc85/roms/m012.bin";
  if (!std::filesystem::exists(rom)) {
    SKIP("Missing local M012 ROM");
  }
  auto rom_session = boot("kc85_3", {{"cart2", "m012"}});
  rom_session->insert_media(1, read_file(rom), "m012.bin");
  run(*rom_session, 450);
  command(*rom_session, "SWITCH C 0");
  run(*rom_session, 60);
  const auto text = screen_text(*rom_session, "kc85_3");
  INFO(text);
  CHECK(text.find("0C FB") != std::string::npos);
}

TEST_CASE("KC 85 BASIC saves to tape and a fresh machine loads and runs it (local)", "[kc85][kc85record]") {
  auto session = boot("kc85_3");
  run(*session, 450);
  command(*session, "BASIC");
  run(*session, 120);
  press(*session, "ENTER"); // accept BASIC's memory-end question
  run(*session, 150);
  command(*session, "10 PRINT 6*7");
  run(*session, 60);
  auto* tape = session->core().service<emu::TapeDeckStatus>();
  const auto blank = tape->blank_tape();
  REQUIRE(blank);
  session->insert_media(0, blank->image, "blank.csw");
  press(*session, "Record Tape");
  run(*session, 20);
  command(*session, "CSAVE \"X\"");
  run(*session, 700);
  REQUIRE(screen_text(*session, "kc85_3").find("VERIFY") != std::string::npos);
  press(*session, "ENTER"); // VERIFY ?(Y): N
  run(*session, 200);
  press(*session, "Stop Tape");
  run(*session, 20);
  REQUIRE_FALSE(tape->tape_recording());
  const auto written = session->written_media();
  REQUIRE(written.size() == 1);
  REQUIRE(written[0].extension == "csw");
  REQUIRE(written[0].image.size() > 500);

  auto fresh = boot("kc85_3");
  fresh->insert_media(0, written[0].image, "readback.csw");
  run(*fresh, 450);
  command(*fresh, "BASIC");
  run(*fresh, 120);
  press(*fresh, "ENTER");
  run(*fresh, 150);
  command(*fresh, "CLOAD \"X\"");
  run(*fresh, 900);
  auto text = screen_text(*fresh, "kc85_3");
  INFO(text);
  REQUIRE(text.find("FILE FOUND") != std::string::npos);
  command(*fresh, "RUN");
  run(*fresh, 120);
  text = screen_text(*fresh, "kc85_3");
  INFO(text);
  CHECK(text.find("42") != std::string::npos);
}

TEST_CASE("KC 85/3 loads a real MAME tape to its title screen (local)", "[kc85][kc85load]") {
  const auto tap = kLocal / "kc85/roms/ali.tap";
  if (!std::filesystem::exists(tap)) {
    SKIP("Missing local ali.tap");
  }
  auto session = boot("kc85_3");
  session->insert_media(0, read_file(tap), "ali.tap");
  run(*session, 450);
  command(*session, "SWITCH 8 3");
  run(*session, 120);
  command(*session, "LOAD");
  // ALI's header gives an entry address, so CAOS starts it when the load ends (about 80 s of tape).
  // The title screen is a dark green frame around a dark red card with white text and orange credits.
  int green = 0, red = 0, orange = 0, white = 0;
  for (int chunk = 0; chunk < 75 && !(red > 15000 && orange > 100); ++chunk) {
    run(*session, 100);
    const auto view = session->core().video();
    green = red = orange = white = 0;
    for (int y = 0; y < view.height; ++y) {
      for (int x = 0; x < view.width; ++x) {
        const auto p = view.row(y)[x];
        if (p == 0xFF00A000u) {
          ++green;
        } else if (p == 0xFFA00000u) {
          ++red;
        } else if (p == 0xFFFFA000u) {
          ++orange;
        } else if (p == 0xFFFFFFFFu) {
          ++white;
        }
      }
    }
  }
  INFO("green pixels " << green << ", red pixels " << red << ", orange " << orange << ", white " << white);
  CHECK(green > 10000);
  CHECK(red > 15000);
  CHECK(orange > 100);
  CHECK(white > 100);
}

TEST_CASE("KC 85/3 loads a TOSEC KCC collection and starts its menu (local)", "[kc85][kc85load]") {
  const auto kcc = kLocal /
                   "kc85/tosec/Robotron/HC900, KC85 2, KC85 3 & KC85 4/Various/3 Spiele (1988)(Holger Knablowski)/"
                   "3 Spiele (1988)(Holger Knablowski).kcc";
  if (!std::filesystem::exists(kcc)) {
    SKIP("Missing local TOSEC KCC");
  }
  auto session = boot("kc85_3");
  session->insert_media(0, read_file(kcc), "spiele.kcc");
  run(*session, 450);
  command(*session, "SWITCH 8 3");
  run(*session, 120);
  command(*session, "LOAD");
  run(*session, 9500);
  command(*session, "MENU");
  run(*session, 400);
  command(*session, "SPIELE1");
  run(*session, 700);
  const auto text = screen_text(*session, "kc85_3");
  INFO(text);
  CHECK(text.find("HASENJAGD") != std::string::npos);
  CHECK(text.find("TROPFENFANGEN") != std::string::npos);
  // The menu has dark yellow banner bars and a dark green record field.
  const auto view = session->core().video();
  int yellow = 0, green = 0;
  for (int y = 0; y < view.height; ++y) {
    for (int x = 0; x < view.width; ++x) {
      const auto p = view.row(y)[x];
      if (p == 0xFFA0A000u) {
        ++yellow;
      } else if (p == 0xFF00A000u) {
        ++green;
      }
    }
  }
  INFO("yellow pixels " << yellow << ", green pixels " << green);
  CHECK(yellow > 1000);
  CHECK(green > 100);
}

TEST_CASE("KC 85 with the D004: MicroDOS starts from its disk and copies a file (local)", "[kc85][kc85disk]") {
  const std::vector<std::filesystem::path> files{kLocal / "kc85/mame-sl/kc_flop/kc_flop/mdos.zip"};
  if (!std::filesystem::exists(files[0])) {
    SKIP("The local MicroDOS disk isn't here");
  }
  auto session = boot("kc85_4", {{"expansion", "d004"}});
  host::insert_game(*session, files);
  const auto type_in = [&](const std::string& script, int frames) {
    host::Typist typist(session->core(), "kc85");
    typist.type(script);
    auto input = session->make_input();
    for (int frame = 0; frame < frames; ++frame) {
      typist.fill(input);
      session->run_frame(input);
    }
  };
  type_in(host::game_loading(*session, files), 1700);
  type_in("PIP NEU.TXT=INITIAL.SUB\n", 500);
  const auto middle = session->save_state();
  type_in("~1", 400);
  const auto digest = session->digest();
  session->load_state(middle);
  type_in("~1", 400);
  CHECK(session->digest() == digest);
  constexpr std::size_t kDrive = 2;
  const auto written = session->core().service<emu::MediaBay>()->written(kDrive, 0);
  REQUIRE(written);
  constexpr std::string_view kName = "NEU     TXT";
  CHECK_FALSE(std::ranges::search(written->image, kName).empty());
}
