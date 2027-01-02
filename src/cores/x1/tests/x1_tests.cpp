// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/x1/x1.h"
#include "devices/storage/floppy/formats/d88/d88.h"
#include "devices/storage/tape/formats/x1_tape/x1_tape.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace {
using namespace vitrine;
const auto kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

std::unique_ptr<host::Session> boot(const std::string& model, bool accelerate = true) {
  const auto& factory = cores::x1_factory();
  static host::FirmwareManager manager(kLocal / "firmware", {});
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  if (!options.firmware("x1." + model) || !options.firmware(model == "x1" ? "x1.font" : "x1.turbo_font")) {
    SKIP("Missing local firmware for " << model);
  }
  if (model != "x1") {
    for (const auto* id : {"x1.ank", "x1.kanji1", "x1.kanji2", "x1.kanji3", "x1.kanji4"}) {
      if (!options.firmware(id)) {
        SKIP("Missing local firmware " << id);
      }
    }
  }
  emu::SettingsValues sync(factory.sync_schema());
  sync.set("model", model);
  sync.set("accelerate", accelerate);
  return std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
}

void run(host::Session& session, int frames) {
  const auto input = session.make_input();
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(input, {frame == frames - 1, true});
  }
}

std::string screen(host::Session& session) {
  auto* video = session.core().service<emu::MemoryDomains>()->find("VRAM");
  std::string text;
  for (int cell = 0; cell < 2048; ++cell) {
    const int code = video->peek(0x800 + cell);
    text += code >= 32 && code < 127 ? static_cast<char>(code) : ' ';
    if (cell % 80 == 79) {
      text += '\n';
    }
  }
  return text;
}

void press(host::Session& session, std::string key, bool shift = false) {
  auto input = session.make_input();
  if (shift) {
    input.set_pressed(session.controller().find_button("Key SHIFT").value(), true);
    for (int frame = 0; frame < 3; ++frame) {
      session.run_frame(input);
    }
  }
  const bool control = key == "Play Tape" || key == "Reset" || key == "Power";
  input.set_pressed(session.controller().find_button(control ? key : "Key " + key).value(), true);
  for (int frame = 0; frame < 6; ++frame) {
    session.run_frame(input);
  }
  run(session, 6);
}

void type(host::Session& session, std::string_view line) {
  for (char key : line) {
    if (key == '"') {
      press(session, "2", true);
    } else if (key == '*') {
      press(session, ":", true);
    } else {
      press(session, key == ' ' ? "SPACE" : std::string(1, key));
    }
  }
}

TEST_CASE("Sharp X1 IPL replay (local)", "[x1][x1boot]") {
  for (const std::string model : {"x1", "x1turbo40", "x1turbo"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      run(*session, 900);
      INFO(screen(*session));
      REQUIRE(screen(*session).find("F:Floppy") != std::string::npos);
      const auto state = session->save_state();
      run(*session, 15);
      const auto expected = session->digest();
      session->load_state(state);
      run(*session, 15);
      CHECK(session->digest() == expected);
    }
  }
}

void insert(host::Session& session, std::size_t slot, std::string_view filename) {
  const auto root = kLocal / "x1"; // TOSEC's sets and MAME's software list
  if (std::filesystem::exists(root)) {
    for (const auto& entry : std::filesystem::recursive_directory_iterator(root)) {
      if (entry.path().filename() == filename) {
        std::ifstream file(entry.path(), std::ios::binary);
        session.insert_media(slot, {std::istreambuf_iterator<char>(file), {}}, std::string(filename));
        return;
      }
    }
  }
  SKIP("Missing local " << filename);
}

TEST_CASE("Sharp X1 HuBASIC from disk (local)", "[x1][x1basic]") {
  for (const std::string model : {"x1", "x1turbo40", "x1turbo"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      insert(*session, 1, "HuBASIC CZ-8FB01 v1.0 (19xx)(Sharp).2d");
      run(*session, 650); // allow HuBASIC to finish RUN "Start up.Bas"
      INFO(screen(*session));
      type(*session, "PRINT 6*7");
      press(*session, "RETURN");
      run(*session, 30);
      INFO(screen(*session));
      CHECK(screen(*session).find("42") != std::string::npos);
    }
  }
}

