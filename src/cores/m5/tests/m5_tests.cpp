// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Sord M5 core: each model boots BASIC-I from its cartridge (local firmware and media); a typed line runs;
// runs are deterministic and savestates replay; cartridges load; a TOSEC tape loads through the monitor's OLD in
// real time and accelerated, to the same memory.

#include "cores/m5/brno.h"
#include "cores/m5/m5_tape.h"
#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/media/media_files.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
const std::filesystem::path kApps =
    kLocal / "m5/tosec/Sord M5 [TOSEC]/Sord M5 - Applications - [BIN] (TOSEC-v2009-09-01_CM)";
const std::filesystem::path kGames =
    kLocal / "m5/tosec/Sord M5 [TOSEC]/Sord M5 - Games - [BIN] (TOSEC-v2009-09-01_CM)";
const std::filesystem::path kCas =
    kLocal / "m5/tosec/Sord M5 [TOSEC]/Sord M5 - Games - [CAS] (TOSEC-v2009-09-01_CM)";

bool have_monitor(const char* id) {
  const auto* f = cores::find_core("m5");
  host::FirmwareManager fw(kLocal / "firmware", {});
  for (const auto& r : f->firmware()) {
    if (r.id == id) {
      return fw.resolve(r).found();
    }
  }
  return false;
}

