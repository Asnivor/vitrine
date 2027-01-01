// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// The Dick Smith Super-80 core: each model boots to its prompt/BASIC, takes typing through the keyboard, and
// replays deterministically; quickload games and cassette tapes (local) load and save.

#include "cores/registry.h"
#include "cores/super80/disks.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>
#include <miniz.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

constexpr std::size_t kFirstDisk = 2; // the slot, after the tape and the quickload

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

bool have_roms() { return std::filesystem::exists(kLocal / "firmware/super80/super80_super80.u26"); }

std::unique_ptr<host::Session> boot(const std::string& model = "super80",
                                    std::initializer_list<std::pair<const char*, const char*>> settings = {}) {
  const auto* f = cores::find_core("super80");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw(kLocal / "firmware", std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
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

int register_value(host::Session& s, std::string_view name, int fallback = 0) {
  for (const auto& r : s.core().service<emu::Debuggable>()->registers()) {
    if (r.name == name) {
      return static_cast<int>(r.value);
    }
  }
  return fallback;
}

// The characters on screen: the 32 x 16 text of the original models (from their video page) or the 80 x 25 of
// the 6845 models (from VRAM), decoded to ASCII so the ROM's messages can be matched.
std::string screen_text(host::Session& s) {
  auto* bus = domain(s, "System Bus");
  REQUIRE(bus != nullptr);
  std::string out;
  const auto& model = s.sync_settings().get_string("model");
  if (model == "super80r" || model == "super80v") {
    auto* crtc = domain(s, "CRTC Registers");
    auto* vram = domain(s, "VRAM");
    REQUIRE(crtc != nullptr);
    REQUIRE(vram != nullptr);
    const int columns = crtc->peek(1);
    const int rows = crtc->peek(6);
    const int width = columns > 0 ? columns : 80;
    const int height = rows > 0 ? rows : 25;
    const int start = ((crtc->peek(12) & 0x3F) << 8) | crtc->peek(13);
    for (int r = 0; r < height; ++r) {
      for (int c = 0; c < 40; ++c) {
        if (c >= width) {
          out += ' ';
          continue;
        }
        const int addr = (start + r * width + c) & 0x0FFF;
        const auto ch = static_cast<std::uint8_t>(vram->peek(static_cast<std::uint64_t>(addr)) & 0x7F);
        out += ch >= 0x20 && ch < 0x7F ? static_cast<char>(ch) : '.';
      }
      out += '\n';
    }
    return out;
  }
  const auto page = static_cast<std::uint64_t>(register_value(s, "Video page", 0xFE00));
  for (int r = 0; r < 16; ++r) {
    for (int c = 0; c < 32; ++c) {
      const auto ch = static_cast<std::uint8_t>(bus->peek((page + static_cast<std::uint64_t>(r * 32 + c)) & 0xFFFF));
      out += ch >= 0x20 && ch < 0x7F ? static_cast<char>(ch) : '.';
    }
    out += '\n';
  }
  return out;
}

void press(host::Session& s, std::initializer_list<std::string> names, int frames = 4) {
  // A shift or ctrl goes down a frame before the other key, as a typist's does (and so a keyboard scan that
  // straddles the frame boundary sees it).
  const bool modifier =
      std::any_of(names.begin(), names.end(), [](const std::string& n) { return n == "Key Shift" || n == "Key CTRL"; });
  if (modifier) {
    auto shift = s.make_input();
    for (const auto& n : names) {
      if (n == "Key Shift" || n == "Key CTRL") {
        shift.set_pressed(*s.controller().find_button(n), true);
      }
    }
    s.run_frame(shift);
  }
  auto in = s.make_input();
  for (const auto& n : names) {
    const auto b = s.controller().find_button(n);
    REQUIRE(b.has_value());
    in.set_pressed(*b, true);
  }
  for (int i = 0; i < frames; ++i) {
    s.run_frame(in);
  }
  for (int i = 0; i < 4; ++i) {
    s.run_frame(s.make_input());
  }
}

void type(host::Session& s, const std::string& text) {
  for (const char c : text) {
    switch (c) {
    case '\n':
      press(s, {"Key RETURN"});
      break;
    case ' ':
      press(s, {"Key Space"});
      break;
    case '*':
      press(s, {"Key Shift", "Key Colon"});
      break;
    case '"':
      press(s, {"Key Shift", "Key 2"});
      break;
    case '(':
      press(s, {"Key Shift", "Key 8"});
      break;
    case ')':
      press(s, {"Key Shift", "Key 9"});
      break;
    case ':':
      press(s, {"Key Colon"});
      break;
    case ';':
      press(s, {"Key Semicolon"});
      break;
    case '+':
      press(s, {"Key Shift", "Key Semicolon"});
      break;
    case '-':
      press(s, {"Key Minus"});
      break;
    case '=':
      press(s, {"Key Shift", "Key Minus"});
      break;
    case ',':
      press(s, {"Key Comma"});
      break;
    case '.':
      press(s, {"Key Period"});
      break;
    case '/':
      press(s, {"Key Slash"});
      break;
    case '?':
      press(s, {"Key Shift", "Key Slash"});
      break;
    case '@':
      press(s, {"Key At"});
      break;
    default:
      press(s, {std::string("Key ") + static_cast<char>(std::toupper(static_cast<unsigned char>(c)))});
      break;
    }
  }
}

int non_backdrop(host::Session& s) {
  const auto v = s.core().video();
  const auto backdrop = v.row(0)[0];
  int n = 0;
  for (int y = 0; y < v.height; ++y) {
    for (const auto p : v.row(y)) {
      n += p != backdrop ? 1 : 0;
    }
  }
  return n;
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::vector<std::uint8_t> read_first_zip_entry(const std::filesystem::path& path) {
  auto bytes = read_file(path);
  mz_zip_archive archive{};
  REQUIRE(mz_zip_reader_init_mem(&archive, bytes.data(), bytes.size(), 0));
  mz_zip_archive_file_stat stat{};
  REQUIRE(mz_zip_reader_file_stat(&archive, 0, &stat));
  std::vector<std::uint8_t> data(static_cast<std::size_t>(stat.m_uncomp_size));
  const bool ok = mz_zip_reader_extract_to_mem(&archive, 0, data.data(), data.size(), 0) != 0;
  mz_zip_reader_end(&archive);
  REQUIRE(ok);
  return data;
}

std::size_t slot_of(host::Session& s, const std::string& id) {
  auto* bay = s.core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  const auto slots = bay->slots();
  for (std::size_t i = 0; i < slots.size(); ++i) {
    if (slots[i].id == id) {
      return i;
    }
  }
  FAIL("no slot " << id);
  return 0;
}

bool memory_contains_from(const std::vector<std::uint8_t>& memory, const char* text) {
  const std::string needle(text);
  for (std::size_t a = 0; a + needle.size() <= memory.size(); ++a) {
    bool match = true;
    for (std::size_t i = 0; i < needle.size() && match; ++i) {
      match = memory[a + i] == static_cast<std::uint8_t>(needle[i]);
    }
    if (match) {
      return true;
    }
  }
  return false;
}

bool memory_contains(host::Session& s, const char* text) {
  auto* bus = domain(s, "System Bus");
  REQUIRE(bus != nullptr);
  const std::string needle(text);
  for (int a = 0; a + static_cast<int>(needle.size()) < 0xC000; ++a) {
    bool match = true;
    for (std::size_t i = 0; i < needle.size() && match; ++i) {
      match = bus->peek(static_cast<std::uint64_t>(a) + i) == static_cast<std::uint8_t>(needle[i]);
    }
    if (match) {
      return true;
    }
  }
  return false;
}

const auto kTosecSuper80 = kLocal / "super80/tosec-2025/Dick Smith/Super-80, Super-80D, Super-80E & Super-80M/Games";
const auto kTosecSuper80rv = kLocal / "super80/tosec-2025/Dick Smith/Super-80R & Super-80V/Games";
const auto kCassList = kLocal / "super80/mame-sl/super80_cass/super80_cass";

} // namespace

TEST_CASE("Super-80: the default model boots and draws its title (local)", "[super80]") {
  if (!have_roms()) {
    SKIP("The Super-80 local firmware is absent");
  }
  auto s = boot();
  run(*s, 250);
  const auto text = screen_text(*s);
  INFO(text);
  CHECK(text.find("SUPER-80") != std::string::npos);
  CHECK(non_backdrop(*s) > 100);
}

TEST_CASE("Super-80: BASIC answers PRINT 6*7 typed at the prompt (local)", "[super80]") {
  if (!have_roms()) {
    SKIP("The Super-80 local firmware is absent");
  }
  auto s = boot("super80", {{"switch_b", "true"}});
  run(*s, 250);
  type(*s, "PRINT 6*7\n");
  run(*s, 20);
  const auto text = screen_text(*s);
  INFO(text);
  CHECK(text.find("42") != std::string::npos);
}

TEST_CASE("Super-80: every model boots to its prompt (local)", "[super80]") {
  if (!have_roms()) {
    SKIP("The Super-80 local firmware is absent");
  }
  struct Case {
    const char* model;
    const char* banner;
  };
  for (const auto& c :
       {Case{"super80", "SUPER-80 V1.2"}, Case{"super80d", "Super-80 V2.2"}, Case{"super80e", "El Graphix"},
        Case{"super80m", "Super-80"}, Case{"super80r", "Super-80 V2.2"}, Case{"super80v", "Super-80 V3.7v"}}) {
    DYNAMIC_SECTION(c.model) {
      auto s = boot(c.model);
      run(*s, 250);
      const auto text = screen_text(*s);
      INFO(text);
      CHECK(non_backdrop(*s) > 100);
      CHECK(text.find(c.banner) != std::string::npos);
      const bool prompt = text.find('>') != std::string::npos || text.find("._") != std::string::npos ||
                          text.find("READY") != std::string::npos;
      CHECK(prompt);
    }
  }
}

TEST_CASE("Super-80: BASIC answers PRINT 6*7 on every model (local)", "[super80]") {
  if (!have_roms()) {
    SKIP("The Super-80 local firmware is absent");
  }
  for (const char* model : {"super80", "super80d", "super80e", "super80m", "super80r", "super80v"}) {
    DYNAMIC_SECTION(model) {
      const std::string name = model;
      const bool from_monitor = name == "super80m" || name == "super80v" || name == "super80e";
      auto s = from_monitor ? boot(model) : boot(model, {{"switch_b", "true"}});
      run(*s, 250);
      if (from_monitor) {
        type(*s, name == "super80e" ? "G D000\n" : "*\n");
        run(*s, 30);
      }
      type(*s, "PRINT 6*7\n");
      run(*s, 20);
      const auto text = screen_text(*s);
      INFO(text);
      CHECK(text.find("42") != std::string::npos);
    }
  }
}

TEST_CASE("Super-80: a run is deterministic and a savestate halfway replays it", "[super80]") {
  if (!have_roms()) {
    SKIP("The Super-80 local firmware is absent");
  }
  auto a = boot("super80", {{"switch_b", "true"}});
  run(*a, 150);
  const auto state = a->save_state();
  run(*a, 150);
  const auto expected = a->digest();

  auto b = boot("super80", {{"switch_b", "true"}});
  run(*b, 300);
  CHECK(b->digest() == expected);

  auto c = boot("super80", {{"switch_b", "true"}});
  c->load_state(state);
  run(*c, 150);
  CHECK(c->digest() == expected);
}

TEST_CASE("Super-80: 600 frames give 12 seconds of 48000 Hz sound", "[super80]") {
  if (!have_roms()) {
    SKIP("The Super-80 local firmware is absent");
  }
  auto s = boot();
  std::size_t frames = 0;
  for (int i = 0; i < 600; ++i) {
    s->run_frame(s->make_input());
    frames += s->core().audio().frames();
  }
  const auto rate = s->core().refresh_rate();
  CHECK(static_cast<double>(rate.num) / static_cast<double>(rate.den) == 50.0);
  CHECK(frames == 600 * 960);
}

TEST_CASE("Super-80: a quickload game starts from the TOSEC .ql (local)", "[super80]") {
  const auto file =
      kTosecSuper80 / "Cross Chase (2021-05-13)(Caruso, Fabrizio)/Cross Chase (2021-05-13)(Caruso, Fabrizio).ql";
  if (!have_roms() || !std::filesystem::exists(file)) {
    SKIP("The Super-80 firmware or Cross Chase quickload .ql is absent");
  }
  auto s = boot("super80");
  run(*s, 20);
  s->insert_media(slot_of(*s, "quickload"), read_file(file), file.filename().string());
  run(*s, 450);
  INFO(screen_text(*s));
  CHECK(non_backdrop(*s) > 500);
}

TEST_CASE("Super-80: the R/V quickload game starts on the Super-80V (local)", "[super80]") {
  const auto file =
      kTosecSuper80rv / "Cross Chase (2021-05-13)(Caruso, Fabrizio)/Cross Chase (2021-05-13)(Caruso, Fabrizio).ql";
  if (!have_roms() || !std::filesystem::exists(file)) {
    SKIP("The Super-80 firmware or the R/V Cross Chase quickload .ql is absent");
  }
  auto s = boot("super80v");
  run(*s, 20);
  s->insert_media(slot_of(*s, "quickload"), read_file(file), file.filename().string());
  run(*s, 450);
  INFO(screen_text(*s));
  CHECK(non_backdrop(*s) > 500);
}

namespace {

struct WavLoad {
  int frames = -1;
  bool complete = false;
  bool audio = false;
  std::vector<std::uint8_t> memory;
};

WavLoad load_add_wav(bool accelerate, int limit) {
  const auto zip = kCassList / "add.zip";
  if (!have_roms() || !std::filesystem::exists(zip)) {
    SKIP("The Super-80 firmware or the add.wav software-list zip is absent");
  }
  auto s = boot("super80", {{"accelerate_loaders", accelerate ? "true" : "false"}});
  run(*s, 250);
  auto* bus = domain(*s, "System Bus");
  // The software-list WAVs are 600 baud: BDF8/BDF9 = 7C/02 (MAME's baud table).
  bus->poke(0xBDF8, 0x7C);
  bus->poke(0xBDF9, 0x02);
  s->insert_media(slot_of(*s, "tape"), read_first_zip_entry(zip), "add.wav");
  type(*s, "L\n");
  bool seen_off = false;
  WavLoad out;
  for (int f = 0; f < limit; ++f) {
    run(*s, 1);
    for (const auto sample : s->core().audio().samples) {
      out.audio = out.audio || sample != 0;
    }
    const bool screen_on = (register_value(*s, "Port F0", 0) & 0x04) != 0;
    if (!screen_on) {
      seen_off = true;
    } else if (seen_off) {
      out.frames = f + 1;
      out.complete = true;
      break;
    }
  }
  for (int a = 0; a < 0xBC00; ++a) {
    out.memory.push_back(bus->peek(static_cast<std::uint64_t>(a)));
  }
  return out;
}

} // namespace

TEST_CASE("Super-80: the monitor loads a WAV tape, in real time and accelerated (local)", "[super80][tape][local]") {
  const auto real = load_add_wav(false, 4000);
  const auto fast = load_add_wav(true, 4000);
  INFO("real " << real.frames << ", accelerated " << fast.frames);
  REQUIRE(real.complete);
  REQUIRE(fast.complete);
  CHECK(real.frames > 300);
  CHECK(fast.frames < real.frames * 2 / 3);
  CHECK(real.memory == fast.memory);
  CHECK(memory_contains_from(real.memory, "ADDING MACHINE"));
  CHECK(real.audio);
}

TEST_CASE("Super-80: monitor SAVE and LOAD round-trip at 300 and 1200 baud (local)", "[super80][tape][local]") {
  if (!have_roms()) {
    SKIP("The Super-80 local firmware is absent");
  }
  for (const bool fast_baud : {false, true}) {
    const char* label = fast_baud ? "1200 baud" : "300 baud";
    DYNAMIC_SECTION(label) {
      auto s = boot("super80", {{"accelerate_loaders", "false"}});
      run(*s, 250);
      auto* bus = domain(*s, "System Bus");
      if (fast_baud) {
        bus->poke(0xBDF8, 0x3E);
        bus->poke(0xBDF9, 0x01);
      }
      for (int i = 0; i < 16; ++i) {
        bus->poke(static_cast<std::uint64_t>(0x0100 + i), static_cast<std::uint8_t>(0x41 + i));
      }
      auto* deck = s->core().service<emu::TapeDeckStatus>();
      REQUIRE(deck != nullptr);
      const auto blank = deck->blank_tape();
      REQUIRE(blank.has_value());
      s->insert_media(slot_of(*s, "tape"), blank->image, "blank.csw");
      press(*s, {"Record Tape"}, 2);
      CHECK(deck->tape_recording());
      type(*s, "S 0100 010F\n");
      run(*s, 1500);
      press(*s, {"Stop Tape"}, 2);
      CHECK_FALSE(deck->tape_recording());
      auto* bay = s->core().service<emu::MediaBay>();
      REQUIRE(bay != nullptr);
      const auto written = bay->written(0, 0);
      REQUIRE(written.has_value());
      CHECK(written->extension == "csw");

      auto t = boot("super80", {{"accelerate_loaders", "false"}});
      run(*t, 250);
      auto* tbus = domain(*t, "System Bus");
      if (fast_baud) {
        tbus->poke(0xBDF8, 0x3E);
        tbus->poke(0xBDF9, 0x01);
      }
      t->insert_media(slot_of(*t, "tape"), written->image, "saved.csw");
      type(*t, "L\n");
      run(*t, 1500);
      bool same = true;
      for (int i = 0; i < 16; ++i) {
        same = same && tbus->peek(static_cast<std::uint64_t>(0x0100 + i)) == static_cast<std::uint8_t>(0x41 + i);
      }
      CHECK(same);
    }
  }
}

TEST_CASE("Super-80: BASIC SAVE and LOAD round-trip (local)", "[super80][tape][local]") {
  if (!have_roms()) {
    SKIP("The Super-80 local firmware is absent");
  }
  auto s = boot("super80", {{"switch_b", "true"}, {"accelerate_loaders", "false"}});
  run(*s, 250);
  auto* deck = s->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  const auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  s->insert_media(slot_of(*s, "tape"), blank->image, "blank.csw");
  type(*s, "10 PRINT 42\n");
  press(*s, {"Record Tape"}, 2);
  CHECK(deck->tape_recording());
  type(*s, "SAVE \"TEST\"\n");
  run(*s, 1200);
  press(*s, {"Stop Tape"}, 2);
  CHECK_FALSE(deck->tape_recording());
  auto* bay = s->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  const auto written = bay->written(0, 0);
  REQUIRE(written.has_value());

  auto t = boot("super80", {{"switch_b", "true"}, {"accelerate_loaders", "false"}});
  run(*t, 250);
  t->insert_media(slot_of(*t, "tape"), written->image, "saved.csw");
  type(*t, "LOAD \"TEST\"\n");
  run(*t, 1200);
  type(*t, "RUN\n");
  run(*t, 60);
  const auto text = screen_text(*t);
  INFO(text);
  CHECK(text.find("42") != std::string::npos);
}

TEST_CASE("Super-80: port &F0 bit 3 drives the speaker through StereoSynth", "[super80]") {
  if (!have_roms()) {
    SKIP("The Super-80 local firmware is absent");
  }
  auto s = boot("super80");
  run(*s, 250);
  auto* bus = domain(*s, "System Bus");
  const std::vector<std::uint8_t> program = {0xF3,        // DI
                                             0x3E, 0x0A,  // LD A, screen off + relay off + speaker high
                                             0xD3, 0xF0,  // OUT (&F0),A
                                             0x06, 0x40,  // LD B,64
                                             0x10, 0xFE,  // DJNZ self
                                             0x3E, 0x02,  // LD A, screen off + relay off + speaker low
                                             0xD3, 0xF0,  // OUT (&F0),A
                                             0x06, 0x40,  // LD B,64
                                             0x10, 0xFE,  // DJNZ self
                                             0x18, 0xED}; // JR back to 0
  for (std::size_t i = 0; i < program.size(); ++i) {
    bus->poke(i, program[i]);
  }
  type(*s, "G 0000\n");
  int peak = 0;
  for (int f = 0; f < 4; ++f) {
    s->run_frame(s->make_input());
    for (const auto sample : s->core().audio().samples) {
      peak = std::max(peak, std::abs(static_cast<int>(sample)));
    }
  }
  INFO("portF0=" << register_value(*s, "Port F0", 0) << " peak=" << peak);
  CHECK(peak > 100);
}

TEST_CASE("Super-80: 16K, 32K and 48K RAM models boot and offer the MAME ROM versions (local)", "[super80]") {
  if (!have_roms()) {
    SKIP("The Super-80 local firmware is absent");
  }
  for (const char* ram : {"16", "32", "48"}) {
    DYNAMIC_SECTION("ram " << ram) {
      auto s = boot("super80", {{"ram", ram}});
      run(*s, 250);
      INFO(screen_text(*s));
      CHECK(screen_text(*s).find("SUPER-80") != std::string::npos);
    }
  }
  struct Case {
    const char* model;
    const char* bios;
    const char* banner;
  };
  for (const auto& c : {Case{"super80d", "MDS", "Super-80 MDS1"}, Case{"super80d", "MDSUpgraded", "Super-80 MDS1"},
                        Case{"super80m", "V3.7", "Super-80 V3.7"}, Case{"super80m", "8R2", "Super-80  8R2"},
                        Case{"super80m", "8R5", "Super-80  8R5"}, Case{"super80r", "MCEUpgraded", "Super-80 V2.2"}}) {
    DYNAMIC_SECTION(c.model << " " << c.bios) {
      auto s = boot(c.model, {{"bios", c.bios}});
      run(*s, 250);
      INFO(screen_text(*s));
      CHECK(screen_text(*s).find(c.banner) != std::string::npos);
    }
  }
}

TEST_CASE("Super-80: DIP switches read on port &F2 and RAM settings follow them", "[super80]") {
  if (!have_roms()) {
    SKIP("The Super-80 local firmware is absent");
  }
  auto s = boot();
  run(*s, 10);
  CHECK((register_value(*s, "Port F2") & 0xF0) == 0x60); // A on, B off, C off, D on
  auto t = boot("super80", {{"switch_a", "false"}, {"switch_b", "true"}, {"switch_c", "true"}, {"switch_d", "false"}});
  run(*t, 10);
  CHECK((register_value(*t, "Port F2") & 0xF0) == 0x90);
}

TEST_CASE("Super-80: Play Tape and Stop Tape run the deck (local)", "[super80][tape][local]") {
  const auto zip = kCassList / "add.zip";
  if (!have_roms() || !std::filesystem::exists(zip)) {
    SKIP("The Super-80 firmware or the add.wav software-list zip is absent");
  }
  auto s = boot();
  run(*s, 20);
  auto* deck = s->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  s->insert_media(slot_of(*s, "tape"), read_first_zip_entry(zip), "add.wav");
  CHECK(deck->loaded());
  press(*s, {"Play Tape"}, 2);
  CHECK(deck->playing());
  run(*s, 10);
  CHECK(deck->position_seconds() > 0.0);
  press(*s, {"Stop Tape"}, 2);
  CHECK_FALSE(deck->playing());
}

// ---- the R's and V's disks ----

constexpr std::uint64_t kReport = 0x0200; // where tests/roms/super80/disk.dsk writes

void start_disk(host::Session& s, const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  const std::vector<std::uint8_t> image((std::istreambuf_iterator<char>(file)), {});
  s.core().service<emu::MediaBay>()->insert(kFirstDisk, image, path.filename().string());
  run(s, 200);
  press(s, {"Start Disk"});
}

TEST_CASE("Super-80: only the 6845 models have the disk board", "[super80]") {
  if (!have_roms()) {
    SKIP("The Super-80 local firmware is absent");
  }
  CHECK(boot("super80")->core().service<emu::MediaBay>()->slots().size() == kFirstDisk);
  CHECK(boot("super80r")->core().service<emu::MediaBay>()->slots().size() == kFirstDisk + 2);
}

TEST_CASE("Super-80: the drive latch fits drives C and D only when they are set", "[super80]") {
  cores::super80::DiskBoard four(2'000'000, 4);
  four.reset(0);
  four.write(0x3F, 0x10, 0);
  CHECK(four.station().controller().selected_drive() == 2);
  four.write(0x3F, 0x20, 0);
  CHECK(four.station().controller().selected_drive() == 3);

  cores::super80::DiskBoard two(2'000'000, 2);
  two.reset(0);
  two.write(0x3F, 0x10, 0);
  CHECK(two.station().controller().selected_drive() == -1);
  two.write(0x3F, 0x20, 0);
  CHECK(two.station().controller().selected_drive() == -1);
}

TEST_CASE("Super-80: four disk drives add C and D media slots and services", "[super80]") {
  if (!have_roms()) {
    SKIP("The Super-80 local firmware is absent");
  }
  auto s = boot("super80v", {{"disk_drives", "4"}});
  CHECK(s->core().service<emu::MediaBay>()->slots().size() == kFirstDisk + 4);
  CHECK(s->core().service<emu::DiskInfo>()->disk_drives() == 4);
}

TEST_CASE("Super-80: Start Disk starts a disk's system, and a state saved as it reads replays", "[super80]") {
  if (!have_roms()) {
    SKIP("The Super-80 local firmware is absent");
  }
  const auto disk = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/roms/super80/disk.dsk";
  auto a = boot("super80v");
  start_disk(*a, disk);
  run(*a, 20);
  const auto state = a->save_state();
  run(*a, 200);
  std::string report;
  for (std::uint64_t i = 0; i < 7; ++i) {
    report += static_cast<char>(domain(*a, "System Bus")->peek(kReport + i));
  }
  CHECK(report == "STARTED");
  a->load_state(state);
  run(*a, 200);
  const auto expected = a->digest();
  a->load_state(state);
  run(*a, 200);
  CHECK(a->digest() == expected);
}

TEST_CASE("Super-80: CP/M and the Super-80 DOS start from their disks (local)", "[super80][local]") {
  const auto disks = kLocal / "super80/disks";
  if (!have_roms() || !std::filesystem::exists(disks / "cpm.imd")) {
    SKIP("The Super-80 local firmware or disks are absent");
  }
  for (const char* model : {"super80r", "super80v"}) {
    CAPTURE(model);
    auto cpm = boot(model);
    start_disk(*cpm, disks / "cpm.imd");
    run(*cpm, 400);
    CHECK(screen_text(*cpm).find("CP/M 2.2") != std::string::npos);
    auto dos = boot(model);
    start_disk(*dos, disks / "s80dos.imd");
    run(*dos, 400);
    CHECK(screen_text(*dos).find("Super-80 Disk Operating System") != std::string::npos);
  }
}