std::unique_ptr<host::Session> tape_basic() {
  auto session = boot("x1");
  insert(*session, 0, "Sharp-HuBASIC CZ-8CB01 v1.0 (1982)(Sharp - Hudson).tap");
  for (int i = 0; i < 45 && screen(*session).find("Ok") == std::string::npos; ++i) {
    run(*session, 100);
  }
  run(*session, 20);
  REQUIRE(screen(*session).find("Ok") != std::string::npos);
  return session;
}

TEST_CASE("Sharp X1 HuBASIC from cassette (local)", "[x1][x1tape]") {
  auto session = tape_basic();
  INFO(screen(*session));
  type(*session, "PRINT 6*7");
  press(*session, "RETURN");
  run(*session, 30);
  INFO(screen(*session));
  CHECK(screen(*session).find("42") != std::string::npos);
}

TEST_CASE("X1 BASIC recording (local)", "[x1][x1record]") {
  auto session = tape_basic();
  auto* bay = session->core().service<emu::MediaBay>();
  auto blank = session->core().service<emu::TapeDeckStatus>()->blank_tape();
  REQUIRE(blank);
  session->insert_media(0, blank->image, "saved.csw");
  bay->select(0, 1);
  type(*session, "10 PRINT 6*7");
  press(*session, "RETURN");
  type(*session, "SAVE\"X\"");
  press(*session, "RETURN");
  run(*session, 1200);
  REQUIRE_FALSE(session->core().service<emu::TapeDeckStatus>()->tape_recording());
  INFO(screen(*session));
  const auto written = session->written_media();
  REQUIRE(written.size() == 1);
  session->insert_media(0, written[0].image, "readback.csw");
  bay->select(0, 2);
  type(*session, "NEW");
  press(*session, "RETURN");
  type(*session, "LOAD\"X\"");
  press(*session, "RETURN");
  run(*session, 1100);
  type(*session, "RUN");
  press(*session, "RETURN");
  run(*session, 80);
  INFO(screen(*session));
  CHECK(screen(*session).find("42") != std::string::npos);
}

TEST_CASE("X1 BASIC LOAD from tape (local)", "[x1][x1load]") {
  auto session = tape_basic();
  insert(*session, 0, "Super Barricade (198x)(Hudson Soft)(JP)[Req HuBasic].tap");
  session->core().service<emu::MediaBay>()->select(0, 1);
  type(*session, "LOAD\"\"");
  press(*session, "RETURN");
  run(*session, 4200);
  INFO(screen(*session));
  type(*session, "RUN");
  press(*session, "RETURN");
  run(*session, 400);
  INFO(screen(*session));
  CHECK(screen(*session).find("WAIT A MIMUTE") != std::string::npos);
}

TEST_CASE("X1 IPL acceleration leaves the same program in RAM (local)", "[x1][x1speed]") {
  std::vector<std::uint8_t> reference;
  int normal_frames = 0;
  for (const bool accelerate : {false, true}) {
    auto session = boot("x1", accelerate);
    insert(*session, 0, "Space Hamburger (198x)(Hudson Soft)(JP).tap");
    auto* memory = session->core().service<emu::MemoryDomains>()->main_memory();
    std::vector<std::uint8_t> loaded;
    // The CZ-800C jumps through FF78 to turn the IPL off. Snapshot just
    // the file, before the first instruction can change its variables.
    session->core().service<emu::ExecHooks>()->set_port_write_hook([&](std::uint64_t port, std::uint8_t) {
      if (port == 0x1E00 && loaded.empty()) {
        const int size = memory->peek(0xFF12) | (memory->peek(0xFF13) << 8);
        const int start = memory->peek(0xFF14) | (memory->peek(0xFF15) << 8);
        for (int i = 0; i < size; ++i) {
          loaded.push_back(memory->peek((start + i) & 0xFFFF));
        }
      }
    });
    int frames = 0;
    while (loaded.empty() && frames < 5000) {
      run(*session, 50);
      frames += 50;
    }
    REQUIRE(loaded.size() > 1024);
    if (!accelerate) {
      reference = loaded;
      normal_frames = frames;
    } else {
      CHECK(frames < normal_frames);
      CHECK(loaded == reference);
    }
  }
}

