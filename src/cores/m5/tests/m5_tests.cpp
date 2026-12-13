// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Sord M5 core: each model boots BASIC-I from its cartridge (local firmware and media); a typed line runs;
// runs are deterministic and savestates replay; cartridges load; a TOSEC tape loads through the monitor's OLD in
// real time and accelerated, to the same memory.

#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/media/media_files.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <sstream>
#include <memory>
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
  const int base = (regs->peek(3) << 10) & 0x3C00;
  std::string out;
  for (int y = 0; y < 24; ++y) {
    for (int x = 0; x < 32; ++x) {
      const auto c = vram->peek(static_cast<std::uint64_t>(base + y * 32 + x));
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
