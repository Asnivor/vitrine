// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/c65/c65.h"
#include "cores/shared/tests/local_session.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"
#include "media/create/blank.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;

const auto kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/firmware";
enum Slot : std::size_t { kInternalDisk, kSerialDisk, kCartridge, kProgram };
constexpr std::string_view kPrompt = "READY.";

using Settings = std::map<std::string, std::string>;

std::unique_ptr<host::Session> machine(const Settings& settings = {}) {
  const auto& factory = cores::c65_factory();
  static host::FirmwareManager manager(kLocal, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  emu::SettingsValues sync(factory.sync_schema());
  for (const auto& [key, value] : settings) {
    sync.set_from_string(key, value);
  }
  return cores::start_or_skip(factory, sync, options);
}

void run(host::Session& session, int frames) {
  const auto idle = session.make_input();
  for (int i = 0; i < frames; ++i) {
    session.run_frame(idle);
  }
}

void hold(host::Session& session, const std::vector<std::string>& keys, int frames) {
  auto input = session.make_input();
  for (const auto& key : keys) {
    const auto button = session.controller().find_button(key);
    INFO(key);
    REQUIRE(button.has_value());
    input.set_pressed(*button, true);
  }
  for (int i = 0; i < frames; ++i) {
    session.run_frame(input);
  }
}

void type(host::Session& session, std::string_view text) {
  const std::map<char, std::vector<std::string>> keys{
      {' ', {"Key Space"}},      {'\n', {"Key Return"}},          {'"', {"Key Left Shift", "Key 2"}},
      {',', {"Key Comma"}},      {'*', {"Key Asterisk"}},         {'+', {"Key Plus"}},
      {'=', {"Key Equal"}},      {'$', {"Key Left Shift", "Key 4"}}, {'?', {"Key Left Shift", "Key Slash"}},
      {'(', {"Key Left Shift", "Key 8"}}, {')', {"Key Left Shift", "Key 9"}}, {':', {"Key Colon"}},
  };
  for (const char c : text) {
    const auto special = keys.find(c);
    hold(session, special != keys.end() ? special->second : std::vector{std::string("Key ") + c}, 4);
    run(session, 4);
  }
}

// The screen's characters, by what the VIC shows them as.
std::string screen(host::Session& session, unsigned start, unsigned size) {
  auto& memory = *session.core().service<emu::MemoryDomains>()->main_memory();
  std::string text;
  for (unsigned i = 0; i < size; ++i) {
    const int code = memory.peek(start + i) & 0x7F;
    text += code == 0 ? '@' : code < 27 ? static_cast<char>('A' + code - 1) : code < 64 ? static_cast<char>(code) : '?';
  }
  return text;
}
std::string screen65(host::Session& session) { return screen(session, 0x800, 2000); }
std::string screen64(host::Session& session) { return screen(session, 0x400, 1000); }

template <class Screen>
bool until(host::Session& session, Screen&& text, std::string_view wanted, int frames) {
  for (int i = 0; i < frames; i += 5) {
    if (text(session).find(wanted) != std::string::npos) {
      return true;
    }
    run(session, 5);
  }
  return text(session).find(wanted) != std::string::npos;
}

bool ready(host::Session& session) { return until(session, screen65, kPrompt, 900); }

} // namespace

TEST_CASE("C65: every ROM starts BASIC 10 and answers (local)", "[c65]") {
  for (const auto* model : {"C65Ntsc", "C65Pal"}) {
    for (const auto* rom : {"911001", "911001-bobek", "910828", "910725", "910626", "910624", "910523", "910429",
                            "910111", "6ep1"}) {
      if (std::string_view(model) == "C65Pal" && std::string_view(rom) != "911001") {
        continue;
      }
      DYNAMIC_SECTION(model << " " << rom) {
        auto session = machine({{"model", model}, {"rom", rom}});
        const bool started = ready(*session);
        INFO(screen65(*session));
        const auto registers = session->core().service<emu::Debuggable>()->registers();
        INFO("PC $" << std::hex << registers.back().value);
        REQUIRE(started);
        CHECK(screen65(*session).find("BASIC 10.0") != std::string::npos);
        run(*session, 30);
        type(*session, "PRINT 1234+4321\n");
        CHECK(until(*session, screen65, " 5555 ", 60));
      }
    }
  }
}

TEST_CASE("C65: GO64, and the Commodore key at power-on, reach C64 mode (local)", "[c65]") {
  SECTION("the key") {
    auto session = machine();
    hold(*session, {"Key Commodore"}, 200);
    CHECK(until(*session, screen64, "64 BASIC V2", 200));
    run(*session, 30);
    type(*session, "PRINT 1234+4321\n");
    CHECK(until(*session, screen64, " 5555 ", 60));
  }
  SECTION("the command") {
    auto session = machine();
    REQUIRE(ready(*session));
    run(*session, 30);
    type(*session, "GO64\n");
    REQUIRE(until(*session, screen65, "SURE", 100));
    type(*session, "Y\n");
    CHECK(until(*session, screen64, "64 BASIC V2", 300));
  }
}

