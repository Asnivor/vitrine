// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The PC-88's bus timing against a real PC-8801FH. Crazy Unit's test programs (test-prog2_20131117: t-m1, t-rom,
// t-ram, t-gvram) count loop passes over 255 ticks of the 1/600 s clock interrupt with the text display off; the
// FH's own counts for every mode are in the package (FH/PC-8801FH.N88.txt). This runs the same machine code on
// the PC-8801MH (the FH's twin) under N88 Disk BASIC and compares. Local only: the test disk, the FH Disk BASIC
// system disk and the firmware are not in the repository (docs/pc88-accuracy.md).

#include "cores/pc88/pc88.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {
using namespace vitrine;
const auto kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
const auto kSystemDisk = kLocal / "pc88/tosec/NEC/PC-8801/Applications/NEC PC-8801FH N88 BASIC v2.3 (1986)(Microsoft)" /
                         "NEC PC-8801FH N88 BASIC v2.3 (1986)(Microsoft).d88";
const auto kTestDisk = kLocal / "pc88/ref/test-prog2_20131117/test-prog2-N88.d88";

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), {}};
}

struct Mode {
  std::string basic;
  bool fast;
  bool memory_wait;
};

class Bench {
public:
  explicit Bench(const Mode& mode) {
    const auto& factory = cores::pc88_factory();
    static host::FirmwareManager manager(kLocal / "firmware", {});
    host::SessionOptions options;
    options.firmware = manager.provider(factory.firmware());
    emu::SettingsValues sync(factory.sync_schema());
    sync.set("model", std::string("pc8801mh"));
    sync.set("basic", mode.basic);
    sync.set("fast", mode.fast);
    sync.set("memory_wait", mode.memory_wait);
    session_ = std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
    session_->insert_media(1, read_file(kSystemDisk), "system.d88");
    session_->insert_media(2, read_file(kTestDisk), "test.d88");
    run(1200); // the standard modes boot more slowly
    line("1"); // How many files(0-15)?
    run(300);
    line("CLEAR,&HB9FF");
    line("BLOAD\"2:test.bin\"");
    run(600);
    // test.bin's GET_ROM_VER starts with DI.
    loaded_ = session_->core().service<emu::MemoryDomains>()->find("System Bus")->peek(0xBB30) == 0xF3;
  }
  bool loaded() const { return loaded_; }
  std::string screen() const {
    std::string text;
    for (const char* name : {"System Bus", "VRAM"}) {
      auto* domain = session_->core().service<emu::MemoryDomains>()->find(name);
      const int base = std::string(name) == "VRAM" ? 0x3C8 : 0xF3C8;
      for (int row = 0; row < 25; ++row) {
        for (int column = 0; column < 80; ++column) {
          const int code = domain->peek(base + row * 120 + column);
          text += code >= 32 && code < 127 ? static_cast<char>(code) : ' ';
        }
        text += '\n';
      }
    }
    return text;
  }

  // Types a direct statement and runs it.
  void line(const std::string& text, int frames = 30) {
    for (char key : text) {
      switch (key) {
      case '"':
        press("2", true);
        break;
      case '&':
        press("6", true);
        break;
      case '(':
        press("8", true);
        break;
      case ')':
        press("9", true);
        break;
      case '=':
        press("-", true);
        break;
      case ' ':
        press("SPACE");
        break;
      default:
        // Letters type lower case without CAPS; BASIC takes keywords in either case.
        press(std::string(1, static_cast<char>(std::toupper(static_cast<unsigned char>(key)))));
        break;
      }
    }
    press("RETURN");
    run(frames);
  }