std::unique_ptr<host::Session> boot(const std::string& model = "Japan",
                                    std::initializer_list<std::pair<const char*, const char*>> settings = {}) {
  const auto* f = cores::find_core("m5");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw(kLocal / "firmware", {});
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", model);
  for (const auto& [k, v] : settings) {
    sync.set_from_string(k, v);
  }
  return std::make_unique<host::Session>(*f, sync, emu::SettingsValues(f->settings_schema()), o);
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void insert(host::Session& s, std::size_t slot, const std::filesystem::path& p) {
  auto* bay = s.core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  auto files = host::read_media_files(p, *bay, slot);
  REQUIRE_FALSE(files.empty());
  bay->insert(slot, std::move(files.front().data), files.front().name);
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

void press(host::Session& s, std::initializer_list<std::string> names, int frames = 4) {
  auto in = s.make_input();
  for (const auto& n : names) {
    const auto b = s.controller().find_button(n);
    REQUIRE(b.has_value());
    if (n.find("Shift") != std::string::npos) {
      in.set_pressed(*b, true);
    }
  }
  s.run_frame(in);
  for (const auto& n : names) {
    in.set_pressed(*s.controller().find_button(n), true);
  }
  for (int i = 0; i < frames; ++i) {
    s.run_frame(in);
  }
  run(s, 3);
}

// Types text on the M5 keyboard: letters print lowercase unshifted, digits and most symbols unshifted, a few
// symbols taken from the shifted legends (+, =, *, " and the like).
void type(host::Session& s, const std::string& text) {
  const auto key = [&](const std::string& k) { press(s, {k}); };
  for (const char c : text) {
    if (c == '\n') {
      key("Key Return");
    } else if (c == ' ') {
      key("Key Space");
    } else if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) {
      press(s, {std::string("Key ") + static_cast<char>(std::toupper(static_cast<unsigned char>(c)))});
    } else if (c == '+') {
      press(s, {"Key Left Shift", "Key Semicolon"});
    } else if (c == '=') {
      press(s, {"Key Left Shift", "Key Minus"});
    } else if (c == '*') {
      press(s, {"Key Left Shift", "Key Colon"});
    } else if (c == '"') {
      press(s, {"Key Left Shift", "Key 2"});
    } else if (c == '(') {
      press(s, {"Key Left Shift", "Key 8"});
    } else if (c == ')') {
      press(s, {"Key Left Shift", "Key 9"});
    } else if (c == ';') {
      key("Key Semicolon");
    } else if (c == ':') {
      key("Key Colon");
    } else if (c == ',') {
      key("Key Comma");
    } else if (c == '.') {
      key("Key Period");
    } else if (c == '/') {
      key("Key Slash");
    } else if (c == '-') {
      key("Key Minus");
    } else {
      key(std::string("Key ") + c);
    }
  }
}

std::string screen_text(host::Session& s) {
  auto* md = s.core().service<emu::MemoryDomains>();
  auto* vram = md->find("VRAM");
  auto* regs = md->find("VDP Registers");
  const int base = (regs->peek(2) << 10) & 0x3C00;
  const int columns = (regs->peek(1) & 0x10) != 0 ? 40 : 32; // the text mode's
  std::string out;
  for (int y = 0; y < 24; ++y) {
    for (int x = 0; x < columns; ++x) {
      const auto c = vram->peek(static_cast<std::uint64_t>(base + y * columns + x));
      out.push_back(c >= 32 && c < 127 ? static_cast<char>(c) : ' ');
    }
    out.push_back('\n');
  }
  return out;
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

// Boots a model with BASIC-I in the cartridge slot and waits for "Ready".
std::unique_ptr<host::Session> boot_basic(
    const std::string& model = "Japan",
    std::initializer_list<std::pair<const char*, const char*>> settings = {}) {
  auto s = boot(model, settings);
  insert(*s, 0, kApps / "BASIC-I (198x)(Sord)(JP).zip");
  const auto idle = s->make_input();
  for (int i = 0; i < 400; ++i) {
    s->run_frame(idle);
    if (screen_text(*s).find("Ready") != std::string::npos) {
      break;
    }
  }
  return s;
}

// The whole CPU-visible memory (the System Bus domain) as one string, for comparing two loads.
std::string bus_memory(host::Session& s) {
  auto* md = s.core().service<emu::MemoryDomains>();
  auto* bus = md->find("System Bus");
  std::string out;
  out.reserve(0x10000);
  for (std::uint64_t a = 0; a < 0x10000; ++a) {
    out.push_back(static_cast<char>(bus->peek(a)));
  }
  return out;
}

// Boots BASIC, inserts a cassette, and types OLD; runs until the tape stops (or `limit` frames).
std::unique_ptr<host::Session> load_tape(const std::filesystem::path& cas, bool accelerate, int limit,
                                         int* frames = nullptr) {
  auto s = boot_basic("Japan", {{"accelerate_loaders", accelerate ? "true" : "false"}});
  auto* deck = s->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  insert(*s, 1, cas);
  type(*s, "old\n");
  const auto idle = s->make_input();
  bool started = false;
  int used = limit;
  for (int frame = 0; frame < limit; ++frame) {
    s->run_frame(idle);
    if (deck->playing()) {
      started = true;
    } else if (started) {
      used = frame; // the monitor turned the motor off: the load ended
      break;
    }
  }
  run(*s, 8);
  if (frames != nullptr) {
    *frames = used;
  }
  return s;
}

} // namespace

TEST_CASE("M5: the launcher shows it", "[m5]") {
  const auto* f = cores::find_core("m5");
  REQUIRE(f != nullptr);
  CHECK(f->info().maker == "Sord");
  CHECK(f->info().id == "m5");
}

TEST_CASE("M5: every model boots BASIC-I to Ready (local)", "[m5][local]") {
  for (const char* model : {"Japan", "Europe"}) {
    INFO(model);
    if (!have_monitor(std::string(model) == "Europe" ? "m5.monitor_eu" : "m5.monitor_jp")) {
      SKIP("the monitor ROM is not in tests/data/local/firmware");
    }
    auto s = boot_basic(model);
    const auto text = screen_text(*s);
    CHECK(text.find("Basic-I") != std::string::npos);
    CHECK(text.find("Ready") != std::string::npos);
  }
}

TEST_CASE("M5: every BASIC cartridge boots to Ready (local)", "[m5][local]") {
  if (!have_monitor("m5.monitor_jp")) {
    SKIP("the monitor ROM is not in tests/data/local/firmware");
  }
  const std::pair<const char*, std::filesystem::path> carts[] = {
      {"BASIC-I", kApps / "BASIC-I (198x)(Sord)(JP).zip"},
      {"BASIC-G", kApps / "BASIC-G (198x)(Sord)(JP).zip"},
      {"BASIC-F", kApps / "BASIC-F (198x)(Sord)(JP).zip"},
      {"BASIC-W", kApps / "BASIC-W (198x)(Sord)(JP).zip"},
  };
  for (const auto& [name, path] : carts) {
    INFO(name);
    if (!std::filesystem::exists(path)) {
      continue;
    }
    auto s = boot("Japan");
    insert(*s, 0, path);
    run(*s, 400);
    CHECK(screen_text(*s).find("Ready") != std::string::npos);
  }
}

TEST_CASE("M5: BASIC runs what is typed (local)", "[m5][local]") {
  if (!have_monitor("m5.monitor_jp")) {
    SKIP("the monitor ROM is not in tests/data/local/firmware");
  }
  auto s = boot_basic();
  REQUIRE(screen_text(*s).find("Ready") != std::string::npos);
  type(*s, "print 2+3\n");
  run(*s, 60);
  const auto text = screen_text(*s);
  INFO(text);
  CHECK(text.find(" 5") != std::string::npos); // " 5" on its own line under the typed line
  CHECK(text.find("Ready") != std::string::npos);
}

TEST_CASE("M5: a BASIC SAVE to a blank tape loads back on a fresh machine (local)", "[m5][local]") {
  if (!have_monitor("m5.monitor_jp")) {
    SKIP("the monitor ROM is not in tests/data/local/firmware");
  }

  auto source = boot_basic("Japan", {{"auto_tape", "false"}});
  REQUIRE(screen_text(*source).find("Ready") != std::string::npos);
  type(*source, "10 PRINT 42\n");
  run(*source, 60);

  auto* deck = source->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  const auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  source->insert_media(1, blank->image, "blank.csw");
  press(*source, {"Record Tape"});
  REQUIRE(deck->tape_recording());
  type(*source, "SAVE \"T\"\n");
  run(*source, 3000);
  press(*source, {"Stop Tape"});
  REQUIRE_FALSE(deck->tape_recording());

  auto* bay = source->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  const auto written = bay->written(1, 0);
  REQUIRE(written.has_value());

  // The loading machine's motor line runs the tape (auto_tape), as the monitor stops it between records.
  auto destination = boot_basic("Japan");
  REQUIRE(screen_text(*destination).find("Ready") != std::string::npos);
  destination->insert_media(1, written->image, "saved.csw");
  type(*destination, "OLD \"T\"\n"); // (BASIC-I loads with OLD; LOAD answers Err 2)
  auto* destination_deck = destination->core().service<emu::TapeDeckStatus>();
  REQUIRE(destination_deck != nullptr);
  const auto idle = destination->make_input();
  bool started = false;
  int frame = 0;
  for (; frame < 4000; ++frame) {
    destination->run_frame(idle);
    if (destination_deck->playing()) {
      started = true;
    } else if (started) {
      break; // the monitor turned the motor off: the load ended
    }
  }
  INFO("load ended at frame " << frame);
  run(*destination, 50);
  type(*destination, "LIST\n");
  run(*destination, 150);
  CHECK(screen_text(*destination).find("10 PRINT 42") != std::string::npos);
  type(*destination, "RUN\n");
  run(*destination, 150);
  const auto text = screen_text(*destination);
  INFO(text);
  CHECK(text.find("42") != std::string::npos);
  CHECK(text.find("Ready") != std::string::npos);
}

TEST_CASE("M5: a run is deterministic and a savestate halfway replays it (local)", "[m5][local]") {
  if (!have_monitor("m5.monitor_jp")) {
    SKIP("the monitor ROM is not in tests/data/local/firmware");
  }
  auto a = boot_basic();
  run(*a, 120);
  const auto state = a->save_state();
  run(*a, 120);
  const auto expected = a->digest();

  auto b = boot_basic();
  run(*b, 240);
  CHECK(b->digest() == expected);

  auto c = boot_basic();
  c->load_state(state);
  run(*c, 120);
  CHECK(c->digest() == expected);
}

TEST_CASE("M5: a game cartridge boots (local)", "[m5][local]") {
  if (!have_monitor("m5.monitor_jp")) {
    SKIP("the monitor ROM is not in tests/data/local/firmware");
  }
  auto s = boot("Japan");
  insert(*s, 0, kGames / "Super Cobra (1981)(Konami)(JP).zip");
  const int before = non_backdrop(*s);
  run(*s, 240);
  INFO(screen_text(*s));
  CHECK(non_backdrop(*s) != before); // the game draws something
}

namespace {

const std::filesystem::path kZac = kCas / "Zac Banic (19xx)(-)[tape].zip";

} // namespace

TEST_CASE("M5: a .cas tape loads in real time through OLD (local)", "[m5][tape][local]") {
  if (!have_monitor("m5.monitor_jp") || !std::filesystem::exists(kZac)) {
    SKIP("the monitor ROM or the tape is not in tests/data/local");
  }
  auto s = load_tape(kZac, false, 4000);
  const auto text = screen_text(*s);
  INFO(text);
  CHECK(text.find("ZACBANIC") != std::string::npos); // the monitor read the file's name
  CHECK(text.find("Err") == std::string::npos);
}

TEST_CASE("M5: an accelerated tape load gives the same memory as a real time one (local)", "[m5][tape][local]") {
  if (!have_monitor("m5.monitor_jp") || !std::filesystem::exists(kZac)) {
    SKIP("the monitor ROM or the tape is not in tests/data/local");
  }
  int real_frames = 0, fast_frames = 0;
  auto real = load_tape(kZac, false, 4000, &real_frames);
  auto fast = load_tape(kZac, true, 4000, &fast_frames);
  const auto real_text = screen_text(*real), fast_text = screen_text(*fast);
  CHECK(real_text.find("ZACBANIC") != std::string::npos);
  CHECK(fast_text.find("ZACBANIC") != std::string::npos);
  INFO("real " << real_frames << ", accelerated " << fast_frames);
  REQUIRE(real_frames > 100);
  CHECK(fast_frames < real_frames); // acceleration really is faster
  // The machine code Zac Banic loads at &7300 (the header's address). Compare the loaded program bytes: the
  // monitor's own work area differs (its counters run for a different number of cycles), but the program must not.
  const auto rm = bus_memory(*real), fm = bus_memory(*fast);
  const std::string sig = "\xcd\x0b\x0e\x21\x20\x7b";
  const auto at = rm.find(sig);
  REQUIRE(at != std::string::npos);
  int diffs = 0;
  for (std::size_t i = at; i < at + 3000 && i < rm.size(); ++i) {
    diffs += rm[i] != fm[i];
  }
  CHECK(diffs == 0);
}

// A hidden survey (local): every .cas in the TOSEC set loaded with OLD, the screen after VITRINE_M5_FRAMES
// (default 900) frames; prints the tape name found, for checking which ones load.
TEST_CASE("M5: survey the tapes (local)", "[.m5tapesurvey]") {
  if (!have_monitor("m5.monitor_jp") || !std::filesystem::exists(kCas)) {
    SKIP("needs the monitor ROM and the TOSEC tapes");
  }
  const char* only = std::getenv("VITRINE_M5_ONLY");
  for (const auto& entry : std::filesystem::directory_iterator(kCas)) {
    const auto name = entry.path().filename().string();
    if (entry.path().extension() != ".zip" || (only != nullptr && name.find(only) == std::string::npos)) {
      continue;
    }
    auto s = load_tape(entry.path(), true, 6000);
    const auto text = screen_text(*s);
    std::string first;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line) && first.size() < 400) {
      if (!line.empty() && line.find_first_not_of(' ') != std::string::npos) {
        first += "[" + line + "]";
      }
    }
    std::fprintf(stderr, "%-58s : %s\n", name.c_str(), first.c_str());
  }
}