TEST_CASE("C65: a program saved on the built-in drive's disk comes back (local)", "[c65]") {
  auto session = machine({{"drive", "none"}});
  auto& bay = *session->core().service<emu::MediaBay>();
  bay.add(kInternalDisk, media::make_blank(*media::find_blank("1581"), {"TEST", 65}), "test.d81");
  REQUIRE(ready(*session));
  run(*session, 60);
  type(*session, "10 PRINT 1111*5\nDSAVE\"TEST\"\n");
  run(*session, 600);
  INFO(screen65(*session));
  const auto written = bay.written(kInternalDisk, 0);
  REQUIRE(written.has_value());
  CHECK(written->extension == "d81");

  auto other = machine({{"drive", "none"}});
  other->core().service<emu::MediaBay>()->add(kInternalDisk, written->image, "test.d81");
  REQUIRE(ready(*other));
  run(*other, 60);
  type(*other, "RUN\"TEST\"\n");
  const bool ran = until(*other, screen65, " 5555 ", 900);
  INFO(screen65(*other));
  CHECK(ran);
}

TEST_CASE("C65: a disk in a drive on the serial bus lists its name (local)", "[c65]") {
  for (const auto* drive : {"1541", "1581"}) {
    DYNAMIC_SECTION(drive) {
      auto session = machine({{"drive", drive}});
      const auto* blank = media::find_blank(std::string_view(drive) == "1541" ? "c64" : "1581");
      session->core().service<emu::MediaBay>()->add(kSerialDisk, media::make_blank(*blank, {"SERIAL", 65}),
                                                    std::string("test.") + std::string(blank->extension));
      REQUIRE(ready(*session));
      run(*session, 60);
      type(*session, "DIR U10\n");
      const bool listed = until(*session, screen65, "SERIAL", 900);
      INFO(screen65(*session));
      CHECK(listed);
    }
  }
}

TEST_CASE("C65: with its I/O bit the DMA controller still reaches the memory below $D000 (local)", "[c65]") {
  auto session = machine();
  REQUIRE(ready(*session));
  run(*session, 60);
  // $402F has the low digits of $D02F, the key to the VIC-III's registers: written there, they would close
  type(*session, "DMA 3,1,55,0,DEC(\"402F\"),128\nBANK 0:PRINT PEEK(DEC(\"402F\"))*101\n");
  const bool stored = until(*session, screen65, " 5555 ", 900);
  INFO(screen65(*session));
  CHECK(stored);
}

TEST_CASE("C65: a program is put into memory and run, in the mode it is for (local)", "[c65]") {
  // 10 PRINT 5555, at BASIC 2's address and at BASIC 10's
  for (const int start : {0x0801, 0x2001}) {
    DYNAMIC_SECTION(std::hex << start) {
      auto session = machine();
      const int next = start + 11;
      std::vector<std::uint8_t> file;
      for (const int byte : {start & 0xFF, start >> 8, next & 0xFF, next >> 8, 10, 0, 0x99, 0x20, 0x35, 0x35, 0x35,
                             0x35, 0, 0, 0}) {
        file.push_back(static_cast<std::uint8_t>(byte));
      }
      session->core().service<emu::MediaBay>()->add(kProgram, file, "test.prg");
      const bool ran = start == 0x0801 ? until(*session, screen64, " 5555 ", 900) : until(*session, screen65, " 5555 ", 900);
      INFO(screen64(*session));
      INFO(screen65(*session));
      CHECK(ran);
    }
  }
}

TEST_CASE("C65: a session replays exactly from a savestate (local)", "[c65]") {
  for (const auto* drive : {"1541", "1581"}) {
    DYNAMIC_SECTION(drive) {
      auto session = machine({{"drive", drive}, {"expansion", "1024"}});
      auto& bay = *session->core().service<emu::MediaBay>();
      bay.add(kInternalDisk, media::make_blank(*media::find_blank("1581"), {"TEST", 65}), "test.d81");
      REQUIRE(ready(*session));
      run(*session, 60);
      type(*session, "10 PRINT 1111*5\nDSAVE\"TEST\"\n");
      const auto state = session->save_state();
      const auto rest = [&] {
        type(*session, "GRAPHIC CLR\n");
        run(*session, 200);
        return session->digest();
      };
      const auto first = rest();
      session->load_state(state);
      CHECK(rest() == first);
    }
  }
}

TEST_CASE("C65: the keyboard on the screen has all 77 keys, each one a button", "[c65]") {
  auto session = machine();
  auto& keyboard = *session->core().service<emu::OnScreenKeyboard>();
  int keys = 0;
  for (const auto& row : keyboard.keyboard_layout()) {
    float width = row.indent;
    for (const auto& key : row.keys) {
      width += key.width;
      if (!key.control.empty()) {
        ++keys;
        INFO(key.control);
        CHECK(session->controller().find_button(key.control).has_value());
      }
    }
    CHECK(width == 16.0f);
  }
  CHECK(keys == 77);
}

TEST_CASE("C65: a field's sound is as long as its picture (local)", "[c65]") {
  for (const auto* model : {"C65Ntsc", "C65Pal"}) {
    auto session = machine({{"model", model}});
    std::size_t samples = 0;
    const auto idle = session->make_input();
    run(*session, 100); // the first field is a short one, and the ROM changes the picture's kind while it starts
    for (int i = 0; i < 200; ++i) {
      session->run_frame(idle);
      samples += session->core().audio().samples.size() / 2;
    }
    const auto rate = session->core().refresh_rate();
    const double expected = 200.0 * 48000.0 * static_cast<double>(rate.den) / static_cast<double>(rate.num);
    CHECK(static_cast<double>(samples) > expected - 60.0);
    CHECK(static_cast<double>(samples) < expected + 60.0);
  }
}
