// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Colour Genie core: both models boot to BASIC (local firmware); a typed line runs; a run is
// deterministic and a savestate halfway replays it; the cassette loads a game and the accelerated
// and real-time loaders leave the same memory; the display and the AY make a picture and a sound;
// the EG2013 disk controller answers at chip level.

#include "cores/cgenie/disk.h"
#include "cores/cgenie/keyboard.h"
#include "cores/cgenie/tape.h"
#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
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
const std::filesystem::path kShipped = std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware";

std::unique_ptr<host::Session> boot(const std::string& model,
                                    std::initializer_list<std::pair<const char*, const char*>> settings = {}) {
  const auto* f = cores::find_core("cgenie");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw(kLocal / "firmware", kShipped);
  host::SessionOptions o;
  auto provider = fw.provider(f->firmware());
  const char* needed = model == "cgenienz" ? "cgenienz.rom1" : "cgenie.rom1";
  if (!provider(needed)) {
    SKIP("the local Colour Genie firmware is absent (" << needed << ")");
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

// A long wait where only the machine matters: no picture or sound is made, which is most of a
// frame's cost.
void run_fast(host::Session& s, int frames) {
  const auto idle = s.make_input();
  emu::RunFlags flags;
  flags.render_video = false;
  flags.render_audio = false;
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle, flags);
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

// The screen's text, from the video RAM at &4400 (RAM offset &400): 40 columns of 25 rows.
std::string screen_text(host::Session& s) {
  auto* ram = domain(s, "RAM");
  REQUIRE(ram != nullptr);
  std::string out;
  for (int row = 0; row < 25; ++row) {
    for (int col = 0; col < 40; ++col) {
      const auto c = ram->peek(static_cast<std::uint64_t>(0x400 + row * 40 + col));
      out += c >= 0x20 && c < 0x7F ? static_cast<char>(c) : ' ';
    }
    out += '\n';
  }
  return out;
}

void press(host::Session& s, std::initializer_list<std::string> names, int frames = 6) {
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
      press(s, {"Key Return"});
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
    case ';':
      press(s, {"Key Semicolon"});
      break;
    case '/':
      press(s, {"Key Slash"});
      break;
    case '"':
      press(s, {"Key Shift", "Key 2"});
      break;
    case '.':
      press(s, {"Key Period"});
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

// Runs until BASIC is at READY, answering the MEM SIZE? prompt with RETURN.
void to_basic(host::Session& s) {
  bool answered = false;
  for (int frame = 0; frame < 900; ++frame) {
    run_fast(s, 1);
    const auto text = screen_text(s);
    if (text.find("READY") != std::string::npos) {
      return;
    }
    if (!answered && text.find("MEM SIZE?") != std::string::npos) {
      answered = true;
      press(s, {"Key Return"}, 3);
    }
  }
  FAIL("BASIC did not reach READY: " << screen_text(s));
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

std::vector<std::uint8_t> read_file(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::size_t slot_of(host::Session& s, const std::string& id) {
  auto* bay = s.core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  for (std::size_t i = 0; i < bay->slots().size(); ++i) {
    if (bay->slots()[i].id == id) {
      return i;
    }
  }
  INFO("media slot " << id);
  REQUIRE(false);
  return bay->slots().size();
}

} // namespace

TEST_CASE("Colour Genie: every model boots to BASIC and answers a typed line (local)", "[cgenie][local]") {
  for (const char* model : {"cgenie", "cgenienz"}) {
    INFO(model);
    auto s = boot(model);
    to_basic(*s);
    CHECK(screen_text(*s).find("READY") != std::string::npos);
    type(*s, "PRINT 6*7\n");
    run(*s, 40);
    INFO(screen_text(*s));
    CHECK(screen_text(*s).find("42") != std::string::npos);
  }
}

TEST_CASE("Colour Genie: the New Zealand version 2 ROM and 32K RAM boot too (local)", "[cgenie][local]") {
  auto s = boot("cgenienz", {{"nz_rom", "v2"}, {"ram", "32K"}});
  to_basic(*s);
  type(*s, "PRINT 6*7\n");
  run(*s, 40);
  CHECK(screen_text(*s).find("42") != std::string::npos);
}

TEST_CASE("Colour Genie: BASIC reads both sticks and both keypads (local)", "[cgenie][local]") {
  auto s = boot("cgenie", {{"joysticks", "true"}});
  to_basic(*s);
  type(*s, "10 PRINT JOY1X;JOY1Y;JOY2X;JOY2Y;KEYPAD1;KEYPAD2\n20 GOTO 10\nRUN\n");
  run(*s, 20);
  const auto held = [&](std::initializer_list<std::string> names) {
    auto in = s->make_input();
    for (const auto& n : names) {
      in.set_pressed(*s->controller().find_button(n), true);
    }
    for (int i = 0; i < 90; ++i) {
      s->run_frame(in);
    }
    return screen_text(*s);
  };
  const auto shows = [&](std::initializer_list<std::string> names, const std::string& line) {
    const auto text = held(names);
    INFO(text);
    CHECK(text.find(line) != std::string::npos);
  };
  // The middle is 32, the ends 1 and 63; a keypad's key is its number, 10 for its 0, 11 * and 12 #.
  shows({}, " 32  32  32  32  0  0");
  shows({"P1 Right", "P1 Up", "P2 Keypad 5"}, " 63  63  32  32  0  5");
  shows({"P2 Left", "P2 Down", "P1 Keypad 7"}, " 32  32  1  1  7  0");
  shows({"P1 Fire", "P2 Keypad #"}, " 32  32  32  32  10  12");
}

TEST_CASE("Colour Genie: the frame rate is 50 Hz PAL (local)", "[cgenie][local]") {
  auto s = boot("cgenie");
  const auto r = s->core().refresh_rate();
  const double hz = static_cast<double>(r.num) / static_cast<double>(r.den);
  CHECK(hz > 49.9);
  CHECK(hz < 50.2);
}

TEST_CASE("Colour Genie: the start-up screen is green text on black, in a border (local)", "[cgenie][local]") {
  auto s = boot("cgenie");
  for (int frame = 0; frame < 400; ++frame) {
    run(*s, 1);
    if (screen_text(*s).find("MEM SIZE?") != std::string::npos) {
      break;
    }
  }
  const auto v = s->core().video();
  CHECK(v.width > 400);
  CHECK(v.height > 250);
  int green = 0;
  for (int y = 0; y < v.height; ++y) {
    for (const auto p : v.row(y)) {
      green += (p & 0x00FF00u) != 0 && (p & 0x0000FFu) == 0;
    }
  }
  CHECK(green > 50);
  CHECK(non_backdrop(*s) > 50);
}

TEST_CASE("Colour Genie: a run is deterministic and a savestate halfway replays it (local)", "[cgenie][local]") {
  auto a = boot("cgenie");
  run(*a, 60);
  const auto state = a->save_state();
  run(*a, 60);
  const auto expected = a->digest();

  auto b = boot("cgenie");
  run(*b, 120);
  CHECK(b->digest() == expected);

  auto c = boot("cgenie");
  c->load_state(state);
  run(*c, 60);
  CHECK(c->digest() == expected);
}

TEST_CASE("Colour Genie: a savestate round-trips on every model (local)", "[cgenie][local]") {
  for (const char* model : {"cgenie", "cgenienz"}) {
    INFO(model);
    auto s = boot(model, {{"joysticks", "true"}, {"disk_controller", "true"}});
    run(*s, 45);
    const auto state = s->save_state();
    s->load_state(state);
    CHECK(s->save_state() == state);
    run(*s, 45);
    const auto digest = s->digest();
    auto t = boot(model, {{"joysticks", "true"}, {"disk_controller", "true"}});
    t->load_state(state);
    run(*t, 45);
    CHECK(t->digest() == digest);
  }
}

TEST_CASE("Colour Genie: the keyboard's keys are buttons and the on-screen keyboard has them (local)",
          "[cgenie][local]") {
  auto s = boot("cgenie");
  for (const auto& k : cores::cgenie::keys()) {
    CHECK(s->controller().find_button(k.control).has_value());
  }
  const auto rows = s->core().service<emu::OnScreenKeyboard>()->keyboard_layout();
  CHECK(rows.size() == 5);
  CHECK(s->core().service<emu::OnScreenKeyboard>()->keyboard_style().shape == "cgenie");
  for (const auto& row : rows) {
    for (const auto& key : row.keys) {
      if (!key.control.empty()) {
        CHECK(s->controller().find_button(key.control).has_value());
      }
    }
  }
  // the joysticks' names, as MAME's interface has them
  for (const char* n : {"P1 Up", "P1 Down", "P1 Left", "P1 Right", "P1 Fire", "P1 Keypad 0", "P2 Keypad #"}) {
    CHECK(s->controller().find_button(n).has_value());
  }
}

TEST_CASE("Colour Genie: the AY-3-8910 makes a sound (local)", "[cgenie][local]") {
  auto s = boot("cgenie");
  to_basic(*s);
  auto* ram = domain(*s, "RAM");
  // AY: mixer with tone A on, channel A's period, volume: a square wave on channel A for ever.
  const std::uint8_t program[] = {
      0x3E, 0x07, 0xD3, 0xF8, 0x3E, 0x3E, 0xD3, 0xF9, // register 7: port A, the mixer, tone A
      0x3E, 0x00, 0xD3, 0xF8, 0x3E, 0xF0, 0xD3, 0xF9, // register 0: tone A's fine period
      0x3E, 0x08, 0xD3, 0xF8, 0x3E, 0x0F, 0xD3, 0xF9, // register 8: channel A's volume
      0x18, 0xFE};                                    // JR -2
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

TEST_CASE("Colour Genie: BASIC prints on the EG2012's printer (local)", "[cgenie][printer][local]") {
  auto s = boot("cgenie", {{"printer", "true"}});
  to_basic(*s);
  auto* printer = s->core().service<emu::Printer>();
  REQUIRE(printer != nullptr);
  type(*s, "LPRINT \"HELLO\"");
  std::string text;
  const auto collect = [&] {
    for (const auto byte : printer->printed()) {
      text.push_back(static_cast<char>(byte));
    }
  };
  auto line_end = s->make_input();
  line_end.set_pressed(*s->controller().find_button("Key Return"), true);
  for (int frame = 0; frame < 200; ++frame) {
    if (frame < 4) {
      s->run_frame(line_end);
    } else {
      run(*s, 1);
    }
    collect();
  }
  CHECK(text == "HELLO\r");
}

TEST_CASE("Colour Genie: the control port's background colour fills the border (local)", "[cgenie][local]") {
  auto s = boot("cgenie");
  to_basic(*s);
  auto* ram = domain(*s, "RAM");
  // LD A,&40 (background 1, dark orange) : OUT (&FF),A : JR -2
  const std::uint8_t program[] = {0x3E, 0x40, 0xD3, 0xFF, 0x18, 0xFE};
  for (std::size_t i = 0; i < std::size(program); ++i) {
    ram->poke(0x1000 + i, program[i]);
  }
  REQUIRE(s->core().service<emu::Debuggable>()->set_register("PC", 0x5000));
  run(*s, 30);
  const auto v = s->core().video();
  int orange = 0;
  for (int y = 0; y < v.height; ++y) {
    for (const auto p : v.row(y)) {
      orange += p == 0xFF702820u;
    }
  }
  CHECK(orange > v.width * v.height / 2);
}

TEST_CASE("Colour Genie: the EG2013 disk controller answers at chip level (local)", "[cgenie][local]") {
  {
    static host::FirmwareManager fw(kLocal / "firmware", kShipped);
    const auto* f = cores::find_core("cgenie");
    REQUIRE(f != nullptr);
    if (!fw.provider(f->firmware())("cgenie.fdc")) {
      SKIP("the local EG2013 DOS ROM is absent");
    }
  }
  // The ROM and the memory map through the core: with the controller fitted the machine starts the
  // DOS from &C000 (the DOS's own DISK-BASIC prompt), which proves the ROM and the timer's interrupt
  // path run.
  auto s = boot("cgenie", {{"disk_controller", "true"}, {"disk_drives", "2"}, {"ram", "32K"}});
  bool dos = false;
  for (int frame = 0; frame < 600 && !dos; ++frame) {
    run_fast(*s, 1);
    dos = screen_text(*s).find("DISK-BASIC") != std::string::npos;
  }
  INFO(screen_text(*s));
  CHECK(dos);
  CHECK(domain(*s, "Disk ROM") != nullptr);
  CHECK(s->core().service<emu::DriveActivity>() != nullptr);
  CHECK(s->core().service<emu::DiskInfo>() != nullptr);
  auto* bus = domain(*s, "System Bus");
  REQUIRE(bus != nullptr);
  CHECK(bus->peek(0xC000) == 0x44); // cgdos.rom's first byte

  // The chip: select drive A, restore, and the status's Track 0 after the search.
  cores::cgenie::Disk disk(2'216'808);
  disk.set_drive_count(1);
  disk.reset(0);
  std::uint8_t value = 0;
  REQUIRE(disk.write(0xFFE0, 0x01, 0)); // drive A's motor on
  REQUIRE(disk.write(0xFFEC, 0x0B, 0)); // restore
  disk.catch_up(2'000'000);             // long enough for the steps
  CHECK(!disk.busy());
  REQUIRE(disk.read(0xFFEC, 2'000'000, value)); // the status register
  CHECK((value & 0x01) == 0);                   // not busy
  CHECK((value & 0x04) != 0);                   // track 0
  // the 25 ms timer raises the interrupt latch, and reading the latch clears it
  std::uint8_t irq = 0;
  for (std::int64_t t = 2'000'000; t < 2'200'000; t += 55'420) {
    disk.catch_up(t);
  }
  REQUIRE(disk.read(0xFFE0, 2'200'000, irq));
  CHECK((irq & 0x80) != 0);
  CHECK(!disk.irq_asserted());
}

// Runs a CLOAD and returns the frame it finished on: the BASIC prompt comes back after the loaded
// program's READY, which follows the CLOAD echo.
int cload(host::Session& s) {
  for (int frame = 0; frame < 6000; ++frame) {
    run_fast(s, 1);
    const auto text = screen_text(s);
    const auto load = text.find("CLOAD");
    const auto ready = text.rfind("READY");
    if (load != std::string::npos && ready != std::string::npos && ready > load + 5) {
      return frame;
    }
  }
  return -1;
}

TEST_CASE("Colour Genie: CLOAD loads a BASIC tape, accelerated as in real time (local)", "[cgenie][local]") {
  const auto path = kLocal / "cgenie/tosec/Bumm Bumm (19xx)(-)(de)/Bumm Bumm (19xx)(-)(de).cas";
  if (!std::filesystem::exists(path)) {
    SKIP("no local Colour Genie tapes");
  }
  const auto tape = read_file(path);
  std::uint64_t hashes[2] = {};
  int loaded_at[2] = {};
  int index = 0;
  for (const char* accel : {"true", "false"}) {
    auto s = boot("cgenie", {{"accelerate_loaders", accel}});
    to_basic(*s);
    s->insert_media(0, tape, "Bumm Bumm.cas");
    type(*s, "CLOAD\n");
    loaded_at[index] = cload(*s);
    REQUIRE(loaded_at[index] > 0);
    run_fast(*s, 300); // let BASIC finish the load's tail
    auto* ram = domain(*s, "RAM");
    // The program area (after the 1K text screen at &4400): the screen and BASIC's input buffer hold
    // the echoed CLOAD line and the cursor, which differ with the time taken, so they are not
    // compared.
    for (std::uint64_t a = 0x800; a < ram->size(); ++a) {
      hashes[index] = (hashes[index] ^ ram->peek(a)) * 1099511628211ull;
    }
    type(*s, "LIST\n");
    run_fast(*s, 150);
    INFO(screen_text(*s));
    const auto listing = screen_text(*s);
    CHECK((listing.find("DATA") != std::string::npos || listing.find("FCLS") != std::string::npos ||
           listing.find("PRINT") != std::string::npos));
    ++index;
  }
  CHECK(hashes[0] == hashes[1]);
  CHECK(loaded_at[0] < loaded_at[1]); // the loader's passes moved out of the way
}

TEST_CASE("Colour Genie: a BASIC SAVE to a blank tape loads back on a fresh machine (local)", "[cgenie][tape][local]") {
  auto source = boot("cgenie", {{"accelerate_loaders", "true"}, {"auto_tape", "false"}});
  to_basic(*source);
  type(*source, "10 PRINT 42\n");
  run_fast(*source, 50);

  auto* deck = source->core().service<emu::TapeDeckStatus>();
  auto* bay = source->core().service<emu::MediaBay>();
  REQUIRE(deck != nullptr);
  REQUIRE(bay != nullptr);
  const auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  source->insert_media(slot_of(*source, "tape"), blank->image, "blank.csw");

  auto press_control = [&](host::Session& s, const char* name) {
    auto in = s.make_input();
    const auto button = s.controller().find_button(name);
    REQUIRE(button.has_value());
    in.set_pressed(*button, true);
    for (int i = 0; i < 6; ++i)
      s.run_frame(in);
    run(s, 4);
  };

  press_control(*source, "Record Tape");
  REQUIRE(deck->tape_recording());
  type(*source, "CSAVE\"T\"\n");
  press(*source, {"Key Return"});
  for (int frames = 0; frames < 6'000; ++frames) {
    run_fast(*source, 1);
  }
  press_control(*source, "Stop Tape");
  CHECK_FALSE(deck->tape_recording());

  const auto recorded = bay->written(slot_of(*source, "tape"), 0);
  INFO(screen_text(*source));
  REQUIRE(recorded.has_value());

  auto fresh = boot("cgenie", {{"accelerate_loaders", "true"}, {"auto_tape", "false"}});
  to_basic(*fresh);
  fresh->insert_media(slot_of(*fresh, "tape"), recorded->image, "saved.csw");
  type(*fresh, "CLOAD\"T\"\n");
  press_control(*fresh, "Play Tape");
  press(*fresh, {"Key Return"});
  for (int frames = 0; frames < 6'000; ++frames) {
    run_fast(*fresh, 1);
  }
  press_control(*fresh, "Stop Tape");
  type(*fresh, "RUN\n");
  run_fast(*fresh, 300);
  const auto text = screen_text(*fresh);
  INFO(text);
  CHECK(text.find("42") != std::string::npos);
}

TEST_CASE("Colour Genie: SYSTEM loads a machine-code game and it draws its title (local)", "[cgenie][local]") {
  const auto path = kLocal / "cgenie/tosec/Colour Kong (1983)(TCS)[Req 16k]/Colour Kong (1983)(TCS)[Req 16k].cas";
  if (!std::filesystem::exists(path)) {
    SKIP("no local Colour Genie tapes");
  }
  auto s = boot("cgenie");
  to_basic(*s);
  s->insert_media(0, read_file(path), "Colour Kong.cas");
  type(*s, "SYSTEM\n");
  bool prompt = false;
  for (int frame = 0; frame < 400 && !prompt; ++frame) {
    run_fast(*s, 1);
    prompt = screen_text(*s).find("*?") != std::string::npos;
  }
  REQUIRE(prompt);
  type(*s, "KONG\n");
  bool shown = false;
  for (int frame = 0; frame < 6000 && !shown; ++frame) {
    run_fast(*s, 1);
    shown = screen_text(*s).find("TCS") != std::string::npos;
  }
  INFO(screen_text(*s));
  REQUIRE(shown);
  run(*s, 10); // render the picture
  CHECK(screen_text(*s).find("(c)1983 TCS") != std::string::npos);
  CHECK(non_backdrop(*s) > 300);
}

TEST_CASE("Colour Genie: the .cas reader makes one tape block and accepts the three forms", "[cgenie]") {
  using namespace cores::cgenie;
  // Bare: the &66 sync and one byte.
  const std::uint8_t bare[] = {0x66, 0x00};
  CHECK(is_cgenie_cas(bare));
  const auto blocks = read_cgenie_cas(bare);
  REQUIRE(blocks.size() == 1);
  CHECK(blocks[0].type == vitrine::devices::TapeBlockType::CasData);
  CHECK(!blocks[0].periods.empty());
  // with the 255-byte leader
  std::vector<std::uint8_t> lead(255, 0xAA);
  lead.push_back(0x66);
  CHECK(is_cgenie_cas(lead));
  // and with the header
  std::string header = "Colour Genie - Virtual Tape File";
  header.push_back('\0');
  std::vector<std::uint8_t> with_header(header.begin(), header.end());
  with_header.push_back(0x66);
  CHECK(is_cgenie_cas(with_header));
  const std::uint8_t no[] = {0x00, 0x01, 0x02, 0x03};
  CHECK(!is_cgenie_cas(no));
}

namespace {

// The drive reads at its own speed, so what a program does with a disk takes as long as it takes: runs until `text` is
// on the screen, for a minute at most, and a little on.
bool shows(host::Session& s, const char* text) {
  for (int i = 0; i < 60 && screen_text(s).find(text) == std::string::npos; ++i) {
    run(s, 50);
  }
  run(s, 50);
  return screen_text(s).find(text) != std::string::npos;
}

void boot_disk_basic(host::Session& s, const std::filesystem::path& path) {
  auto* bay = s.core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  std::size_t slot = 0;
  for (std::size_t i = 0; i < bay->slots().size(); ++i) {
    if (bay->slots()[i].id == "disk") {
      slot = i;
    }
  }
  s.insert_media(slot, read_file(path), path.filename().string());
  for (int frame = 0; frame < 600; ++frame) {
    run_fast(s, 1);
  }
  press(s, {"Key 1"});
  run(s, 100);
  press(s, {"Key Return"});
  run(s, 200);
}

} // namespace

TEST_CASE("Colour Genie: EG2013 lists a .cgd disk and runs a game from it (local)", "[cgenie][local]") {
  const auto path = kLocal / "cgenie/tosec-2025/EACA/EG2000 Colour Genie/Compilations/Various/BAS-Voll "
                             "(1984-08-29)(-)(DE)/BAS-Voll (1984-08-29)(-)(DE).cgd";
  if (!std::filesystem::exists(path)) {
    SKIP("no local Colour Genie CGD disks");
  }
  auto s = boot("cgenie", {{"disk_controller", "true"}, {"disk_drives", "2"}, {"ram", "32K"}});
  boot_disk_basic(*s, path);
  INFO(screen_text(*s));
  REQUIRE(screen_text(*s).find("READY") != std::string::npos);
  type(*s, "CMD \"I\"\n");
  CHECK(shows(*s, "JUMP/BAS"));
  INFO(screen_text(*s));
  CHECK(screen_text(*s).find("BAS-Voll 29.08.84") != std::string::npos);
  CHECK(screen_text(*s).find("SPARAVIA/BAS") != std::string::npos);
  CHECK(screen_text(*s).find("JUMP/BAS") != std::string::npos);
  type(*s, "RUN \"JUMP/BAS\"\n");
  CHECK(shows(*s, "catch all these objects"));
  INFO(screen_text(*s));
  CHECK(screen_text(*s).find("S t e f f e n") != std::string::npos);
  CHECK(screen_text(*s).find("catch all these objects") != std::string::npos);
  CHECK(non_backdrop(*s) > 1000);
}

TEST_CASE("Colour Genie: EG2013 lists a .td0 disk and runs a program from it (local)", "[cgenie][local]") {
  const auto path = kLocal / "cgenie/tosec-2025/EACA/EG2000 Colour Genie/Compilations/Applications/[TD0]/Utilities "
                             "(19xx)(-)(DE)/Utilities (19xx)(-)(DE).td0";
  if (!std::filesystem::exists(path)) {
    SKIP("no local Colour Genie TD0 disks");
  }
  auto s = boot("cgenie", {{"disk_controller", "true"}, {"disk_drives", "2"}, {"ram", "32K"}});
  boot_disk_basic(*s, path);
  INFO(screen_text(*s));
  REQUIRE(screen_text(*s).find("READY") != std::string::npos);
  type(*s, "CMD \"I\"\n");
  CHECK(shows(*s, "SOUND"));
  INFO(screen_text(*s));
  CHECK(screen_text(*s).find("NCW 1983") != std::string::npos);
  CHECK(screen_text(*s).find("RS232/CMD") != std::string::npos);
  CHECK(screen_text(*s).find("SOUND") != std::string::npos);
  type(*s, "RUN \"SOUND\"\n");
  CHECK(shows(*s, "Register"));
  INFO(screen_text(*s));
  CHECK(screen_text(*s).find("Sound Editor") != std::string::npos);
  CHECK(screen_text(*s).find("Register") != std::string::npos);
}