// A hidden survey (local): each BASIC cartridge and a couple of games, with each RAM expansion, the screen after
// a few seconds, for checking which boot.
TEST_CASE("M5: survey the cartridges (local)", "[.m5carts]") {
  if (!have_monitor("m5.monitor_jp")) {
    SKIP("needs the monitor ROM");
  }
  const std::pair<const char*, std::filesystem::path> carts[] = {
      {"BASIC-I", kApps / "BASIC-I (198x)(Sord)(JP).zip"},
      {"BASIC-G", kApps / "BASIC-G (198x)(Sord)(JP).zip"},
      {"BASIC-F", kApps / "BASIC-F (198x)(Sord)(JP).zip"},
      {"BASIC-W", kApps / "BASIC-W (198x)(Sord)(JP).zip"},
      {"SuperCobra", kGames / "Super Cobra (1981)(Konami)(JP).zip"},
  };
  for (const char* exp : {"None", "EM5", "64KBI"}) {
    for (const auto& [name, path] : carts) {
      if (!std::filesystem::exists(path)) {
        continue;
      }
      auto s = boot("Japan", {{"expansion", exp}});
      insert(*s, 0, path);
      run(*s, 360);
      std::string lines;
      std::istringstream in(screen_text(*s));
      std::string line;
      int n = 0;
      while (std::getline(in, line) && n < 4) {
        if (line.find_first_not_of(' ') != std::string::npos) {
          lines += "[" + line.substr(0, 20) + "]";
          ++n;
        }
      }
      std::fprintf(stderr, "%-6s %-10s : %s nb=%d\n", exp, name, lines.c_str(), non_backdrop(*s));
    }
  }
}

