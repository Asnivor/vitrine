// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The TRS-80 core: every model boots to BASIC (local firmware); a typed line runs; a run is
// deterministic and a savestate halfway replays it; the cassette, /CMD and disk media load.

#include "cores/registry.h"
#include "cores/trs80/keyboard.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"
#include "media/edit/edit.h"
#include "media/medium/medium.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
const std::filesystem::path kShipped = std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware";

std::unique_ptr<host::Session> boot(const std::string& model,
                                    std::initializer_list<std::pair<const char*, const char*>> settings = {}) {
  const auto* f = cores::find_core("trs80");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw(kLocal / "firmware", kShipped);
  host::SessionOptions o;
  auto provider = fw.provider(f->firmware());
  const char* needed = model == "ModelIII" ? "trs80.m3a" : model == "LevelI" ? "trs80.level1" : "trs80.l2a";
  if (!provider(needed)) {
    SKIP("the local TRS-80 firmware is absent (" << needed << ")");
  }
  o.firmware = provider;
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", model);
  for (const auto& [k, v] : settings) {
    sync.set_from_string(k, v);
  }
  return std::make_unique<host::Session>(*f, sync, emu::SettingsValues(f->settings_schema()), o);
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

emu::MemoryDomain* domain(host::Session& s, std::string_view name) {
  for (auto* d : s.core().service<emu::MemoryDomains>()->domains()) {
    if (d->name() == name) {
      return d;
    }
  }
  return nullptr;
}

std::string screen_text(host::Session& s) {
  auto* vram = domain(s, "Video RAM");
  REQUIRE(vram != nullptr);
  std::string out;
  for (int row = 0; row < 16; ++row) {
    for (int col = 0; col < 64; ++col) {
      const auto c = vram->peek(static_cast<std::uint64_t>(row * 64 + col));
      out += c >= 0x20 && c < 0x7F ? static_cast<char>(c) : ' ';
    }
  }
  return out;
}

// The screen's text as the machine shows it (the Model I stores codes 0-31 for characters 64-95).
std::string screen_chars(host::Session& s) {
  auto* vram = domain(s, "Video RAM");
  REQUIRE(vram != nullptr);
  std::string out;
  for (int row = 0; row < 16; ++row) {
    for (int col = 0; col < 64; ++col) {
      auto c = vram->peek(static_cast<std::uint64_t>(row * 64 + col));
      if (c < 0x20) {
        c = static_cast<std::uint8_t>(c + 0x40);
      }
      out += c >= 0x20 && c < 0x7F ? static_cast<char>(c) : ' ';
    }
  }
  return out;
}

// The BASIC line the recorded program holds, tokenised: line number 10, PRINT (token &B2), " 42".
bool program_in_ram(host::Session& s) {
  auto* bus = domain(s, "System Bus");
  REQUIRE(bus != nullptr);
  constexpr std::uint8_t kProgram[] = {0x0A, 0x00, 0xB2, 0x20, 0x34, 0x32};
  for (std::uint64_t a = 0x4000; a + sizeof(kProgram) <= 0x10000; ++a) {
    bool match = true;
    for (std::size_t i = 0; i < sizeof(kProgram); ++i) {
      if (bus->peek(a + i) != kProgram[i]) {
        match = false;
        break;
      }
    }
    if (match) {
      return true;
    }
  }
  return false;
}

void press(host::Session& s, std::initializer_list<std::string> names, int frames = 8) {
  auto in = s.make_input();
  for (const auto& n : names) {
    const auto b = s.controller().find_button(n);
    REQUIRE(b.has_value());
    in.set_pressed(*b, true);
  }
  for (int i = 0; i < frames; ++i) {
    s.run_frame(in);
  }
  run(s, 3);
}

void type(host::Session& s, const std::string& text) {
  for (const char c : text) {
    switch (c) {
    case '\n':
      press(s, {"Key Enter"});
      break;
    case ' ':
      press(s, {"Key Space"});
      break;
    case '*':
      press(s, {"Key Shift", "Key Colon"});
      break;
    case ':':
      press(s, {"Key Colon"});
      break;
    case '/':
      press(s, {"Key Slash"});
      break;
    case '"':
      press(s, {"Key Shift", "Key 2"}); // (Shift+7 is the apostrophe)
      break;
    case '(':
      press(s, {"Key Shift", "Key 8"});
      break;
    case ')':
      press(s, {"Key Shift", "Key 9"});
      break;
    case '+':
      press(s, {"Key Shift", "Key Semicolon"});
      break;
    case ',':
      press(s, {"Key Comma"});
      break;
    case '-':
      press(s, {"Key Minus"});
      break;
    default:
      press(s, {std::string("Key ") + c});
      break;
    }
  }
}

// Runs until BASIC is at READY: the Model III's Cass?/Memory Size? prompts and the Model I's
// Memory Size? are answered with ENTER (the Model III's BREAK at power-on reaches Cass?).
void to_basic(host::Session& s, bool break_at_power = false) {
  if (break_at_power) {
    // BREAK at power-on takes the Model III straight to the cassette prompt (and past the disk).
    auto in = s.make_input();
    const auto break_button = s.controller().find_button("Key Break");
    REQUIRE(break_button.has_value());
    in.set_pressed(*break_button, true);
    for (int i = 0; i < 30; ++i) {
      s.run_frame(in);
    }
  }
  std::vector<std::string> answered;
  for (int frame = 0; frame < 1200; ++frame) {
    run(s, 1);
    const auto text = screen_chars(s);
    if (text.find("READY") != std::string::npos) {
      return;
    }
    const char* prompt = text.find("MEMORY SIZE?") != std::string::npos ? "Memory Size?"
                         : text.find("Memory Size?") != std::string::npos ? "Memory Size?"
                         : text.find("Cass?") != std::string::npos        ? "Cass?"
                         : text.find("Diskette?") != std::string::npos   ? "Diskette?"
                                                                         : nullptr;
    if (prompt != nullptr && std::find(answered.begin(), answered.end(), prompt) == answered.end()) {
      answered.emplace_back(prompt);
      press(s, {"Key Enter"}, 3);
    }
  }
  FAIL("BASIC did not reach READY");
}

int non_backdrop(host::Session& s) {
  const auto v = s.core().video();
  const auto backdrop = v.row(0)[0];
  int n = 0;
  for (int y = 0; y < v.height; ++y) {
    for (const auto p : v.row(y)) {
      n += p != backdrop;
    }
  }
  return n;
}

} // namespace

