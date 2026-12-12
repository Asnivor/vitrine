// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iterator>

using namespace vitrine;

namespace {

const auto kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

std::unique_ptr<host::Session> boot(std::string_view model = "zx81", bool flash = false, bool accelerate = true,
                                    std::string_view ram = "auto") {
  const auto* factory = cores::find_core("zx81");
  REQUIRE(factory);
  static host::FirmwareManager firmware(kLocal / "firmware", {});
  const auto declarations = factory->firmware();
  if (!firmware.resolve(declarations[model == "ts1500" ? 1 : 0]).found()) {
    SKIP("Local ZX81 firmware is missing");
  }
  host::SessionOptions options;
  options.firmware = firmware.provider(declarations);
  emu::SettingsValues sync(factory->sync_schema());
  sync.set("model", std::string(model));
  sync.set("ram", std::string(ram));
  sync.set("flash_load", flash);
  sync.set("accelerate", accelerate);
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
  run(session, 5);
}

emu::MemoryDomain& bus(host::Session& session) {
  return *session.core().service<emu::MemoryDomains>()->find("System Bus");
}

std::uint16_t word(emu::MemoryDomain& memory, int address) {
  return memory.peek(address) | (memory.peek(address + 1) << 8);
}

bool display_contains(host::Session& session, std::uint8_t code) {
  auto& memory = bus(session);
  const int start = word(memory, 0x400C);
  const int end = word(memory, 0x4010);
  for (int address = start + 1; start >= 0x407D && address < end && address <= start + 24 * 33; ++address) {
    if (memory.peek(address) == code) {
      return true;
    }
  }
  return false;
}

int ink(host::Session& session) {
  const auto video = session.core().video();
  int total = 0;
  for (int y = 0; y < video.height; ++y) {
    total += static_cast<int>(std::ranges::count(video.row(y), 0xFF000000u));
  }
  return total;
}

bool rendered_glyph(host::Session& session, std::uint8_t code) {
  const auto video = session.core().video();
  auto& memory = bus(session);
  std::array<std::uint8_t, 8> glyph{};
  for (int y = 0; y < 8; ++y) {
    glyph[y] = memory.peek(0x1E00 + (code & 63) * 8 + y) ^ ((code & 0x80) ? 0xFF : 0);
  }
  for (int top = 0; top <= video.height - 8; ++top) {
    for (int left = 0; left <= video.width - 8; ++left) {
      bool match = true;
      for (int y = 0; y < 8 && match; ++y) {
        for (int x = 0; x < 8 && match; ++x) {
          const auto color = (glyph[y] & (0x80 >> x)) ? 0xFF000000u : 0xFFFFFFFFu;
          match = video.row(top + y)[left + x] == color;
        }
      }
      if (match) {
        return true;
      }
    }
  }
  return false;
}

void print_four(host::Session& session) {
  key(session, "Key P");
  key(session, "Key 2");
  key(session, "Key K", true);
  key(session, "Key 2");
  key(session, "Key NewLine");
}

void ready(host::Session& session) {
  for (int i = 0; i < 500 && !display_contains(session, 0xB0); ++i) {
    run(session, 1);
  }
  run(session, 6);
}

} // namespace

TEST_CASE("ZX81 models boot to K and run BASIC (local)", "[zx81][local]") {
  for (const auto model : {"zx81", "ts1000", "ts1500"}) {
    CAPTURE(model);
    auto session = boot(model);
    ready(*session);
    CHECK_FALSE(session->core().counters().is_lag);
    CHECK(display_contains(*session, 0xB0)); // inverse K
    CHECK(rendered_glyph(*session, 0xB0));
    CHECK(session->core().refresh_rate() ==
          Rational{3'250'000, 207u * (model == std::string_view("zx81") ? 312u : 262u)});
    print_four(*session);
    run(*session, 100);
    CHECK(display_contains(*session, 0x20)); // digit 4
    CHECK(rendered_glyph(*session, 0x20));
  }
}