namespace {

const std::filesystem::path kBasicF = kApps / "BASIC-F (198x)(Sord)(JP).zip";

bool have_fd5() { return have_monitor("m5.fd5"); }

// A formatted FD-5 disk in the unit's raw sector order: 40 cylinders, one side, sixteen 256-byte sectors numbered
// 1-16. Block 0 (and its backup block 7) holds the 128-byte volume descriptor with the geometry table at offset
// 0x1C; blocks 8..12 hold the allocation map (0xFEFF for system/directory blocks 0..29, 0xFFFF for free data
// blocks 30..639); blocks 13..29 are the 64-byte-entry directory; blocks 30..639 are data. This is the layout
// the FD-5 ROM's GEN command lays down (ROM &1653, &1705).
std::vector<std::uint8_t> make_fd5_disk() {
  constexpr std::uint8_t kGeometry[] = {40, 0, 0, 1, 0, 16, 0, 128, 2, 0, 13, 0, 0, 29, 0, 0,
                                        68, 0, 0, 8, 0, 0, 12, 0, 0, 30, 0, 0, 127, 2, 0};
  std::vector<std::uint8_t> raw(40 * 16 * 256, 0);
  std::copy(std::begin(kGeometry), std::end(kGeometry), raw.begin() + 0x1C);
  std::copy(std::begin(kGeometry), std::end(kGeometry), raw.begin() + 7 * 256 + 0x1C);
  auto* map = raw.data() + 8 * 256;
  for (int i = 0; i < 30; ++i) {
    map[2 * i] = 0xFE;
    map[2 * i + 1] = 0xFF;
  }
  for (int i = 30; i < 128; ++i) {
    map[2 * i] = 0xFF;
    map[2 * i + 1] = 0xFF;
  }
  std::fill(raw.begin() + 9 * 256, raw.begin() + 13 * 256, 0xFF);
  return raw;
}

// One 64-byte directory entry (index 0..67) and its first data block. The first 0x2B bytes of the entry are the
// M5-side file header: byte 0 type, bytes 1-9 the name (NUL padded), bytes 10-15 the load address, length and
// entry point of a machine-code file (the layout BASIC-F's RDC returns into &7120). Bytes 0x2C.. of the entry
// are the FD-5's own: first data block at 0x2F, end-of-file block and offset at 0x35 and 0x3B.
void add_fd5_file(std::vector<std::uint8_t>& raw, std::string_view name, std::uint8_t type,
                  const std::vector<std::uint8_t>& data, std::uint16_t load, std::uint16_t entry) {
  constexpr std::uint16_t kFirstDataBlock = 30;
  auto* e = raw.data() + 13 * 256;
  e[0] = 1;
  e[1] = type;
  for (std::size_t i = 0; i < 9 && i < name.size(); ++i) {
    e[2 + i] = static_cast<std::uint8_t>(name[i]);
  }
  e[0x0B] = static_cast<std::uint8_t>(load & 0xFF);
  e[0x0C] = static_cast<std::uint8_t>(load >> 8);
  e[0x0D] = static_cast<std::uint8_t>(data.size() & 0xFF);
  e[0x0E] = static_cast<std::uint8_t>(data.size() >> 8);
  e[0x0F] = static_cast<std::uint8_t>(entry & 0xFF);
  e[0x10] = static_cast<std::uint8_t>(entry >> 8);
  e[0x2F] = static_cast<std::uint8_t>(kFirstDataBlock & 0xFF);
  e[0x30] = static_cast<std::uint8_t>(kFirstDataBlock >> 8);
  e[0x32] = 1; // one block in the file
  e[0x35] = 0; // EOF: block 0, offset data.size() (the file is in the first logical block)
  e[0x36] = 0;
  e[0x3B] = static_cast<std::uint8_t>(data.size());
  // allocation map entry for the block: end of chain
  auto* map = raw.data() + 8 * 256;
  map[2 * kFirstDataBlock] = 0xFD;
  map[2 * kFirstDataBlock + 1] = 0xFF;
  std::copy(data.begin(), data.end(), raw.begin() + kFirstDataBlock * 256);
}

// The boot file's program: sets the VDP to Graphic I (name table &1800, colour table &2000, pattern table &0000,
// white on dark blue), fills the name table with character &41 drawn as an X, writes 5Ah to &7AAB and loops.
const std::vector<std::uint8_t> kBootProgram = {
    0xF3, 0x21, 0x58, 0x78, 0x06, 0x08, 0x0E, 0x00, 0x7E, 0xD3, 0x11, 0x79, 0xF6, 0x80, 0xD3, 0x11,
    0x23, 0x0C, 0x10, 0xF4, 0x3E, 0x08, 0xD3, 0x11, 0x3E, 0x42, 0xD3, 0x11, 0x21, 0x50, 0x78, 0x06,
    0x08, 0x7E, 0xD3, 0x10, 0x23, 0x10, 0xFA, 0xAF, 0xD3, 0x11, 0x3E, 0x60, 0xD3, 0x11, 0x06, 0x20,
    0x3E, 0xF4, 0xD3, 0x10, 0x10, 0xFC, 0xAF, 0xD3, 0x11, 0x3E, 0x58, 0xD3, 0x11, 0x01, 0x00, 0x03,
    0x3E, 0x41, 0xD3, 0x10, 0x0B, 0x78, 0xB1, 0x20, 0xF7, 0x3E, 0x5A, 0x32, 0xAB, 0x7A, 0x18, 0xFE,
    0x81, 0x42, 0x24, 0x18, 0x18, 0x24, 0x42, 0x81, 0x00, 0xE0, 0x06, 0x80, 0x00, 0x36, 0x07, 0xF4};

std::unique_ptr<host::Session> boot_fd5(std::vector<std::uint8_t> disk, bool boot_file = true) {
  auto s = boot("Japan", {{"fd5", "true"}});
  insert(*s, 0, kBasicF);
  if (boot_file) {
    add_fd5_file(disk, "*BOOT*", 0x02, kBootProgram, 0x7800, 0x7800);
  }
  auto* bay = s->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  bay->add(2, std::move(disk), "fd5.dsk");
  return s;
}

std::string m5_bus(host::Session& s) {
  auto* md = s.core().service<emu::MemoryDomains>();
  auto* bus = md->find("System Bus");
  std::string out;
  out.reserve(0x10000);
  for (std::uint64_t a = 0; a < 0x10000; ++a) {
    out.push_back(static_cast<char>(bus->peek(a)));
  }
  return out;
}

} // namespace

