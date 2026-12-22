// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "cores/zx81/lambda8300.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;

namespace {

const auto kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
constexpr int kDisplayFile = 0x407D; // the Lambda's is fixed, 24 full lines

struct Options {
  std::string ram = "auto";
  bool color = false;
  bool flash = false;
};

std::unique_ptr<host::Session> boot(const Options& wanted = {}) {
  const auto* factory = cores::find_core("zx81");
  REQUIRE(factory);
  static host::FirmwareManager firmware(kLocal / "firmware", {});
  const auto declarations = factory->firmware();
  for (const auto& declaration : declarations) {
    if (declaration.id.starts_with("zx81.lambda") && !firmware.resolve(declaration).found()) {
      SKIP("The Lambda 8300's firmware is missing");
    }
  }
  host::SessionOptions options;
  options.firmware = firmware.provider(declarations);
  emu::SettingsValues sync(factory->sync_schema());
  sync.set("model", std::string("lambda8300"));
  sync.set("ram", wanted.ram);
  sync.set("lambda_color", wanted.color);
  sync.set("flash_load", wanted.flash);
  return std::make_unique<host::Session>(*factory, sync, emu::SettingsValues(factory->settings_schema()), options);
}

void run(host::Session& session, int frames) {
  const auto idle = session.make_input();
  for (int i = 0; i < frames; ++i) {
    session.run_frame(idle);
  }
}

void key(host::Session& session, std::string_view name, bool shift = false) {
  auto input = session.make_input();
  if (shift) {
    input.set_pressed(*session.controller().find_button("Key Shift"), true);
    session.run_frame(input);
  }
  const auto button = session.controller().find_button(name);
  REQUIRE(button.has_value());
  input.set_pressed(*button, true);
  for (int i = 0; i < 5; ++i) {
    session.run_frame(input);
  }
  run(session, 8);
}

// Types a line with the Lambda's own key legends, letter by letter, and presses ENTER.
void type_line(host::Session& session, std::string_view line) {
  for (const char c : line) {
    switch (c) {
    case ' ':
      key(session, "Key Space");
      break;
    case '"':
      key(session, "Key 5", true);
      break;
    case ',':
      key(session, "Key 7", true);
      break;
    case '+':
      key(session, "Key L", true);
      break;
    case '*':
      key(session, "Key J", true);
      break;
    case '=':
      key(session, "Key 0", true);
      break;
    default:
      key(session, std::string("Key ") + c);
      break;
    }
  }
  key(session, "Key NewLine");
  run(session, 20); // the line is run and the keys are scanned again
}

emu::MemoryDomain& bus(host::Session& session) {
  return *session.core().service<emu::MemoryDomains>()->find("System Bus");
}

// The display file as text, a line for each row: the machine's codes for the letters, digits and space, `?` else.
std::string screen(host::Session& session) {
  auto& memory = bus(session);
  std::string text;
  for (int row = 0; row < 24; ++row) {
    for (int column = 0; column < 32; ++column) {
      const int code = memory.peek(static_cast<std::uint64_t>(kDisplayFile + 1 + row * 33 + column)) & 0x3F;
      char c = '?';
      if (code == 0) {
        c = ' ';
      } else if (code >= 0x26) {
        c = static_cast<char>('A' + code - 0x26);
      } else if (code >= 0x1C) {
        c = static_cast<char>('0' + code - 0x1C);
      }
      text += c;
    }
    text += '\n';
  }
  return text;
}

bool shows(host::Session& session, std::string_view wanted) {
  return screen(session).find(wanted) != std::string::npos;
}

int count(host::Session& session, std::uint32_t color) {
  const auto video = session.core().video();
  int total = 0;
  for (int y = 0; y < video.height; ++y) {
    total += static_cast<int>(std::ranges::count(video.row(y), color));
  }
  return total;
}

int peak(host::Session& session, int frames) {
  int result = 0;
  const auto idle = session.make_input();
  for (int i = 0; i < frames; ++i) {
    session.run_frame(idle);
    for (const auto sample : session.core().audio().samples) {
      result = std::max(result, std::abs(static_cast<int>(sample)));
    }
  }
  return result;
}

} // namespace

TEST_CASE("Lambda 8300 boots, shows white on black and runs a typed line (local)", "[zx81][lambda][local]") {
  for (const std::string ram : {"2", "16", "32"}) {
    CAPTURE(ram);
    auto session = boot({.ram = ram});
    run(*session, 200);
    INFO(screen(*session));
    CHECK(shows(*session, "READY"));
    const int white = count(*session, 0xFFFFFFFF);
    CHECK(white > 20);
    CHECK(white < 2000);
    const int top = bus(*session).peek(0x4004) | (bus(*session).peek(0x4005) << 8);
    CHECK(top == 0x4000 + std::stoi(ram) * 1024);

    type_line(*session, "PRINT 6*7");
    run(*session, 30);
    INFO(screen(*session));
    CHECK(shows(*session, "42 "));
  }
}

TEST_CASE("Lambda 8300 key clicks and SOUND reach the speaker (local)", "[zx81][lambda][local]") {
  auto session = boot();
  run(*session, 200);
  CHECK(peak(*session, 20) < 50);
  auto input = session->make_input();
  input.set_pressed(*session->controller().find_button("Key A"), true);
  int loudest = 0;
  std::size_t samples = 0;
  for (int i = 0; i < 6; ++i) {
    session->run_frame(input);
    samples = session->core().audio().samples.size();
    for (const auto sample : session->core().audio().samples) {
      loudest = std::max(loudest, std::abs(static_cast<int>(sample)));
    }
  }
  CHECK(loudest > 1000);
  // 64,584 T-states of 3.25 MHz at 48 kHz, two channels.
  CHECK(samples >= 2 * 953);
  CHECK(samples <= 2 * 955);
}

