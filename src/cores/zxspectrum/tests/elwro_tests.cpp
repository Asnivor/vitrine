// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Elwro 800 Junior (docs/zxspectrum.md). The hardware's tests run small programs in a ROM of their own (more of it is
// in tests/roms/zxspectrum); the rest needs the machine's ROMs and disks, which are local only
// (tests/data/local/firmware/zxspectrum/elwro and tests/data/local/specnext/elwro), and skips without them.

#include "cores/registry.h"
#include "cores/shared/tests/local_session.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/runner.h"
#include "host/session.h"
#include "host/typing/loading.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;

namespace {

using Bytes = std::vector<std::uint8_t>;

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
constexpr std::size_t kRomBytes = 24 * 1024;
constexpr int kBootFrames = 250;
constexpr std::uint32_t kColour = 0x00FFFFFF;

const emu::CoreFactory& zx() {
  const auto* factory = cores::find_core("zxspectrum");
  REQUIRE(factory != nullptr);
  return *factory;
}

emu::SettingsValues elwro_sync() {
  emu::SettingsValues sync(zx().sync_schema());
  sync.set("machine", std::string("Elwro800Junior"));
  return sync;
}

host::SessionOptions local_options() {
  static host::FirmwareManager manager(kLocal / "firmware", std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions chosen;
  chosen.firmware = manager.provider(zx().firmware());
  return chosen;
}

std::unique_ptr<host::Session> with_program(const Bytes& program) {
  host::SessionOptions chosen;
  chosen.firmware = [program](std::string_view) -> std::optional<Bytes> {
    Bytes image(kRomBytes, 0x00);
    std::ranges::copy(program, image.begin());
    return image;
  };
  return std::make_unique<host::Session>(zx(), elwro_sync(), emu::SettingsValues(zx().settings_schema()), chosen);
}

void run(host::Session& session, int frames, std::initializer_list<const char*> pressed = {}) {
  auto input = session.make_input();
  for (const auto* name : pressed) {
    const auto button = session.controller().find_button(name);
    INFO(name);
    REQUIRE(button.has_value());
    input.set_pressed(*button, true);
  }
  for (int i = 0; i < frames; ++i) {
    session.run_frame(input);
  }
}

std::uint8_t peek(host::Session& session, std::uint16_t address) {
  auto* domains = session.core().service<emu::MemoryDomains>();
  auto* domain = domains->find(address < 0x4000   ? "RAM - 0000-3FFF"
                               : address < 0x8000 ? "RAM - 4000-7FFF (Screen)"
                               : address < 0xC000 ? "RAM - 8000-BFFF"
                                                  : "RAM - C000-FFFF (CP/J's screen at E000)");
  REQUIRE(domain != nullptr);
  return domain->peek(address & 0x3FFFu);
}

// The screen as 24 lines of characters, read with BASIC's own at &3D00.
std::string screen_text(host::Session& session, std::uint16_t screen) {
  auto* rom = session.core().service<emu::MemoryDomains>()->find("ROM - BASIC");
  REQUIRE(rom != nullptr);
  constexpr int kFont = 0x3D00;
  std::string out;
  for (int row = 0; row < 24; ++row) {
    for (int column = 0; column < 32; ++column) {
      char found = '?';
      for (int glyph = 0; glyph < 96 && found == '?'; ++glyph) {
        bool same = true;
        for (int y = 0; y < 8 && same; ++y) {
          const int address = screen | ((row & 0x18) << 8) | (y << 8) | ((row & 7) << 5) | column;
          same = rom->peek(static_cast<std::uint64_t>(kFont + glyph * 8 + y)) ==
                 peek(session, static_cast<std::uint16_t>(address));
        }
        if (same) {
          found = static_cast<char>(' ' + glyph);
        }
      }
      out += found;
    }
    out += '\n';
  }
  return out;
}

} // namespace

TEST_CASE("Elwro 800 Junior: the second screen, and RAM under the ROMs", "[zx][elwro]") {
  // copied to &8000 and run there: the ROMs out and the screen at &E000
  const Bytes routine = {
      0x3E, 0xA0, 0xD3, 0xF7,        // LD A,&A0 : OUT (&F7),A
      0x3E, 0x5A, 0x32, 0x34, 0x12,  // LD A,&5A : LD (&1234),A
      0x3E, 0xFF, 0x32, 0x00, 0xE0,  // LD A,&FF : LD (&E000),A
      0x3E, 0x47, 0x32, 0x00, 0xF8,  // LD A,&47 : LD (&F800),A (bright white on black)
      0x18, 0xFE,                    // JR $
  };
  Bytes program = {0xF3, 0x21, 0x0E, 0x00, 0x11, 0x00, 0x80, 0x01, static_cast<std::uint8_t>(routine.size()),
                   0x00, 0xED, 0xB0, 0x18, 0x00}; // DI : LD HL,14 : LD DE,&8000 : LD BC,length : LDIR : JR
  program[12] = 0xC3;                              // JP &8000 instead, with the routine after it
  program[13] = 0x00;
  program.push_back(0x80);
  program[2] = static_cast<std::uint8_t>(program.size());
  program.insert(program.end(), routine.begin(), routine.end());
  auto session = with_program(program);
  run(*session, 3);
  CHECK(peek(*session, 0x1234) == 0x5A);
  const auto& video = session->core().video();
  int white = 0;
  for (int y = 0; y < video.height; ++y) {
    for (const auto pixel : video.row(y)) {
      white += (pixel & kColour) == 0xFFFFFF ? 1 : 0;
    }
  }
  CHECK(white >= 8);
  CHECK(white <= 8 * 4); // (a picture may have each dot more than once)
}

TEST_CASE("Elwro 800 Junior: the Polish keys and the joystick", "[zx][elwro]") {
  const Bytes program = {
      0xF3,                                     // DI
      0x3E, 0xFF, 0xDB, 0x7F, 0x32, 0x00, 0x90, // LD A,&FF : IN A,(&7F) : LD (&9000),A
      0x3E, 0xFF, 0xDB, 0xFB, 0x32, 0x01, 0x90, // the same of port &FB
      0xDB, 0x1F, 0x32, 0x02, 0x90,             // and of the joystick's two
      0xDB, 0xDF, 0x32, 0x03, 0x90,             //
      0x18, 0xE6,                               // JR to the start
  };
  auto session = with_program(program);
  run(*session, 3, {"Key L Stroke", "Key Dir", "P1 Up"});
  CHECK((peek(*session, 0x9000) & 0xBF) == (0xBF & ~0x08));
  CHECK((peek(*session, 0x9001) & 0xBF) == (0xBF & ~0x01));
  CHECK((peek(*session, 0x9002) & 0x1F) == 0x08);
  CHECK(peek(*session, 0x9003) == peek(*session, 0x9002));
}

TEST_CASE("Elwro 800 Junior: BASIC starts and answers a typed line (local)", "[zx][elwro][local]") {
  auto session = cores::start_or_skip(zx(), elwro_sync(), local_options());
  run(*session, kBootFrames);
  const auto banner = screen_text(*session, 0x4000);
  for (const auto& keys : {std::initializer_list<const char*>{"Key P"},
                           {"Key 6"},
                           {"Key Symbol Shift", "Key B"},
                           {"Key 7"},
                           {"Key Return"}}) {
    run(*session, 4, keys);
    run(*session, 8);
  }
  run(*session, 20);
  const auto text = screen_text(*session, 0x4000);
  INFO("at the start:\n" << banner << "\nthen:\n" << text);
  CHECK(text.find("42 ") != std::string::npos); // below the banner, which stays
}

TEST_CASE("Elwro 800 Junior: CP/J starts from its disk (local)", "[zx][elwro][local]") {
  auto session = cores::start_or_skip(zx(), elwro_sync(), local_options());
  std::ifstream file(kLocal / "specnext/elwro/cpj223.dsk", std::ios::binary);
  const Bytes image{std::istreambuf_iterator<char>(file), {}};
  if (image.empty()) {
    SKIP("CP/J's disk is local only (tests/data/local/specnext/elwro)");
  }
  const auto script = host::loading_script(zx(), elwro_sync(), "cpj223.dsk", image);
  const auto slots = session->core().service<emu::MediaBay>()->slots();
  const auto disk = std::ranges::find(slots, "disk", &emu::MediaSlot::id);
  REQUIRE(disk != slots.end());
  session->insert_media(static_cast<std::size_t>(disk - slots.begin()), image, "cpj223.dsk");
  host::Typist typist(session->core(), "zxspectrum");
  typist.type(script);
  for (int i = 0; i < 1500; ++i) {
    auto input = session->make_input();
    typist.fill(input);
    session->run_frame(input);
  }
  const auto text = screen_text(*session, 0xE000);
  INFO(text);
  CHECK(text.find("CP/J wersja 2.23") != std::string::npos);
  CHECK(text.find('>') != std::string::npos); // its A is in a shape of its own
}

TEST_CASE("Elwro 800 Junior: deterministic (local)", "[zx][elwro][determinism][local]") {
  (void)cores::start_or_skip(zx(), elwro_sync(), local_options());
  const auto report = host::verify_determinism(zx(), elwro_sync(), 300, 7, local_options());
  INFO(report.check << " at frame " << report.frame << ": " << report.detail);
  CHECK(report.passed);
}