TEST_CASE("M5: the FD-5 is a sync setting and its media slot (local)", "[m5][fd5][local]") {
  if (!have_monitor("m5.monitor_jp") || !have_fd5()) {
    SKIP("monitor or FD-5 ROM not in tests/data/local/firmware");
  }
  auto s = boot_fd5(make_fd5_disk(), false);
  auto* bay = s->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  REQUIRE(bay->slots().size() == 3);
  CHECK(bay->slots()[2].id == "disk");
  CHECK(std::find(bay->slots()[2].extensions.begin(), bay->slots()[2].extensions.end(), "dsk") !=
        bay->slots()[2].extensions.end());
  CHECK(std::find(bay->slots()[2].extensions.begin(), bay->slots()[2].extensions.end(), "img") !=
        bay->slots()[2].extensions.end());
  CHECK(std::find(bay->slots()[2].extensions.begin(), bay->slots()[2].extensions.end(), "edsk") !=
        bay->slots()[2].extensions.end());
  CHECK(bay->current(2).has_value());
  auto* act = s->core().service<emu::DriveActivity>();
  REQUIRE(act != nullptr);
  REQUIRE(act->drives().size() == 1);
  CHECK(act->drives()[0].kind == "3inch");
  CHECK(act->drives()[0].disk);
  auto* info = s->core().service<emu::DiskInfo>();
  REQUIRE(info != nullptr);
  CHECK(info->disk_drives() == 1);
  CHECK(info->disk_report(0).has_value());
  if (auto r = info->disk_report(0); r) {
    CHECK(r->cylinders == 40);
    CHECK(r->sides == 1);
    CHECK(r->layout == "16 sectors of 256 bytes");
    CHECK(r->filesystem == "FD-5 DOS");
    CHECK(r->files.empty());
    CHECK(r->free_bytes == 610 * 256);
  }
}