TEST_CASE("TRS-80: every model boots to BASIC and answers a typed line (local)", "[trs80][local]") {
  for (const char* model : {"LevelI", "LevelII", "ModelIII"}) {
    INFO(model);
    auto s = boot(model);
    to_basic(*s, std::string(model) == "ModelIII");
    CHECK(screen_chars(*s).find("READY") != std::string::npos);
    type(*s, "PRINT 6*7\n");
    run(*s, 30);
    CHECK(screen_chars(*s).find("42") != std::string::npos);
  }
}

TEST_CASE("TRS-80: the frame rate is 60 Hz (local)", "[trs80][local]") {
  auto s = boot("LevelII");
  const auto r = s->core().refresh_rate();
  const double hz = static_cast<double>(r.num) / static_cast<double>(r.den);
  CHECK(hz > 59.9);
  CHECK(hz < 60.1);
}

TEST_CASE("TRS-80: a run is deterministic and a savestate halfway replays it (local)", "[trs80][local]") {
  auto a = boot("LevelII");
  run(*a, 60);
  const auto state = a->save_state();
  run(*a, 60);
  const auto expected = a->digest();

  auto b = boot("LevelII");
  run(*b, 120);
  CHECK(b->digest() == expected);

  auto c = boot("LevelII");
  c->load_state(state);
  run(*c, 60);
  CHECK(c->digest() == expected);
}