TEST_CASE("X1 boots D88 and HFE software (local)", "[x1][x1games]") {
  SECTION("Cross Chase") {
    auto session = boot("x1");
    insert(*session, 1, "Cross Chase (2021-05-13)(Caruso, Fabrizio).d88");
    run(*session, 700);
    INFO(screen(*session));
    CHECK(screen(*session).find("C r o s s  C h a s e") != std::string::npos);
  }
  SECTION("Nocturne") {
    auto session = boot("x1");
    insert(*session, 1, "Nocturne (1988)(System Boys)(JP).hfe");
    run(*session, 1500); // the disc turns at its own pace: sectors come as they reach the head
    CHECK(screen(*session).find("NOCTURNE") != std::string::npos);
  }
}

// A synthetic IPL exercises the real Z80 bus without needing any local dumps.
std::unique_ptr<host::Session> machine(std::vector<std::uint8_t> program, bool turbo = false, bool fm_board = false) {
  program.resize(turbo ? 32768 : 4096);
  host::SessionOptions options;
  options.firmware = [program](std::string_view id) {
    if (id.starts_with("x1.x1")) {
      return program;
    }
    return std::vector<std::uint8_t>(id == "x1.ank" ? 8192 : id.starts_with("x1.kanji") ? 32768 : 2048);
  };
  const auto& factory = cores::x1_factory();
  emu::SettingsValues sync(factory.sync_schema());
  sync.set("model", std::string(turbo ? "x1turbo40" : "x1"));
  sync.set("fm_board", fm_board);
  return std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
}

TEST_CASE("X1 extended writes end on any input and the ROM slot has a 24-bit latch", "[x1][x1bus]") {
  auto session = machine({0x01, 0x03, 0x1A, 0x3E, 0x82, 0xED, 0x79,       // PPI mode 0, PB input
                          0x0D, 0x3E, 0x20, 0xED, 0x79, 0xAF, 0xED, 0x79, // falling PC5
                          0x01, 0x42, 0x00, 0x3E, 0xA5, 0xED, 0x79,       // all three planes
                          0xED, 0x78, 0x06, 0x80, 0xAF, 0xED, 0x79,       // read ends it, clear red only
                          0x01, 0x00, 0x0E, 0x3E, 0x01, 0xED, 0x79,       // ROM offset 010000
                          0x0E, 0x03, 0xED, 0x78, 0x32, 0x00, 0x80, 0x76});
  std::vector<std::uint8_t> cart(65537);
  cart.back() = 0x5A;
  session->insert_media(3, cart, "probe.rom");
  run(*session, 1);
  auto* domains = session->core().service<emu::MemoryDomains>();
  CHECK(domains->main_memory()->peek(0x8000) == 0x5A);
  const auto* gram = domains->find("GRAM");
  CHECK(gram->peek(0x42) == 0xA5);
  CHECK(gram->peek(0x4042) == 0);
  CHECK(gram->peek(0x8042) == 0xA5);
}

TEST_CASE("X1 turbo banks lie in the lower half of its memory", "[x1][x1bus]") {
  auto session = machine({0xC3, 0x00, 0x90}, true);
  auto* domains = session->core().service<emu::MemoryDomains>();
  auto* memory = domains->main_memory();
  constexpr std::uint8_t program[] = {0x01, 0x00, 0x0B, 0x3E, 0x03, 0xED, 0x79,             // bank 3
                                      0x3E, 0xA5, 0x32, 0xFF, 0x7F, 0x32, 0x00, 0x80,       // into it, and above it
                                      0x3E, 0x04, 0xED, 0x79, 0x3A, 0xFF, 0x7F, 0x32, 0x01, // bank 4 is another
                                      0x80, 0x3E, 0x03, 0xED, 0x79, 0x3A, 0xFF, 0x7F, 0x32, // and 3 kept it
                                      0x02, 0x80, 0x76};
  for (std::size_t index = 0; index < std::size(program); ++index) {
    memory->poke(0x9000 + index, program[index]);
  }
  run(*session, 1);
  CHECK(memory->peek(0x7FFF) == 0);
  CHECK(memory->peek(0x8000) == 0xA5);
  CHECK(memory->peek(0x8001) == 0);
  CHECK(memory->peek(0x8002) == 0xA5);
}