TEST_CASE("M5: the FD-5's ROM runs and loads and runs a boot file from a disk in its format (local)",
          "[m5][fd5][local]") {
  if (!have_monitor("m5.monitor_jp") || !have_fd5()) {
    SKIP("monitor or FD-5 ROM not in tests/data/local/firmware");
  }
  auto s = boot_fd5(make_fd5_disk());
  auto* md = s->core().service<emu::MemoryDomains>();
  auto* fd5_ram = md->find("FD-5 RAM");
  auto* fd5_rom = md->find("FD-5 ROM");
  REQUIRE(fd5_ram != nullptr);
  REQUIRE(fd5_rom != nullptr);
  // The FD-5 ROM is mapped 0..&3FFF and runs its own Z80; its startup copies its geometry table to &C31C
  // (40 tracks, 1 side, 16 sectors, 640 blocks, directory 13..29).
  CHECK(fd5_rom->size() == 0x4000);
  CHECK(fd5_rom->peek(0) == 0x3E);
  CHECK(fd5_rom->peek(1) == 0x00);
  run(*s, 300);
  // The M5's BASIC-F opens "*BOOT*" (OPN/RDC/RBI), reads its 256-byte block through the FD-5's uPD765 into
  // &7800 and jumps to it; the program leaves 5Ah at &7AAB and draws its Xs.
  const auto bus = m5_bus(*s);
  CHECK(static_cast<std::uint8_t>(bus[0x7AAB]) == 0x5A);
  CHECK(static_cast<std::uint8_t>(bus[0x7800]) == 0xF3);
  auto* act = s->core().service<emu::DriveActivity>();
  REQUIRE(act != nullptr);
  REQUIRE(act->drives().size() == 1);
  CHECK(act->drives()[0].motor);
  CHECK(act->drives()[0].steps > 0);
  auto* timer = s->core().service<emu::TapeDeckStatus>();
  CHECK(timer != nullptr);
  auto* light = s->core().service<emu::DriveLight>();
  REQUIRE(light != nullptr);
  CHECK((light->light_label() == "Disk" || light->light_label() == "Tape"));
}

TEST_CASE("M5: a SAVE to the FD-5 writes back through MediaBay and into savestates (local)", "[m5][fd5][local]") {
  if (!have_monitor("m5.monitor_jp") || !have_fd5()) {
    SKIP("monitor or FD-5 ROM not in tests/data/local/firmware");
  }
  auto s = boot_fd5(make_fd5_disk(), false);
  run(*s, 400);
  REQUIRE(screen_text(*s).find("Ready") != std::string::npos);
  type(*s, "10 print \"hi\"\n");
  type(*s, "save \"test\"\n");
  run(*s, 500);
  auto* bay = s->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  const auto written = bay->written(2, 0);
  REQUIRE(written.has_value());
  CHECK(written->extension == "dsk");
  CHECK(written->image.size() == 40 * 16 * 256);
  // The saved disk has a directory entry for TEST (the M5's file name), and the data in block 30.
  const std::string dir(reinterpret_cast<const char*>(written->image.data() + 13 * 256),
                        static_cast<std::size_t>(17 * 256));
  auto test_name = dir.find("TEST");
  if (test_name == std::string::npos) {
    test_name = dir.find("test");
  }
  CHECK(test_name != std::string::npos);
  auto* info = s->core().service<emu::DiskInfo>();
  REQUIRE(info != nullptr);
  if (auto r = info->disk_report(0); r) {
    CHECK(r->filesystem == "FD-5 DOS");
    REQUIRE(r->files.size() == 1);
    CHECK(r->files[0].name == "test");
    CHECK(r->files[0].size == 12);
    CHECK(r->free_bytes == 609 * 256);
  }
  bool data_written = false;
  for (std::size_t i = 30 * 256; i < 31 * 256; ++i) {
    data_written = data_written || written->image[i] != 0;
  }
  CHECK(data_written);
  // A state saved after the save carries the disk's written tracks and a reload replays them.
  const auto state = s->save_state();
  s->load_state(state);
  const auto again = bay->written(2, 0);
  REQUIRE(again.has_value());
  CHECK(again->image == written->image);
  // Reset the machine; the FD-5's disk remains in its drive and still has TEST on it.
  {
    auto in = s->make_input();
    const auto b = s->controller().find_button("Reset");
    REQUIRE(b.has_value());
    in.set_pressed(*b, true);
    s->run_frame(in);
    in.set_pressed(*b, false);
    s->run_frame(in);
  }
  run(*s, 300);
  REQUIRE(screen_text(*s).find("Ready") != std::string::npos);
  // The monitor has rebooted BASIC-F; LOAD reads the saved program back from the FD-5.
  type(*s, "old \"test\"\n");
  run(*s, 300);
  type(*s, "list\n");
  run(*s, 100);
  CHECK(screen_text(*s).find("10 print \"hi\"") != std::string::npos);
  const auto after_reset = bay->written(2, 0);
  REQUIRE(after_reset.has_value());
  CHECK(after_reset->image == written->image);
}

