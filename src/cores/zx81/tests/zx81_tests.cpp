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

void press_tape_control(host::Session& session, std::string_view name) {
  auto input = session.make_input();
  const auto button = session.controller().find_button(name);
  REQUIRE(button.has_value());
  input.set_pressed(*button, true);
  for (int i = 0; i < 3; ++i) {
    session.run_frame(input);
  }
  input.clear();
  for (int i = 0; i < 3; ++i) {
    session.run_frame(input);
  }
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
          Rational{3'250'000, 207u * (model == std::string_view("zx81") ? 310u : 262u)});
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
  run(*session, 16);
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

TEST_CASE("ZX81: an accelerated tape loads the same memory, and sooner (local)", "[zx81][local]") {
  const auto path = kLocal / "zx81/games/10 Division Sums (19xx)(-).p";
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    SKIP("Local TOSEC ZX81 game is missing");
  }
  const std::vector<std::uint8_t> program{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  std::array<int, 2> frames{};
  for (const bool accelerate : {false, true}) {
    CAPTURE(accelerate);
    auto session = boot("zx81", false, accelerate);
    ready(*session);
    session->core().service<emu::MediaBay>()->insert(0, program, path.filename().string());
    key(*session, "Key J");
    key(*session, "Key P", true);
    key(*session, "Key P", true);
    key(*session, "Key NewLine");
    const auto* deck = session->core().service<emu::TapeDeckStatus>();
    int& count = frames[accelerate ? 1 : 0];
    for (; count < 6000 && (count < 20 || deck->playing()); ++count) {
      run(*session, 1);
    }
    // The program and its variables lie where the file has them, from VERSN (4009) on. The system variables before
    // D_FILE's picture change as BASIC goes on.
    constexpr std::size_t kProgram = 0x407D - 0x4009;
    const std::size_t end = static_cast<std::size_t>(program[3] | (program[4] << 8)) - 0x4009; // D_FILE
    std::size_t same = kProgram;
    while (same < end && bus(*session).peek(0x4009 + same) == program[same]) {
      ++same;
    }
    CHECK(same == end);
  }
  INFO("frames " << frames[0] << " and " << frames[1]);
  CHECK(frames[1] * 3 < frames[0]);
}

TEST_CASE("ZX81 SAVE records a BASIC program and LOAD reads it on a fresh machine (local)", "[zx81][local]") {
  auto source = boot();
  ready(*source);

  auto* deck = source->core().service<emu::TapeDeckStatus>();
  auto* bay = source->core().service<emu::MediaBay>();
  REQUIRE(deck != nullptr);
  REQUIRE(bay != nullptr);
  const auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  source->insert_media(deck->media_slot(), blank->image, "blank.csw");

  press_tape_control(*source, "Record Tape");
  CHECK(deck->tape_recording());

  key(*source, "Key 1");
  key(*source, "Key 0");
  key(*source, "Key P");
  key(*source, "Key 6");
  key(*source, "Key B", true);
  key(*source, "Key 7");
  key(*source, "Key NewLine");
  run(*source, 100);

  key(*source, "Key S");
  key(*source, "Key P", true);
  key(*source, "Key T");
  key(*source, "Key P", true);
  key(*source, "Key NewLine");

  // The ROM's SAVE takes about 5 s of silence and then roughly 3 ms a bit: a one-line program with the
  // 16K machine's full display file takes about 30 s. The display comes back with the report when it ends.
  run(*source, 50);
  for (int i = 0; i < 400 && !display_contains(*source, 0x1C); ++i) {
    run(*source, 10);
  }
  CHECK(display_contains(*source, 0x1C));  // "0/0", the report
  press_tape_control(*source, "Stop Tape");
  CHECK_FALSE(deck->tape_recording());

  const auto recorded = bay->written(deck->media_slot(), 0);
  REQUIRE(recorded.has_value());
  CHECK(recorded->extension == "csw");
  CHECK_FALSE(recorded->image.empty());

  auto target = boot();
  ready(*target);
  target->insert_media(deck->media_slot(), recorded->image, "T.csw");
  auto* target_deck = target->core().service<emu::TapeDeckStatus>();
  REQUIRE(target_deck != nullptr);

  key(*target, "Key J");
  key(*target, "Key P", true);
  key(*target, "Key T");
  key(*target, "Key P", true);
  key(*target, "Key NewLine");
  press_tape_control(*target, "Play Tape");

  int frames = 0;
  while (frames < 4500 && target_deck->playing()) {
    run(*target, 10);
    frames += 10;
  }
  run(*target, 100);
  CHECK_FALSE(target_deck->playing());
  CHECK(word(bus(*target), 0x400C) > 0x407D);  // D_FILE moved up: the program is in

  key(*target, "Key R");
  key(*target, "Key NewLine");
  for (int i = 0; i < 500 && !display_contains(*target, 0x20); ++i) {
    run(*target, 1);
  }
  run(*target, 6);
  INFO(ink(*target));
  CHECK(display_contains(*target, 0x20)); // digit 4
  CHECK(display_contains(*target, 0x1E)); // digit 2
}