TEST_CASE("X1 MB8877 sector writes survive export", "[x1][x1write]") {
  for (const bool container : {false, true}) {
    auto session = machine({0x01, 0xFC, 0x0F, 0x3E, 0x80, 0xED, 0x79,                         // drive zero, motor on
                            0x11, 0x00, 0x00, 0x1B, 0x7A, 0xB3, 0x20, 0xFB,                   // spin up
                            0x1B, 0x7A, 0xB3, 0x20, 0xFB, 0x0E, 0xFA, 0x3E, 0x01, 0xED, 0x79, // sector 1
                            0x0E, 0xF8, 0x3E, 0xA0, 0xED, 0x79,                               // write sector
                            0x0E, 0xFB, 0x16, 0x00, 0x3E, 0xA5, 0xED, 0x79, 0x15, 0x20, 0xFB, 0x76});
    std::vector<std::uint8_t> raw(devices::kSharp2DBytes);
    session->insert_media(1, container ? devices::d88_from_flux(devices::flux_from_2d(raw)) : raw,
                          container ? "test.d88" : "test.2d");
    run(*session, 60);
    const auto written = session->written_media();
    REQUIRE(written.size() == 1);
    CHECK(written.front().extension == (container ? "d88" : "2d"));
    const auto& image = written.front().image;
    const auto saved = container ? devices::sharp_2d_from_flux(devices::flux_from_d88(image)) : image;
    std::fill_n(raw.begin(), 256, 0xA5);
    CHECK(saved == raw);
  }
}

TEST_CASE("X1 turbo 400-line mode keeps odd and even rasters distinct", "[x1][x1bus]") {
  auto session =
      machine({0x01, 0x03, 0x1A, 0x3E, 0x82, 0xED, 0x79, 0x0D, 0xAF, 0xED, 0x79, // PC6 low, 640 dots
               0x01, 0xD0, 0x1F, 0x3E, 0x41, 0xED, 0x79,                         // SCRN high scan, 16 rasters
               0x01, 0x00, 0x18, 0x3E, 0x01, 0xED, 0x79,                         // R1 displayed columns
               0x0C, 0x3E, 0x50, 0xED, 0x79, 0x0D, 0x3E, 0x06, 0xED, 0x79, 0x0C, 0x3E, 0x19, 0xED, 0x79, // R6 rows
               0x0D, 0x3E, 0x09, 0xED, 0x79, 0x0C, 0x3E, 0x0F, 0xED, 0x79,                               // R9 height
               0x01, 0x00, 0x48, 0x3E, 0xFF, 0xED, 0x79, // blue on raster 1
               0x76},
              true);
  run(*session, 60); // the dual-scan display switches over to 24 kHz (blank for 800 ms)
  const auto view = session->core().video();
  CHECK(view.height >= 800);
  int blue = 0;
  for (int y = 0; y < view.height; ++y) {
    blue += static_cast<int>(std::ranges::count(view.row(y), 0xFF0000FFu));
  }
  CHECK(blue == 16); // one byte, two CRT rows
}