TEST_CASE("M5: a run with the FD-5 fitted is deterministic and a savestate halfway replays it (local)",
          "[m5][fd5][local]") {
  if (!have_monitor("m5.monitor_jp") || !have_fd5()) {
    SKIP("monitor or FD-5 ROM not in tests/data/local/firmware");
  }
  auto a = boot_fd5(make_fd5_disk());
  run(*a, 120);
  const auto state = a->save_state();
  run(*a, 120);
  const auto expected = a->digest();

  auto b = boot_fd5(make_fd5_disk());
  run(*b, 240);
  CHECK(b->digest() == expected);

  auto c = boot_fd5(make_fd5_disk());
  c->load_state(state);
  run(*c, 120);
  CHECK(c->digest() == expected);
}

namespace {

const std::filesystem::path kDlabi = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/m5/dlabi";

bool have_all(std::initializer_list<const char*> ids) {
  return std::ranges::all_of(ids, [](const char* id) { return have_monitor(id); });
}

// Runs until the screen shows `text`.
bool shows(host::Session& s, std::string_view text, int frames = 600) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
    if (screen_text(s).find(text) != std::string::npos) {
      return true;
    }
  }
  UNSCOPED_INFO(screen_text(s));
  return false;
}

std::vector<std::uint8_t> brno_disk() {
  const auto file = kDlabi / "mame/unpacked/brno_boot_cpm.dsk";
  return std::filesystem::exists(file) ? read_file(file) : std::vector<std::uint8_t>{};
}

} // namespace

TEST_CASE("M5: the 64KBF module has BASIC-F in it (local)", "[m5][m5modules][local]") {
  if (!have_all({"m5.monitor_eu", "m5.basic_f"})) {
    SKIP("the ROMs aren't in tests/data/local/firmware");
  }
  auto s = boot("Europe", {{"expansion", "64KBF"}});
  REQUIRE(shows(*s, "Basic-F"));
  type(*s, "print 6*7\n");
  CHECK(shows(*s, "42", 60));
}

TEST_CASE("M5: the 64KRX module's menu starts its BASICs (local)", "[m5][m5modules][local]") {
  if (!have_all({"m5.monitor_eu", "m5.basic_i", "m5.krx_2", "m5.krx_4", "m5.basic_g", "m5.krx_6", "m5.krx_7"})) {
    SKIP("the ROMs aren't in tests/data/local/firmware");
  }
  SECTION("Sord's") {
    auto s = boot("Europe", {{"expansion", "64KRX"}});
    REQUIRE(shows(*s, "BOOT"));
    press(*s, {"Key Return"});
    CHECK(shows(*s, "BASIC G"));
  }
  SECTION("MSX BASIC") {
    auto s = boot("Europe", {{"expansion", "64KRX-MSX"}});
    REQUIRE(shows(*s, "MSX"));
    run(*s, 30);
    for (int i = 0; i < 3; ++i) {
      press(*s, {"Key Slash"});
      run(*s, 10);
    }
    press(*s, {"Key Return"});
    CHECK(shows(*s, "MSX BASIC version"));
  }
}