  // Calls a USR routine of test.bin, waits for it and returns the counts it stores at BFF0.
  std::vector<int> usr(const std::string& statement, int results) {
    line("OUT 81,0:" + statement, 150);
    std::vector<int> counts;
    auto* bus = session_->core().service<emu::MemoryDomains>()->find("System Bus");
    const int base = results == 2 ? 0xBFF0 : 0xBFF4;
    for (int i = 0; i < results; ++i) {
      counts.push_back(bus->peek(base + 2 * i) | (bus->peek(base + 2 * i + 1) << 8));
    }
    line("WIDTH 80,25");
    return counts;
  }

private:
  void run(int frames) {
    const auto input = session_->make_input();
    for (int frame = 0; frame < frames; ++frame) {
      session_->run_frame(input, {false, false});
    }
  }
  void press(const std::string& key, bool shift = false) {
    auto input = session_->make_input();
    if (shift) {
      input.set_pressed(session_->controller().find_button("Key SHIFT").value(), true);
      for (int frame = 0; frame < 4; ++frame) {
        session_->run_frame(input, {false, false});
      }
    }
    input.set_pressed(session_->controller().find_button("Key " + key).value(), true);
    for (int frame = 0; frame < 6; ++frame) {
      session_->run_frame(input, {false, false});
    }
    run(6);
  }
  std::unique_ptr<host::Session> session_;
  bool loaded_ = false;
};

// Within 2% of the FH's count (or the given percentage).
void check_count(const char* what, int measured, int expected, int percent = 2) {
  INFO(what << ": " << measured << " (FH " << expected << ")");
  CHECK(std::abs(measured - expected) * 100 <= expected * percent);
}

bool have_media() { return std::filesystem::exists(kSystemDisk) && std::filesystem::exists(kTestDisk); }
} // namespace

// FH/PC-8801FH.N88.txt, 15 kHz: M1 test (two loops), ROM test (ROM, RAM), GVRAM test with the colour screen and
// the graphics displayed (SCREEN 0,0) and hidden (SCREEN 0,2), blue plane read and write; then t-gvram2's
// display-period read and write counts with the graphics displayed. In V1S without the high-speed bit the core
// charges an average for an access the hardware schedules, so its whole-frame counts are held to 5% and its
// display-period ones (which the average is fitted to most closely) to 3% (8 MHz: 185 against 181).
struct Expected {
  Mode mode;
  int m1a, m1b, rom, ram, gvram_read, gvram_write, hidden_read, hidden_write, display_read, display_write;
};

// One test case a mode, so that they can run side by side: each boots Disk BASIC and measures for minutes.
void check_memory_waits(const Expected& row) {
  if (!have_media()) {
    SKIP("Missing the FH Disk BASIC disk or Crazy Unit's test disk in tests/data/local");
  }
  Bench bench(row.mode);
  INFO(bench.screen());
  REQUIRE(bench.loaded());
  const auto m1 = bench.usr("DEF USR1=&HBBE0:W=USR1(0)", 2);
  check_count("M1 loop 1", m1[0], row.m1a);
  check_count("M1 loop 2", m1[1], row.m1b);
  const auto rom = bench.usr("DEF USR2=&HBC40:W=USR2(0)", 2);
  check_count("ROM", rom[0], row.rom);
  check_count("RAM", rom[1], row.ram);
  if (row.gvram_read != 0) {
    bench.line("SCREEN 0,0");
    const auto shown = bench.usr("DEF USR5=&HBE60:W=USR5(0)", 2);
    const int averaged = row.mode.basic == "v1s" ? 5 : 2;
    check_count("GVRAM read, displayed", shown[0], row.gvram_read, averaged);
    check_count("GVRAM write, displayed", shown[1], row.gvram_write, averaged);
    if (row.display_read != 0) {
      const auto display = bench.usr("DEF USR6=&HBEF0:W=USR6(0)", 4);
      const int display_percent = row.mode.basic == "v1s" ? 3 : 2;
      check_count("GVRAM read, display period", display[0], row.display_read, display_percent);
      check_count("GVRAM write, display period", display[2], row.display_write, display_percent);
    }
    bench.line("SCREEN 0,2");
    const auto hidden = bench.usr("DEF USR5=&HBE60:W=USR5(0)", 2);
    check_count("GVRAM read, hidden", hidden[0], row.hidden_read);
    check_count("GVRAM write, hidden", hidden[1], row.hidden_write);
  }
}

TEST_CASE("PC-88 memory waits match a PC-8801FH: V2, 4 MHz, wait off (local)", "[pc88][pc88timing]") {
  check_memory_waits(
      {{"v2", false, false}, 0x4CB6, 0x4CB6, 0x3503, 0x3503, 0x3001, 0x300F, 0x3503, 0x3503, 0x0249, 0x0249});
}