TEST_CASE("TRS-80: a savestate round-trips on every model (local)", "[trs80][local]") {
  for (const char* model : {"LevelI", "LevelII", "ModelIII"}) {
    INFO(model);
    auto s = boot(model, {{"expansion_interface", "true"}, {"disk_drives", "1"}});
    run(*s, 45);
    const auto state = s->save_state();
    s->load_state(state);
    CHECK(s->save_state() == state);
    run(*s, 45);
    const auto digest = s->digest();
    auto t = boot(model, {{"expansion_interface", "true"}, {"disk_drives", "1"}});
    t->load_state(state);
    run(*t, 45);
    CHECK(t->digest() == digest);
  }
}

TEST_CASE("TRS-80: the keyboard's keys are all controller buttons, and the on-screen keyboard has them (local)",
          "[trs80][local]") {
  auto s = boot("ModelIII");
  for (const auto& k : cores::trs80::keys()) {
    CHECK(s->controller().find_button(k.control).has_value());
  }
  const auto rows = s->core().service<emu::OnScreenKeyboard>()->keyboard_layout();
  CHECK(rows.size() == 5);  // the four staggered rows and the space bar, the keypad beside them
  CHECK(s->core().service<emu::OnScreenKeyboard>()->keyboard_style().shape == "trs80");
  for (const auto& row : rows) {
    for (const auto& key : row.keys) {
      if (!key.control.empty()) {
        CHECK(s->controller().find_button(key.control).has_value());
      }
    }
  }
}

TEST_CASE("TRS-80: the speaker fed from the cassette port makes sound (local)", "[trs80][local]") {
  auto s = boot("LevelII");
  to_basic(*s);
  auto* ram = domain(*s, "RAM");
  // LD A,1 : OUT (&FF),A : LD A,0 : OUT (&FF),A : JR -10 (a square wave on the cassette output)
  const std::uint8_t program[] = {0x3E, 0x01, 0xD3, 0xFF, 0x3E, 0x00, 0xD3, 0xFF, 0x18, 0xF6};
  for (std::size_t i = 0; i < std::size(program); ++i) {
    ram->poke(0x1000 + i, program[i]);
  }
  auto* dbg = s->core().service<emu::Debuggable>();
  REQUIRE(dbg->set_register("PC", 0x5000));
  int peak = 0;
  for (int frame = 0; frame < 20; ++frame) {
    run(*s, 1);
    for (const auto sample : s->core().audio().samples) {
      peak = std::max(peak, std::abs(static_cast<int>(sample)));
    }
  }
  CHECK(peak > 500);
}