TEST_CASE("M5: the Brno board's serial and parallel ports", "[m5][brno][io]") {
  cores::m5::BrnoBoard board(3'579'545);
  board.reset(0);

  CHECK(board.read(0x61, 0) == (vitrine::devices::I8251::kTransmitReady | vitrine::devices::I8251::kTransmitEmpty));

  board.write(0x61, 0x4E, 0); // async, 8 data bits, even parity, one stop bit
  board.write(0x61, vitrine::devices::I8251::kTransmitEnable, 0);
  board.write(0x60, 0xA5, 0);
  CHECK((board.read(0x61, 0) & vitrine::devices::I8251::kTransmitReady) != 0);

  board.write(0x73, 0x80, 0); // mode 0: ports A, B and C outputs
  board.write(0x70, 0x5A, 0);
  board.write(0x71, 0xA5, 0);
  board.write(0x72, 0x3C, 0);
  CHECK(board.read(0x70, 0) == 0x5A);
  CHECK(board.read(0x71, 0) == 0xA5);
  CHECK(board.read(0x72, 0) == 0x3C);
}

TEST_CASE("M5: the Brno board starts CP/M from its disk (local)", "[m5][m5modules][local]") {
  const auto disk = brno_disk();
  if (disk.empty() || !have_all({"m5.monitor_eu", "m5.brno"})) {
    SKIP("the ROMs or the disk aren't in tests/data/local");
  }
  auto s = boot("Europe", {{"expansion", "Brno"}});
  auto* bay = s->core().service<emu::MediaBay>();
  bay->add(2, disk, "brno.dsk");
  run(*s, 150);
  press(*s, {"Key Return"});
  run(*s, 100);
  press(*s, {"Key Return"});
  REQUIRE(shows(*s, "A>"));
  type(*s, "dir c:\n");
  REQUIRE(shows(*s, "PACMAN"));
  run(*s, 200); // it takes no keys while the disk turns

  SECTION("a state goes on as the machine did") {
    const auto state = s->save_state();
    type(*s, "c:\nmsx pacman\n");
    run(*s, 400);
    const auto digest = s->digest();
    s->load_state(state);
    type(*s, "c:\nmsx pacman\n");
    run(*s, 400);
    CHECK(s->digest() == digest);
  }
  SECTION("a file copied to its disk is there after a restart") {
    for (const char* line : {"c:\n", "ren zzz.msx=chess.msx\n", "dir z*.*\n"}) {
      type(*s, line);
      run(*s, 200);
    }
    REQUIRE(shows(*s, "ZZZ"));
    run(*s, 200); // the motor stops
    const auto written = bay->written(2, 0);
    REQUIRE(written.has_value());
    auto again = boot("Europe", {{"expansion", "Brno"}});
    again->core().service<emu::MediaBay>()->add(2, written->image, "brno." + written->extension);
    run(*again, 150);
    press(*again, {"Key Return"});
    run(*again, 100);
    press(*again, {"Key Return"});
    REQUIRE(shows(*again, "A>"));
    type(*again, "dir c:z*.*\n");
    CHECK(shows(*again, "ZZZ"));
  }
}

TEST_CASE("M5: Sord's own FD-5 disk runs (local)", "[m5][fd5][local]") {
  const auto file = kLocal / "m5/fd5/fd5_gen.dsk";
  if (!std::filesystem::exists(file) || !have_all({"m5.monitor_jp", "m5.basic_f"}) || !have_fd5()) {
    SKIP("the ROMs or the disk aren't in tests/data/local");
  }
  auto s = boot("Japan", {{"expansion", "64KBI"}, {"fd5", "true"}});
  insert(*s, 0, kBasicF);
  s->core().service<emu::MediaBay>()->add(2, read_file(file), "fd5.dsk");
  REQUIRE(shows(*s, "Ready"));
  type(*s, "old \"init\"\n");
  run(*s, 200);
  type(*s, "run\n");
  CHECK(shows(*s, "Init Program", 1500));
}

TEST_CASE("M5: one side of a cassette kept as a file for each program is one tape", "[m5]") {
  const auto cas = [](std::uint8_t mark) {
    std::vector<std::uint8_t> d{'S', 'O', 'R', 'D', 'M', '5', 0, 'x', 0, 0, 0, 0, 0, 0, 0, 0, 0x48, 0x1F};
    d.resize(d.size() + 31, mark);
    d.push_back(0);
    return d;
  };
  const auto one = cas(1), two = cas(2), ten = cas(10);
  const std::vector<emu::NamedFile> side{{"side/", {}}, {"side/10_C.CM.cas", ten}, {"side/1_A.BF.cas", one}, {"side/2_B.VM.cas", two}};
  const auto joined = cores::m5::join_m5_cas(side);
  REQUIRE(joined.has_value());
  REQUIRE(joined->size() == 16 + 3 * 34);
  CHECK((*joined)[16 + 2] == 1);
  CHECK((*joined)[16 + 34 + 2] == 2);
  CHECK((*joined)[16 + 68 + 2] == 10);
  CHECK(cores::m5::read_m5_cas(*joined, 560.0).size() == 3);
  const std::vector<emu::NamedFile> games{{"Pooyan.cas", one}, {"Gutang.cas", two}};
  CHECK_FALSE(cores::m5::join_m5_cas(games).has_value());
}