TEST_CASE("PC-88 memory waits match a PC-8801FH: V1H, 4 MHz, wait off (local)", "[pc88][pc88timing]") {
  check_memory_waits(
      {{"v1h", false, false}, 0x4CB6, 0x4CB6, 0x3503, 0x3503, 0x3001, 0x300F, 0x3503, 0x3503, 0x0249, 0x0249});
}

TEST_CASE("PC-88 memory waits match a PC-8801FH: V1S, 4 MHz, wait off (local)", "[pc88][pc88timing]") {
  check_memory_waits(
      {{"v1s", false, false}, 0x4486, 0x431C, 0x2D86, 0x2D86, 0x0FCD, 0x101D, 0x2D86, 0x2D86, 0x006A, 0x006A});
}

TEST_CASE("PC-88 memory waits match a PC-8801FH: V2, 4 MHz, wait on (local)", "[pc88][pc88timing]") {
  check_memory_waits(
      {{"v2", false, true}, 0x3CB8, 0x3CB7, 0x29EA, 0x29EA, 0x2835, 0x28AD, 0x29EA, 0x2C32, 0x01F7, 0x01F8});
}

TEST_CASE("PC-88 memory waits match a PC-8801FH: V2, 8 MHz, wait off (local)", "[pc88][pc88timing]") {
  check_memory_waits(
      {{"v2", true, false}, 0x7A9D, 0x7A9D, 0x54A5, 0x54A5, 0x477B, 0x4782, 0x4CBC, 0x4CBC, 0x0380, 0x0381});
}

TEST_CASE("PC-88 memory waits match a PC-8801FH: V2, 8 MHz, wait on (local)", "[pc88][pc88timing]") {
  check_memory_waits(
      {{"v2", true, true}, 0x657F, 0x657F, 0x4604, 0x4604, 0x3EFA, 0x3EE4, 0x4325, 0x4325, 0x031E, 0x031E});
}

TEST_CASE("PC-88 memory waits match a PC-8801FH: V1S, 8 MHz, wait off (local)", "[pc88][pc88timing]") {
  check_memory_waits(
      {{"v1s", true, false}, 0x7AA2, 0x7AA2, 0x54A8, 0x54A8, 0x1B3A, 0x1B99, 0x4CBC, 0x4CBC, 0x00B5, 0x00B5});
}

TEST_CASE("PC-88 frames follow the uPD3301 at the FH's measured rates (local)", "[pc88][pc88frames]") {
  // Crazy Unit counted VRTC against the 1/600 s timer on a PC-8801FH: 62.422 Hz (15 kHz, 25 rows), 61.462 Hz
  // (15 kHz, 20 rows), 55.416 Hz (24 kHz, 25 rows), 56.424 Hz (24 kHz, 20 rows), whatever the BASIC mode.
  struct Rate {
    bool high;
    bool rows20;
    double hz;
  };
  for (const Rate rate :
       {Rate{false, false, 62.422}, Rate{false, true, 61.462}, Rate{true, false, 55.416}, Rate{true, true, 56.424}}) {
    DYNAMIC_SECTION((rate.high ? "24 kHz" : "15 kHz") << (rate.rows20 ? " 20 rows" : " 25 rows")) {
      const auto& factory = cores::pc88_factory();
      static host::FirmwareManager manager(kLocal / "firmware", {});
      host::SessionOptions options;
      options.firmware = manager.provider(factory.firmware());
      if (!options.firmware("pc88.pc8801mk2sr.n88") || !options.firmware("pc88.font")) {
        SKIP("Missing local PC-8801mkII SR firmware");
      }
      emu::SettingsValues sync(factory.sync_schema());
      sync.set("model", std::string("pc8801mk2sr"));
      sync.set("high", rate.high);
      sync.set("rows20", rate.rows20);
      host::Session session(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
      const auto input = session.make_input();
      for (int frame = 0; frame < 300; ++frame) {
        session.run_frame(input, {false, false});
      }
      std::uint64_t cycles = 0;
      for (int frame = 0; frame < 120; ++frame) {
        cycles += session.run_frame(input, {false, false}).cycles;
      }
      const double hz = 3'993'600.0 * 120 / static_cast<double>(cycles);
      INFO("frame rate " << hz << " Hz (FH " << rate.hz << " Hz)");
      CHECK(std::abs(hz - rate.hz) < 0.01);
    }
  }
}