TEST_CASE("X1 turbo: the display blanks while it switches to 24 kHz; a 15 kHz monitor shows none of it",
          "[x1][x1bus]") {
  const auto shows = [](const emu::VideoView& view) {
    for (int y = 0; y < view.height; ++y) {
      if (std::ranges::count(view.row(y), 0xFF0000FFu) > 0) {
        return true;
      }
    }
    return false;
  };
  for (const bool dual : {true, false}) {
    INFO((dual ? "dual-scan" : "15 kHz"));
    auto session =
        machine({0x01, 0x03, 0x1A, 0x3E, 0x82, 0xED, 0x79, 0x0D, 0xAF, 0xED, 0x79, // PC6 low, 640 dots
                 0x01, 0xD0, 0x1F, 0x3E, 0x41, 0xED, 0x79,                         // SCRN high scan, 16 rasters
                 0x01, 0x00, 0x18, 0x3E, 0x01, 0xED, 0x79,                         // R1 displayed columns
                 0x0C, 0x3E, 0x50, 0xED, 0x79, 0x0D, 0x3E, 0x06, 0xED, 0x79, 0x0C, 0x3E, 0x19, 0xED, 0x79, // R6 rows
                 0x0D, 0x3E, 0x09, 0xED, 0x79, 0x0C, 0x3E, 0x0F, 0xED, 0x79,                               // R9 height
                 0x01, 0x00, 0x48, 0x3E, 0xFF, 0xED, 0x79, // blue on raster 1
                 0x76},
                true);
    emu::SettingsValues settings(session->factory().settings_schema());
    settings.set("monitor", dual ? "dual" : "standard");
    session->put_settings(settings);
    run(*session, 5);
    CHECK_FALSE(shows(session->core().video()));
    run(*session, 55);
    CHECK(shows(session->core().video()) == dual);
  }
}

TEST_CASE("X1 FM board: a note on the left, and its timers' interrupts", "[x1][x1bus][x1fm]") {
  std::vector<std::uint8_t> program{
      0x31, 0x00, 0x90, 0x21, 0x80, 0x00, 0x16, 0x00,             // SP 9000, the registers at 0080, their number
      0x01, 0x00, 0x07, 0x7E, 0xED, 0x79, 0x23, 0x0C,             // the address to 0700
      0x7E, 0xED, 0x79, 0x23, 0x15, 0x20, 0xF1,                   // the value to 0701
      0xED, 0x78, 0x32, 0x01, 0x80,                               // the status to 8001
      0x0E, 0x04, 0x3E, 0x40, 0xED, 0x79,                         // the timers' vector
      0x3E, 0x27, 0xED, 0x79, 0xAF, 0xED, 0x79,                   // channel 0: 4 MHz / 65,536
      0x0E, 0x07, 0x3E, 0xC7, 0xED, 0x79, 0x3E, 0x02, 0xED, 0x79, // channel 3 counts two of those
      0xED, 0x5E, 0xFB, 0x76, 0x18, 0xFD};                        // IM 2, EI, HALT for ever
  REQUIRE(program.size() <= 0x46);
  program.resize(0x100);
  program[0x46] = 0x50; // channel 3's routine: one more in 8000
  constexpr std::array<std::uint8_t, 11> kRoutine{0xF5, 0x21, 0x00, 0x80, 0x34, 0xF1, 0xFB, 0xED, 0x4D, 0x00, 0x00};
  std::copy(kRoutine.begin(), kRoutine.end(), program.begin() + 0x50);
  std::vector<std::uint8_t> notes{0x20, 0x47, 0x28, 0x4A}; // the left side alone, four carriers
  for (int op = 0; op < 4; ++op) {
    const auto at = static_cast<std::uint8_t>(op * 8);
    for (const auto& [reg, value] : {std::pair{0x40, 1}, {0x60, 0x10}, {0x80, 0x1F}, {0xE0, 0x0F}}) {
      notes.push_back(static_cast<std::uint8_t>(reg + at));
      notes.push_back(static_cast<std::uint8_t>(value));
    }
  }
  notes.insert(notes.end(), {0x08, 0x78}); // key on
  program[7] = static_cast<std::uint8_t>(notes.size() / 2);
  std::copy(notes.begin(), notes.end(), program.begin() + 0x80);

  const auto peaks = [](host::Session& session) {
    std::array<int, 2> peak{};
    const auto input = session.make_input();
    for (int frame = 0; frame < 60; ++frame) {
      session.run_frame(input, {false, true});
      const auto samples = session.core().audio().samples;
      for (std::size_t i = 0; i < samples.size(); ++i) {
        peak[i % 2] = std::max(peak[i % 2], std::abs(static_cast<int>(samples[i])));
      }
    }
    return peak;
  };
  auto with = machine(program, false, true);
  const auto loud = peaks(*with);
  CHECK(loud[0] > 1000);
  CHECK(loud[1] < loud[0] / 50);
  const auto* memory = with->core().service<emu::MemoryDomains>()->main_memory();
  const int interrupts = memory->peek(0x8000);
  CHECK(interrupts >= 29);
  CHECK(interrupts <= 31);
  CHECK((memory->peek(0x8001) & 0x80) != 0); // busy just after a write

  auto without = machine(program);
  CHECK(peaks(*without)[0] < 50);
  CHECK(without->core().service<emu::MemoryDomains>()->main_memory()->peek(0x8000) == 0);
}