TEST_CASE("TRS-80: CLOAD loads a BASIC tape, accelerated as in real time (local)", "[trs80][local]") {
  const auto read_file = [](const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    return std::vector<std::uint8_t>{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  };
  const auto path = kLocal / "trs80/tosec/CLOAD Magazine Cover Issue 79-06 (1979)(CLOAD Magazine)[CAS]/cld7906c.cas";
  if (!std::filesystem::exists(path)) {
    SKIP("no local .cas tapes");
  }
  std::uint64_t hashes[2] = {};
  int loaded_at[2] = {};
  int index = 0;
  for (const char* accel : {"true", "false"}) {
    auto s = boot("LevelII", {{"accelerate_loaders", accel}});
    to_basic(*s);
    s->insert_media(0, read_file(path), "cld7906c.cas");
    type(*s, "CLOAD\n");
    auto* deck = s->core().service<emu::TapeDeckStatus>();
    bool started = false;
    for (int frame = 0; frame < 4000; ++frame) {
      run(*s, 1);
      if (deck->playing()) {
        started = true;
      }
      if (started && !deck->playing()) {
        loaded_at[index] = frame;
        break;
      }
    }
    REQUIRE(started);
    run(*s, 120);
    auto* ram = domain(*s, "RAM");
    for (std::uint64_t a = 0; a < 0x4000; ++a) {
      hashes[index] = (hashes[index] ^ ram->peek(a)) * 1099511628211ull;
    }
    type(*s, "LIST\n");
    run(*s, 60);
    CHECK(screen_chars(*s).find("THE AUDIBLE MAGAZINE") != std::string::npos);
    ++index;
  }
  CHECK(hashes[0] == hashes[1]);
  CHECK(loaded_at[0] > 0);
  CHECK(loaded_at[0] < loaded_at[1]);  // the loader's passes moved out of the way
}

// The recording (two-level where the machine's output has three) loads back on a fresh machine with a plain
// CLOAD, finds the file by name with CLOAD"T" and runs it, and skips it for a name that is not on the tape.
TEST_CASE("TRS-80: a BASIC SAVE to a blank tape loads back on a fresh machine (local)", "[trs80][local]") {
  for (const char* model : {"LevelII", "ModelIII"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model, {{"accelerate_loaders", "false"}, {"auto_tape", "false"}, {"disk_drives", "None"}});
      to_basic(*session, std::string(model) == "ModelIII");
      type(*session, "10 PRINT 42\n");
      run(*session, 120);

      auto* deck = session->core().service<emu::TapeDeckStatus>();
      REQUIRE(deck != nullptr);
      const auto blank = deck->blank_tape();
      REQUIRE(blank.has_value());
      session->insert_media(0, blank->image, "blank." + blank->extension);

      press(*session, {"Record Tape"});
      type(*session, "CSAVE\"T\"\n");

      bool save_started = false;
      for (int frame = 0; frame < 5000; ++frame) {
        run(*session, 1);
        if (deck->tape_recording()) {
          save_started = true;
        }
        const auto text = screen_chars(*session);
        if (text.find("Cass") != std::string::npos) {
          press(*session, {"Key Enter"});
        }
        if (save_started && !deck->tape_recording()) {
          break;
        }
      }
      REQUIRE(save_started);
      press(*session, {"Stop Tape"});

      auto* bay = session->core().service<emu::MediaBay>();
      REQUIRE(bay != nullptr);
      const auto written = bay->written(0, 0);
      REQUIRE(written.has_value());
      struct Attempt {
        const char* command;
        bool expect_load;
      };
      for (const auto attempt : {Attempt{"CLOAD", true}, Attempt{"CLOAD\"T\"", true},
                                 Attempt{"CLOAD\"X\"", false}}) {
        INFO(attempt.command);
        auto fresh =
            boot(model, {{"accelerate_loaders", "false"}, {"auto_tape", "false"}, {"disk_drives", "None"}});
        to_basic(*fresh, std::string(model) == "ModelIII");
        fresh->insert_media(0, written->image, "saved." + written->extension);
        CHECK_FALSE(program_in_ram(*fresh));
        type(*fresh, std::string(attempt.command) + "\n");
        press(*fresh, {"Key Enter"});
        press(*fresh, {"Play Tape"});

        auto* fresh_deck = fresh->core().service<emu::TapeDeckStatus>();
        REQUIRE(fresh_deck != nullptr);
        if (attempt.expect_load) {
          // the deck plays on past the program (the blank tape's rest), so wait for BASIC's READY after the CLOAD
          bool loaded = false;
          for (int frame = 0; frame < 5000 && !loaded; ++frame) {
            run(*fresh, 1);
            const auto text = screen_chars(*fresh);
            if (text.find("Cass") != std::string::npos) {
              press(*fresh, {"Key Enter"});
            }
            loaded = text.rfind("READY") != std::string::npos && text.rfind("READY") > text.rfind("CLOAD");
          }
          press(*fresh, {"Stop Tape"});
          CHECK(loaded);
          CHECK(program_in_ram(*fresh));
          type(*fresh, "RUN\n");
          run(*fresh, 120);
          const auto text = screen_chars(*fresh);
          INFO(text);
          CHECK(text.find("42") != std::string::npos);
        } else {
          // A name that does not match is skipped: the ROM looks for another file and never returns to READY.
          // Run past the recorded program and stop the tape, then check nothing was loaded.
          for (int frame = 0; frame < 2000 && fresh_deck->position_seconds() < 9.0; ++frame) {
            run(*fresh, 1);
            const auto text = screen_chars(*fresh);
            if (text.find("Cass") != std::string::npos) {
              press(*fresh, {"Key Enter"});
            }
          }
          press(*fresh, {"Stop Tape"});
          const auto text = screen_chars(*fresh);
          INFO(text);
          CHECK_FALSE(program_in_ram(*fresh));
          const bool back_at_ready =
              text.rfind("READY") != std::string::npos && text.rfind("READY") > text.rfind("CLOAD");
          CHECK_FALSE(back_at_ready);
        }
      }
    }
  }
}