TEST_CASE("Lambda 8300 character generator reads back through ports &F5 and &F6 (local)", "[zx81][lambda][local]") {
  auto session = boot();
  run(*session, 200);
  // NOP twice, for a CPU caught in its display HALT; LD A,&26 (A); OUT (&F6),A; LD A,2; OUT (&F5),A; IN A,(&F6); LD
  // (&7000),A; JR $
  constexpr std::array<std::uint8_t, 17> code{0x00, 0x00, 0x3E, 0x26, 0xD3, 0xF6, 0x3E, 0x02, 0xD3,
                                              0xF5, 0xDB, 0xF6, 0x32, 0x00, 0x70, 0x18, 0xFE};
  auto& memory = bus(*session);
  for (std::size_t i = 0; i < code.size(); ++i) {
    memory.poke(0x7100 + i, code[i]);
  }
  REQUIRE(session->core().service<emu::Debuggable>()->set_register("PC", 0x7100));
  run(*session, 2);
  CHECK(memory.peek(0x7000) == 0x42); // the third line of the letter A
}

TEST_CASE("Lambda 8300 colour module paints ink, paper and border (local)", "[zx81][lambda][local]") {
  auto session = boot({.color = true});
  run(*session, 200);
  CHECK(shows(*session, "READY"));
  CHECK(bus(*session).peek(0x2100) == 0x07); // the ROM filled it with INK 7 on PAPER 0
  type_line(*session, "PAPER 1");
  type_line(*session, "INK 6");
  type_line(*session, "CLS");
  type_line(*session, "PRINT 6*7");
  run(*session, 30);
  INFO(screen(*session));
  CHECK(shows(*session, "42 "));
  type_line(*session, "BORDER 2"); // (which clears the screen)
  run(*session, 30);
  CHECK(count(*session, 0xFF0000FF) > 30'000);
  CHECK(count(*session, 0xFFFFFF00) > 20);
  CHECK(count(*session, 0xFFFF0000) > 10'000);
}

TEST_CASE("Lambda 8300 joystick closes its keyboard lines (local)", "[zx81][lambda][local]") {
  auto session = boot();
  run(*session, 200);
  const std::array<std::pair<const char*, const char*>, 5> pairs{
      {{"P1 Up", "Key 4"}, {"P1 Down", "Key R"}, {"P1 Left", "Key 7"}, {"P1 Right", "Key F"}, {"P1 Button", "Key U"}}};
  for (const auto& [stick, wanted] : pairs) {
    CAPTURE(stick);
    const auto state = session->save_state();
    key(*session, stick);
    const auto by_stick = screen(*session);
    session->load_state(state);
    key(*session, wanted);
    CHECK(screen(*session) == by_stick);
    session->load_state(state);
  }
}

TEST_CASE("Lambda 8300 state and determinism (local)", "[zx81][lambda][local]") {
  auto first = boot({.color = true});
  auto second = boot({.color = true});
  run(*first, 150);
  const auto state = first->save_state();
  type_line(*first, "PRINT 6*7");
  run(*second, 150);
  type_line(*second, "PRINT 6*7");
  CHECK(first->digest() == second->digest());
  second->load_state(state);
  type_line(*second, "PRINT 6*7");
  CHECK(first->digest() == second->digest());
}

TEST_CASE("Lambda 8300 loads Cross Chase from tape (local)", "[zx81][lambda][local]") {
  const auto path = kLocal / "zx81/lambda8300/Cross Chase (2021-05-13)(Caruso, Fabrizio)" /
                    "Cross Chase (2021-05-13)(Caruso, Fabrizio).p";
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    SKIP("Cross Chase for the Lambda 8300 is missing");
  }
  const std::vector<std::uint8_t> program{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  for (const bool flash : {true, false}) {
    CAPTURE(flash);
    auto session = boot({.flash = flash});
    run(*session, 200);
    session->core().service<emu::MediaBay>()->insert(0, program, path.filename().string());
    const auto* deck = session->core().service<emu::TapeDeckStatus>();
    type_line(*session, "LOAD \"\"");
    if (!flash) {
      CHECK(deck->playing());
    }
    // 13,511 bytes at about 3 ms a bit: five and a half minutes at the tape's own speed.
    for (int i = 0; i < (flash ? 1 : 25'000) && deck->playing(); ++i) {
      run(*session, 1);
    }
    run(*session, 300);
    CHECK_FALSE(deck->playing());
    CHECK(std::ranges::equal(std::span(program).subspan(0x500, 64), [&] {
      std::vector<std::uint8_t> loaded;
      for (int i = 0; i < 64; ++i) {
        loaded.push_back(bus(*session).peek(static_cast<std::uint64_t>(0x4009 + 0x500 + i)));
      }
      return loaded;
    }()));
    INFO(screen(*session));
    CHECK(shows(*session, "C R O S S"));
  }
}

TEST_CASE("Lambda 8300 keyboard is drawn with its 42 keys", "[zx81][lambda]") {
  const auto rows = cores::zx81::lambda_keyboard_rows();
  REQUIRE(rows.size() == 4);
  CHECK(rows[0].keys.size() == 11);
  CHECK(rows[0].keys.back().control == "Reset");
  CHECK(rows[1].keys.size() == 10);
  CHECK(rows[2].keys.size() == 10);
  CHECK(rows[3].keys.size() == 11);
}