TEST_CASE("ZX81 FAST displays input and SLOW resumes after FAST BASIC (local)", "[zx81][local]") {
  auto session = boot();
  ready(*session);
  key(*session, "Key F", true);
  key(*session, "Key NewLine");
  run(*session, 12);
  CHECK((bus(*session).peek(0x403B) & 0x80) == 0);
  print_four(*session);
  run(*session, 80);
  CHECK(display_contains(*session, 0x20));
  CHECK(ink(*session) > 0);
  key(*session, "Key D", true);
  key(*session, "Key NewLine");
  run(*session, 80);
  CHECK((bus(*session).peek(0x403B) & 0x80) != 0);
  CHECK(ink(*session) > 0);
}

TEST_CASE("ZX81 RAM expansions boot and keep their extra pages (local)", "[zx81][local]") {
  for (const auto size : {"32", "48"}) {
    CAPTURE(size);
    auto session = boot("zx81", false, true, size);
    ready(*session);
    CHECK(rendered_glyph(*session, 0xB0));
    auto& memory = bus(*session);
    memory.poke(0x8000, 0xA5);
    CHECK(memory.peek(0x8000) == 0xA5);
    memory.poke(0xC000, 0x5A);
    CHECK(memory.peek(0xC000) == 0x5A);
    CHECK((memory.peek(0x4000) == 0x5A) == (size == std::string_view("32")));
  }
}

TEST_CASE("ZX81 deterministic state replays CPU and ULA (local)", "[zx81][local]") {
  auto first = boot("zx81", false, true, "1");
  auto second = boot("zx81", false, true, "1");
  run(*first, 70);
  CHECK(display_contains(*first, 0xB0));
  const auto state = first->save_state();
  print_four(*first);
  run(*second, 70);
  print_four(*second);
  CHECK(first->digest() == second->digest());
  second->load_state(state);
  print_four(*second);
  CHECK(first->digest() == second->digest());
}

TEST_CASE("ZX81 LOAD reads and runs a TOSEC program (local)", "[zx81][local]") {
  const auto path = kLocal / "zx81/games/10 Division Sums (19xx)(-).p";
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    SKIP("Local TOSEC ZX81 game is missing");
  }
  const std::vector<std::uint8_t> program{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  for (const bool flash : {false, true}) {
    CAPTURE(flash);
    auto session = boot("zx81", flash, false);
    ready(*session);
    session->core().service<emu::MediaBay>()->insert(0, program, path.filename().string());
    key(*session, "Key J");
    key(*session, "Key P", true);
    key(*session, "Key P", true);
    key(*session, "Key NewLine");
    const auto* deck = session->core().service<emu::TapeDeckStatus>();
    if (!flash) {
      for (int i = 0; i < 100 && !deck->playing(); ++i) {
        run(*session, 1);
      }
      CHECK(deck->playing());
      run(*session, 120);
      CHECK(ink(*session) == 0);
      const auto state = session->save_state();
      run(*session, 8);
      const auto digest = session->digest();
      session->load_state(state);
      run(*session, 8);
      CHECK(session->digest() == digest);
    }
    for (int i = 0; i < (flash ? 10 : 4500) && deck->playing(); ++i) {
      run(*session, 1);
    }
    run(*session, 100);
    CHECK_FALSE(deck->playing());
    CHECK(word(bus(*session), 0x400C) > 0x4800);
    // This tape was saved without auto-run. RUN prints the inverse title.
    key(*session, "Key R");
    key(*session, "Key NewLine");
    for (int i = 0; i < 500 && !display_contains(*session, 0xBB); ++i) {
      run(*session, 1);
    }
    run(*session, 6);
    CHECK(display_contains(*session, 0xBB)); // inverse V in "DIVISION"
    CHECK(rendered_glyph(*session, 0xBB));
  }
}