TEST_CASE("X1 PSG reads both active-low joysticks", "[x1][x1bus]") {
  auto session = machine({0x01, 0x00, 0x1C, 0x3E, 0x0E, 0xED, 0x79, 0x06, 0x1B, 0xED, 0x78, 0x32, 0x00, 0x80,
                          0x06, 0x1C, 0x3E, 0x0F, 0xED, 0x79, 0x06, 0x1B, 0xED, 0x78, 0x32, 0x01, 0x80, 0x76});
  auto input = session->make_input();
  for (const auto* button : {"P1 Up", "P1 Fire 1", "P2 Right", "P2 Fire 2"}) {
    input.set_pressed(session->controller().find_button(button).value(), true);
  }
  session->run_frame(input);
  auto* memory = session->core().service<emu::MemoryDomains>()->main_memory();
  CHECK(memory->peek(0x8000) == 0xDE);
  CHECK(memory->peek(0x8001) == 0xB7);
}

TEST_CASE("X1 packed tapes use the header rate, MSB first", "[x1][x1format]") {
  std::vector<std::uint8_t> tape(41);
  std::copy_n("TAPE", 4, tape.begin());
  tape[0x1C] = 0x80;
  tape[0x1D] = 0x3E; // 16000 Hz
  tape[0x20] = 8;
  tape[0x28] = 0xF0;
  const auto blocks = devices::read_x1_tape(tape, "sample.tap");
  REQUIRE(blocks.size() == 1);
  CHECK(blocks[0].periods == std::vector<int>{875, 875});
  CHECK(blocks[0].levels == std::vector<std::uint8_t>{1, 0});
  tape[0x1D] = 0;
  CHECK_THROWS(devices::read_x1_tape(tape, "sample.tap"));
}

TEST_CASE("X1: CAPS and KANA lamps follow the keyboard locks", "[x1]") {
  auto s = boot("x1");
  auto* keyboard = s->core().service<emu::OnScreenKeyboard>();
  REQUIRE(keyboard != nullptr);

  auto caps = s->make_input();
  const auto caps_button = s->controller().find_button("Key CAPS");
  REQUIRE(caps_button.has_value());
  caps.set_pressed(*caps_button, true);
  s->run_frame(caps);
  caps.set_pressed(*caps_button, false);
  s->run_frame(caps);
  CHECK(keyboard->lit_keys() == std::vector<std::string>{"Key CAPS"});

  auto kana = s->make_input();
  const auto kana_button = s->controller().find_button("Key KANA");
  REQUIRE(kana_button.has_value());
  kana.set_pressed(*kana_button, true);
  s->run_frame(kana);
  kana.set_pressed(*kana_button, false);
  s->run_frame(kana);
  CHECK(keyboard->lit_keys() == (std::vector<std::string>{"Key CAPS", "Key KANA"}));

  auto release_caps = s->make_input();
  release_caps.set_pressed(*caps_button, true);
  s->run_frame(release_caps);
  release_caps.set_pressed(*caps_button, false);
  s->run_frame(release_caps);
  CHECK(keyboard->lit_keys() == std::vector<std::string>{"Key KANA"});
}