TEST_CASE("TRS-80: a /CMD put into a running machine starts at its first instruction (local)", "[trs80][local]") {
  // DI; LD A,&55; LD (&9000),A; LD HL,&9001; loop: INC (HL); JR loop. The bytes at &9000 load as zeros.
  const std::vector<std::uint8_t> program = {0x01, 0x04, 0x00, 0x90, 0x00, 0x00,                     // &9000
                                             0x01, 0x0E, 0x00, 0x80, 0xF3, 0x3E, 0x55, 0x32, 0x00,   // &8000
                                             0x90, 0x21, 0x01, 0x90, 0x34, 0x18, 0xFD,               //
                                             0x02, 0x02, 0x00, 0x80};                                // starts at &8000
  auto s = boot("LevelII", {{"expansion_interface", "true"}, {"disk_drives", "None"}});
  to_basic(*s);
  const auto at_prompt = s->save_state();
  // each frame ends at another point of the ROM's keyboard scan, mostly within an instruction
  for (int frames = 0; frames < 12; ++frames) {
    auto t = boot("LevelII", {{"expansion_interface", "true"}, {"disk_drives", "None"}});
    t->load_state(at_prompt);
    run(*t, frames);
    t->insert_media(1, program, "TEST.CMD");
    run(*t, 2);
    INFO(frames);
    CHECK(domain(*t, "System Bus")->peek(0x9000) == 0x55);

    // a state loaded where the program isn't the slot's current one carries on; the program is not loaded over it
    const auto running = t->save_state();
    auto u = boot("LevelII", {{"expansion_interface", "true"}, {"disk_drives", "None"}});
    u->insert_media(1, program, "TEST.CMD");
    u->core().service<emu::MediaBay>()->select(1, std::nullopt);
    u->load_state(running);
    CHECK(u->save_state() == running);
  }
}

TEST_CASE("TRS-80: LPRINT finds the printer ready and prints (local)", "[trs80][local]") {
  for (const char* model : {"LevelII", "ModelIII"}) {
    INFO(model);
    auto s = boot(model, {{"expansion_interface", "true"}, {"disk_drives", "None"}, {"printer", "true"}});
    to_basic(*s, std::string(model) == "ModelIII");
    type(*s, "LPRINT 6*7");
    auto* printer = s->core().service<emu::Printer>();
    REQUIRE(printer != nullptr);
    auto enter = s->make_input();
    enter.set_pressed(*s->controller().find_button("Key Enter"), true);
    std::string text;
    for (int frame = 0; frame < 40; ++frame) {
      s->run_frame(frame < 6 ? enter : s->make_input());
      for (const auto c : printer->printed()) {
        text += static_cast<char>(c);
      }
    }
    CHECK(text.find("42") != std::string::npos);
  }
}