TEST_CASE("X1 Galaxian builds readable title glyphs on the beam (local)", "[x1][x1games]") {
  auto session = boot("x1");
  insert(*session, 1, "Galaxian X-1 (19xx)(Namco).2d");
  run(*session, 1200);
  INFO(screen(*session));
  CHECK(screen(*session).find("WE ARE THE GALAXIANS") != std::string::npos);
  // The title is drawn with generated PCG glyphs; W's planes must hold its bitmap.
  static constexpr std::array<std::uint8_t, 8> kW{0x63, 0x63, 0x63, 0x6B, 0x7F, 0x77, 0x63, 0x00};
  const auto* pcg = session->core().service<emu::MemoryDomains>()->find("PCG");
  for (int plane = 0; plane < 3; ++plane) {
    for (int row = 0; row < 8; ++row) {
      CHECK(pcg->peek(plane * 0x800 + 0x57 * 8 + row) == kW[static_cast<std::size_t>(row)]);
    }
  }
}

TEST_CASE("X1 Gall Force starts with an empty second drive (local)", "[x1][x1games]") {
  auto session = boot("x1");
  insert(*session, 1, "Gall Force - Eternal Story (19xx)(-)(Disk 1 of 3).d88");
  run(*session, 1200);
  INFO(screen(*session));
  CHECK(screen(*session).find("Disk read error") == std::string::npos);
  CHECK(screen(*session).find("GALL FORCE ETERNAL STORY") != std::string::npos);
}

// Pixels that aren't black in the current picture.
int lit_pixels(host::Session& session) {
  const auto view = session.core().video();
  int lit = 0;
  for (int y = 0; y < view.height; ++y) {
    for (const auto pixel : view.row(y)) {
      lit += (pixel & 0xFFFFFFu) != 0 ? 1 : 0;
    }
  }
  return lit;
}

// XZR's loader reads sector F7 on track 0 side 1 eight times and wants its bytes to differ (no-flux runs read as
// weak bits), then times reads of F7 and F6 on track 1, where F7 was written about 3% slow, and wants F7 at least six
// polling loops longer: that needs a flux image's timing (the SCP) and paced reads. It then asks for Disk B.
TEST_CASE("X1 XZR passes its protection from the flux image (local)", "[x1][x1games]") {
  auto session = boot("x1turbo40");
  insert(*session, 1, "XZR - Hakai no Guuzou (1988)(Telenet Japan)(JP)(Disk A).scp");
  insert(*session, 2, "XZR - Hakai no Guuzou (1988)(Telenet Japan)(JP)(Disk B).hfe");
  const auto* ram = session->core().service<emu::MemoryDomains>()->main_memory();
  const auto word = [&](int at) { return ram->peek(at) | (ram->peek(at + 1) << 8); };
  // 4176 tests the error code, then compares the two counts
  int checks = 0;
  int error = -1;
  int difference = 0;
  auto* hooks = session->core().service<emu::ExecHooks>();
  hooks->set_exec_hook([&](std::uint64_t address) {
    if (address == 0x4176 && checks++ == 0) {
      error = ram->peek(0x43D6);
      difference = word(0x43D7) - word(0x43D9);
    }
  });
  run(*session, 1500);
  hooks->set_exec_hook(nullptr);
  REQUIRE(checks > 0);
  CHECK(error == 0);      // F7 on track 0 read differently each time, and every read had a good CRC
  CHECK(difference >= 6); // F7's poll count on track 1 against F6's
  run(*session, 1800);
  CHECK(lit_pixels(*session) > 2000); // the intro's text
}

// Gandhara is two disks (MAME's software list has both; TOSEC only the first): with Disk B it reaches its title.
TEST_CASE("X1 Gandhara reaches its title with both disks (local)", "[x1][x1games]") {
  auto session = boot("x1turbo40");
  insert(*session, 1, "gandhara a.d88");
  insert(*session, 2, "gandhara b.d88");
  run(*session, 2400);
  CHECK(lit_pixels(*session) > 40000);
}

} // namespace