TEST_CASE("TRS-80: a /CMD program quickloads (local)", "[trs80][local]") {
  const auto read_file = [](const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    return std::vector<std::uint8_t>{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  };
  const auto path = kLocal / "trs80/tosec/80 Space Raiders (1980)(Robert Bobers)[CMD]/RAIDER.CMD";
  if (!std::filesystem::exists(path)) {
    SKIP("no local /CMD programs");
  }
  auto s = boot("LevelII", {{"expansion_interface", "true"}});
  to_basic(*s);
  s->insert_media(1, read_file(path), "RAIDER.CMD");
  run(*s, 300);
  INFO(screen_chars(*s));
  CHECK(screen_chars(*s).find("PRESS ENTER TWICE") != std::string::npos);
}

TEST_CASE("TRS-80: the Model I boots TRSDOS, lists its files and loads Disk BASIC from the disk (local)", "[trs80][local]") {
  const auto read_file = [](const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    return std::vector<std::uint8_t>{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  };
  const auto path = kLocal / "trs80/tosec/TRSDOS v2.1 (1979)(Radio Shack)[DMK]/TRSDOS21.DSK";
  if (!std::filesystem::exists(path)) {
    SKIP("no local Model I system disk");
  }
  auto s = boot("LevelII", {{"expansion_interface", "true"}, {"disk_drives", "1"}});
  s->insert_media(2, read_file(path), "TRSDOS21.DSK");
  bool booted = false;
  for (int frame = 0; frame < 600 && !booted; ++frame) {
    run(*s, 1);
    booted = screen_chars(*s).find("DOS READY") != std::string::npos;
  }
  CHECK(booted);
  type(*s, "DIR\n");
  run(*s, 200);
  CHECK(screen_chars(*s).find("FILE DIRECTORY") != std::string::npos);
  // a program loaded from the disk by TRSDOS's file loader: Disk BASIC (BASIC/CMD) asks how many files
  type(*s, "BASIC\n");
  bool loaded = false;
  for (int frame = 0; frame < 900 && !loaded; ++frame) {
    run(*s, 1);
    loaded = screen_chars(*s).find("HOW MANY FILES?") != std::string::npos;
  }
  INFO(screen_chars(*s));
  CHECK(loaded);
}

TEST_CASE("TRS-80: TRSDOS lists a file that the media tool puts on its disk (local)", "[trs80][edit][local]") {
  const auto path = kLocal / "trs80/tosec/TRSDOS v2.1 (1979)(Radio Shack)[DMK]/TRSDOS21.DSK";
  if (!std::filesystem::exists(path)) {
    SKIP("no local Model I system disk");
  }
  std::ifstream in(path, std::ios::binary);
  media::ImageEdit edit(media::open_medium({std::istreambuf_iterator<char>(in), {}}, "TRSDOS21.DSK"));
  constexpr std::string_view kText = "WRITTEN BY VITRINE\r";
  CHECK(edit.add(0, "", {"note.txt", {kText.begin(), kText.end()}, {}, {}}) == "NOTE/TXT");
  auto s = boot("LevelII", {{"expansion_interface", "true"}, {"disk_drives", "1"}});
  s->insert_media(2, edit.image(), "TRSDOS21.DSK");
  const auto shows = [&s](std::string_view text, int frames) {
    for (int frame = 0; frame < frames; ++frame) {
      run(*s, 1);
      if (screen_chars(*s).find(text) != std::string::npos) {
        return true;
      }
    }
    return false;
  };
  REQUIRE(shows("DOS READY", 600));
  type(*s, "LIST NOTE/TXT\n");
  CHECK(shows("WRITTEN BY VITRINE", 600));
  INFO(screen_chars(*s));
  type(*s, "KILL NOTE/TXT\n");
  run(*s, 300);
  CHECK(screen_chars(*s).find("NOT FOUND") == std::string::npos);
}

TEST_CASE("TRS-80: the Model III boots TRSDOS from a DMK (local)", "[trs80][local]") {
  const auto read_file = [](const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    return std::vector<std::uint8_t>{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  };
  const auto path =
      kLocal / "trs80/disks/Model III TRSDOS Disk Operating System and Basic Interpreter v01.03.00 (1980).dmk";
  if (!std::filesystem::exists(path)) {
    SKIP("no local Model III system disk");
  }
  auto s = boot("ModelIII", {{"disk_drives", "1"}});
  s->insert_media(2, read_file(path), "TRSDOS13.DMK");
  bool booted = false;
  for (int frame = 0; frame < 1200 && !booted; ++frame) {
    run(*s, 1);
    const auto text = screen_chars(*s);
    booted = text.find("TRSDOS") != std::string::npos && text.find("Enter Date") != std::string::npos;
  }
  CHECK(booted);
  if (booted) {
    type(*s, "12/15/26\n");
    bool time_prompt = false;
    for (int frame = 0; frame < 600 && !time_prompt; ++frame) {
      run(*s, 1);
      const auto text = screen_chars(*s);
      time_prompt = text.find("Enter Time") != std::string::npos || text.find("TIME") != std::string::npos;
    }
    CHECK(time_prompt);
    if (time_prompt) {
      type(*s, "10:00:00\n");
      bool ready = false;
      for (int frame = 0; frame < 1200 && !ready; ++frame) {
        run(*s, 1);
        const auto text = screen_chars(*s);
        ready = text.find("TRSDOS Ready") != std::string::npos;
      }
      INFO(screen_chars(*s));
      CHECK(ready);
    }
  }
}

// The Expansion Interface can be bought without drives, and then its FD1771 socket is empty: the ROM's test of the
// status register at &37EC sees the open bus's &FF and goes to BASIC. The interface's own latch, clock interrupt
// and memory are still there.
TEST_CASE("TRS-80: the Expansion Interface works with no disk controller in it (local)", "[trs80][local]") {
  auto s = boot("LevelII", {{"expansion_interface", "true"}, {"disk_drives", "None"}});
  to_basic(*s);
  auto* bus = domain(*s, "System Bus");
  REQUIRE(bus != nullptr);
  for (std::uint64_t a = 0x37EC; a <= 0x37EF; ++a) {
    CHECK(bus->peek(a) == 0xFF);
  }
  // a drive selected and a command given to nothing
  type(*s, "POKE 14304,1:POKE 14316,3:PRINT PEEK(14316)\n");
  run(*s, 60);
  INFO(screen_chars(*s));
  CHECK(screen_chars(*s).find(" 255") != std::string::npos);
  // the clock interrupt's flag, bit 7 of &37E0: the ROM's BASIC keeps interrupts off, so it waits to be read
  CHECK((bus->peek(0x37E0) & 0x80) != 0);
  type(*s, "PRINT PEEK(14304)\n");
  run(*s, 60);
  CHECK(screen_chars(*s).find(" 128") != std::string::npos);
  // the interface's own memory, above the keyboard's 16K
  type(*s, "POKE -32768,90:PRINT PEEK(-32768)+1000\n");
  run(*s, 60);
  INFO(screen_chars(*s));
  CHECK(screen_chars(*s).find(" 1090") != std::string::npos);
}

// A survey (hidden): each model's screen after a while, and the disk boots, for looking at the machine.
TEST_CASE("TRS-80: survey the screens", "[.trs80survey]") {
  for (const char* model : {"LevelI", "LevelII", "ModelIII"}) {
    auto s = boot(model);
    to_basic(*s);
    type(*s, "PRINT 6*7\n");
    run(*s, 30);
    std::fprintf(stderr, "==== %s ====\n%s\n", model, screen_chars(*s).c_str());
  }
}


// The Level II ROM's SYSTEM loader: a machine-language tape (Armored Patrol, its program named MISTAK on the tape)
// loads, the loader returns to its "*?" prompt, and "/" starts the game at its entry address.
TEST_CASE("TRS-80: SYSTEM loads a machine-language tape and / runs it (local)", "[trs80][local]") {
  const auto path = kLocal / "trs80/tosec/Armored Patrol (1981)(Wayne Westmoreland & Terry Gilman-Adventure "
                             "International)[CAS]/armdptrl.cas";
  if (!std::filesystem::exists(path)) {
    SKIP("Armored Patrol's tape is not in tests/data/local/trs80");
  }
  std::ifstream in(path, std::ios::binary);
  const std::vector<std::uint8_t> tape{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  auto s = boot("LevelII");
  run(*s, 120);
  type(*s, "\n");  // MEMORY SIZE?
  run(*s, 60);
  s->insert_media(0, tape, "armdptrl.cas");
  type(*s, "SYSTEM\n");
  run(*s, 60);
  type(*s, "MISTAK\n");
  bool loaded = false;
  for (int second = 0; second < 60 && !loaded; ++second) {
    run(*s, 60);
    const auto text = screen_chars(*s);
    loaded = text.find("*? MISTAK") != std::string::npos && text.rfind("*?") > text.find("*? MISTAK");
  }
  INFO(screen_chars(*s));
  REQUIRE(loaded);
  type(*s, "/\n");
  run(*s, 600);
  INFO(screen_chars(*s));
  CHECK(screen_chars(*s).find("A R M O R E D  P A T R O L") != std::string::npos);
}

// The Model III's 1500-baud tape: at "Cass?" H picks the high speed, and CLOAD loads a fast .cas (the BASIC
// Instruction Course's first lesson), whose listing then shows its text.
TEST_CASE("TRS-80: the Model III CLOADs a 1500-baud tape (local)", "[trs80][local]") {
  const auto path = kLocal / "trs80/tosec/Model III BASIC Instruction Course (1981)(Tandy)[CAS]/m3bicl1.cas";
  if (!std::filesystem::exists(path)) {
    SKIP("the Model III BASIC Instruction Course tape is not in tests/data/local/trs80");
  }
  std::ifstream in(path, std::ios::binary);
  const std::vector<std::uint8_t> tape{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  auto s = boot("ModelIII", {{"disk_drives", "None"}});
  s->insert_media(0, tape, "m3bicl1.cas");
  run(*s, 150);
  type(*s, "H\n");  // Cass? H: 1500 baud
  run(*s, 60);
  type(*s, "\n");   // Memory Size?
  run(*s, 90);
  type(*s, "CLOAD\n");
  run(*s, 60 * 40);
  type(*s, "LIST\n");
  run(*s, 120);
  INFO(screen_chars(*s));
  CHECK(screen_chars(*s).find("PRINT") != std::string::npos);
}

TEST_CASE("TRS-80 Model I: the 40 Hz timer is in the Expansion Interface", "[trs80]") {
  // A program of our own: it enables interrupts and counts them at 4000.
  std::vector<std::uint8_t> rom(0x1000, 0x00);
  const std::uint8_t start[] = {0xF3, 0x31, 0x00, 0x42, 0xAF, 0x32, 0x00, 0x40, 0xED, 0x56, 0xFB, 0x18, 0xFE};
  const std::uint8_t interrupt[] = {0x3A, 0xE0, 0x37, 0x21, 0x00, 0x40, 0x34, 0xFB, 0xC9};
  std::copy(std::begin(start), std::end(start), rom.begin());
  std::copy(std::begin(interrupt), std::end(interrupt), rom.begin() + 0x38);
  const auto* f = cores::find_core("trs80");
  REQUIRE(f != nullptr);
  for (const bool expansion : {false, true}) {
    host::SessionOptions o;
    o.firmware = [&rom](std::string_view id) -> std::optional<std::vector<std::uint8_t>> {
      if (id == "trs80.l2a") {
        return rom;
      }
      return std::vector<std::uint8_t>(id == "trs80.chargen" ? 0x400 : 0x1000, 0x00);
    };
    emu::SettingsValues sync(f->sync_schema());
    sync.set("model", "LevelII");
    sync.set_from_string("expansion_interface", expansion ? "true" : "false");
    host::Session s(*f, sync, emu::SettingsValues(f->settings_schema()), o);
    run(s, 60);
    auto* bus = domain(s, "System Bus");
    REQUIRE(bus != nullptr);
    const int count = bus->peek(0x4000);
    INFO("expansion " << expansion << ", interrupts " << count);
    if (expansion) {
      CHECK(count >= 38);
      CHECK(count <= 42);
    } else {
      CHECK(count == 0);
    }
  }
}
