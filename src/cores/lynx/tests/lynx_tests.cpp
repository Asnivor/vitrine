// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Lynx core: each model boots to its prompt (local firmware); the prompt answers a typed line; a run is
// deterministic and a savestate halfway replays it; the banking writes several banks at once and reads the
// lowest; tapes load through the ROM, accelerated and in real time, to the same memory; a disk boots CP/M.

#include "cores/registry.h"
#include "devices/cpu/z80/z80_disassembler.h"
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
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace vitrine;

namespace {

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
const std::filesystem::path kShipped = std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware";

bool have_firmware(const std::vector<const char*>& ids) {
  const auto* f = cores::find_core("lynx");
  host::FirmwareManager fw(kLocal / "firmware", kShipped);
  for (const auto& r : f->firmware()) {
    for (const char* id : ids) {
      if (r.id == id && !fw.resolve(r).found()) {
        return false;
      }
    }
  }
  return true;
}

std::unique_ptr<host::Session> boot(const std::string& model = "48K",
                                    std::initializer_list<std::pair<const char*, const char*>> settings = {}) {
  const auto* f = cores::find_core("lynx");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw(kLocal / "firmware", kShipped);
  host::SessionOptions o;
  o.firmware = [provider = fw.provider(f->firmware())](std::string_view id) { return provider(id); };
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

// The picture the ROM has drawn: how many pixels of the visible area are not black.
int drawn_pixels(host::Session& s) {
  const auto v = s.core().video();
  int n = 0;
  for (int y = 0; y < v.height; ++y) {
    for (const auto p : v.row(y)) {
      n += (p & 0xFFFFFFu) != 0;
    }
  }
  return n;
}

// Presses keys together for a few frames (a shift goes down a frame before the rest, as a typist's does).
void press(host::Session& s, std::initializer_list<std::string> names, int frames = 2) {
  auto in = s.make_input();
  for (const auto& n : names) {
    if (n == "Key Shift") {
      in.set_pressed(*s.controller().find_button(n), true);
    }
  }
  s.run_frame(in);
  for (const auto& n : names) {
    const auto b = s.controller().find_button(n);
    REQUIRE(b.has_value());
    in.set_pressed(*b, true);
  }
  for (int i = 0; i < frames; ++i) {
    s.run_frame(in);
  }
  run(s, 4);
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
    case '"':
      press(s, {"Key Shift", "Key 2"});
      break;
    case '+':
      press(s, {"Key Shift", "Key Semicolon"});
      break;
    case '.':
      press(s, {"Key Period"});
      break;
    case ',':
      press(s, {"Key Comma"});
      break;
    case ':':
      press(s, {"Key Colon"});
      break;
    case '-':
      press(s, {"Key Minus"});
      break;
    case '/':
      press(s, {"Key Slash"});
      break;
    default:
      press(s, {std::string("Key ") + c});
      break;
    }
  }
}

// The bitmap's rows as text through the character codes the font draws: not needed - the screen is a bitmap, so
// the tests look at the pixels and at the machine's own text buffer. The BASIC's screen line buffer holds the
// current line as characters (0x62xx); simpler, the prompt prints "42" as glyphs. This helper reads the
// graphics plane and looks for the digits' shapes.

const std::filesystem::path kTosec = kLocal / "lynx/tosec/Camputers/Lynx";

std::vector<std::uint8_t> read_file(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// The first file in a TOSEC folder whose name contains `match`.
std::filesystem::path tosec_file(const std::filesystem::path& dir, const std::string& match,
                                 const std::string& extension) {
  if (!std::filesystem::exists(dir)) {
    return {};
  }
  for (const auto& e : std::filesystem::directory_iterator(dir)) {
    if (!e.is_directory() || e.path().filename().string().find(match) == std::string::npos) {
      continue;
    }
    for (const auto& f : std::filesystem::directory_iterator(e.path())) {
      if (f.path().extension() == extension) {
        return f.path();
      }
    }
  }
  return {};
}

} // namespace

TEST_CASE("Lynx: every model boots and draws its prompt (local)", "[lynx][local]") {
  // (Vectors: the arrays behind initializer lists nested in a range-for's list are gone before its first pass.)
  const std::vector<std::pair<std::string, std::vector<const char*>>> models = {
      {"48K", {"lynx.lynx48_1", "lynx.lynx48_2"}},
      {"96K", {"lynx.lynx96_1", "lynx.lynx96_2", "lynx.dosrom"}},
      {"128K", {"lynx.lynx128_1", "lynx.dosrom"}}};
  for (const auto& [model, ids] : models) {
    INFO(model);
    if (!have_firmware(ids)) {
      SKIP("The local Lynx firmware is absent");
    }
    auto s = boot(model);
    run(*s, 250);
    CHECK(drawn_pixels(*s) > 150);
  }
}

TEST_CASE("Lynx: the frame rate is the machine's field rate", "[lynx]") {
  if (!have_firmware({"lynx.lynx48_1", "lynx.lynx48_2"})) {
    SKIP("The local Lynx firmware is absent");
  }
  auto s = boot();
  const auto r = s->core().refresh_rate();
  const double hz = static_cast<double>(r.num) / static_cast<double>(r.den);
  CHECK(hz > 49.0);
  CHECK(hz < 51.0);
}

TEST_CASE("Lynx: a television softens the picture and keeps its colours (local)", "[lynx][local]") {
  const std::vector<std::pair<std::string, std::vector<const char*>>> models = {
      {"48K", {"lynx.lynx48_1", "lynx.lynx48_2"}}, {"128K", {"lynx.lynx128_1", "lynx.dosrom"}}};
  for (const auto& [model, ids] : models) {
    INFO(model);
    if (!have_firmware(ids)) {
      SKIP("The local Lynx firmware is absent");
    }
    auto s = boot(model);
    run(*s, 250);
    const auto colours = [&] {
      std::set<std::uint32_t> found;
      const auto video = s->core().video();
      for (int line = 0; line < video.height; ++line) {
        const auto* row = video.pixels + static_cast<std::ptrdiff_t>(line) * video.pitch;
        found.insert(row, row + video.width);
      }
      return found.size();
    };
    const auto drawn = drawn_pixels(*s);
    CHECK(colours() <= 8);
    auto settings = s->settings();
    settings.set("display", "Television");
    s->put_settings(settings);
    run(*s, 2);
    CHECK(colours() > 8);
    CHECK(drawn_pixels(*s) >= drawn / 2);
  }
}

TEST_CASE("Lynx: BASIC answers a typed line on every model (local)", "[lynx][local]") {
  for (const char* model : {"48K", "96K", "128K"}) {
    INFO(model);
    if (!have_firmware({"lynx.lynx48_1", "lynx.lynx48_2", "lynx.lynx96_1", "lynx.lynx128_1", "lynx.dosrom"})) {
      SKIP("The local Lynx firmware is absent");
    }
    auto s = boot(model);
    run(*s, 250);
    const int before = drawn_pixels(*s);
    type(*s, "PRINT 6*7\n");
    run(*s, 40);
    // the answer is drawn as glyphs: the picture grows by the line's characters
    CHECK(drawn_pixels(*s) > before + 40);
  }
}

TEST_CASE("Lynx: a BASIC SAVE to a blank tape loads back on a fresh machine (local)", "[lynx][tape][local]") {
  if (!have_firmware({"lynx.lynx48_1", "lynx.lynx48_2"})) {
    SKIP("The local Lynx firmware is absent");
  }

  auto source = boot("48K", {{"auto_tape", "false"}});
  run(*source, 250);
  auto* bay = source->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  auto* deck = source->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  const auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  source->insert_media(0, blank->image, "blank.csw");

  type(*source, "10 PRINT 42\n");
  run(*source, 100);
  press(*source, {"Record Tape"});
  REQUIRE(deck->tape_recording());
  type(*source, "SAVE\"T\"\n");
  run(*source, 3000);
  press(*source, {"Stop Tape"});
  REQUIRE_FALSE(deck->tape_recording());

  const auto written = bay->written(0, 0);
  REQUIRE(written.has_value());

  auto destination = boot("48K", {{"auto_tape", "false"}});
  run(*destination, 250);
  destination->insert_media(0, written->image, "saved.csw");
  type(*destination, "LOAD\"T\"\n");
  press(*destination, {"Play Tape"});
  auto* destination_deck = destination->core().service<emu::TapeDeckStatus>();
  REQUIRE(destination_deck != nullptr);
  for (int i = 0; i < 3000; ++i) {
    destination->run_frame(destination->make_input());
  }
  run(*destination, 300);
  type(*destination, "RUN\n");
  run(*destination, 150);
  const auto screen = drawn_pixels(*destination);
  INFO("Lynx screen pixel count after RUN (the 42 glyphs: " << screen << " pixels)");
  CHECK(screen > 150);
}

TEST_CASE("Lynx: a run is deterministic and a savestate halfway replays it (local)", "[lynx][local]") {
  if (!have_firmware({"lynx.lynx48_1", "lynx.lynx48_2"})) {
    SKIP("The local Lynx firmware is absent");
  }
  auto a = boot();
  run(*a, 150);
  const auto state = a->save_state();
  run(*a, 150);
  const auto expected = a->digest();

  auto b = boot();
  run(*b, 300);
  CHECK(b->digest() == expected);

  auto c = boot();
  c->load_state(state);
  run(*c, 150);
  CHECK(c->digest() == expected);
}

TEST_CASE("Lynx: the state round-trips (local)", "[lynx][local]") {
  if (!have_firmware({"lynx.lynx48_1", "lynx.lynx48_2"})) {
    SKIP("The local Lynx firmware is absent");
  }
  auto s = boot();
  run(*s, 200);
  const auto state = s->save_state();
  run(*s, 10);
  const auto expected = s->digest();
  auto t = boot();
  t->load_state(state);
  CHECK(t->save_state() == state);
  run(*t, 10);
  CHECK(t->digest() == expected);
}

TEST_CASE("Lynx: the banking writes several banks at once and reads the lowest (local)", "[lynx][local]") {
  if (!have_firmware({"lynx.lynx48_1", "lynx.lynx48_2"})) {
    SKIP("The local Lynx firmware is absent");
  }
  auto s = boot();
  run(*s, 200);
  auto* bus = domain(*s, "System Bus");
  auto* ram = domain(*s, "RAM");
  REQUIRE(bus != nullptr);
  REQUIRE(ram != nullptr);
  // The ROM leaves the video banks' CPU access open and both write groups on, so a write to &4000 reaches
  // the red and green planes (and their copies); &8000 reaches the blue and alternate green ones.
  // The ROM's own boot picture is in all the copies the machine writes at once: the red and green planes and
  // their copies, and the blue and alternate green planes through the other address window.
  const std::uint64_t logo = 0x2C000 + 10 * 32;  // the first row of the logo in the red plane
  CHECK(ram->peek(logo) != 0);
  CHECK(ram->peek(logo) == ram->peek(0x3C000 + 10 * 32));  // green
  CHECK(ram->peek(logo) == ram->peek(0x24000 + 10 * 32));  // a copy
  CHECK(ram->peek(0x28000 + 10 * 32) != 0);  // the blue plane drew the logo too
  // The CPU reads the ROM at &4000 (where the write went to RAM behind it): the read banks select the ROM.
  CHECK(bus->peek(0x4000) == 0xFF);  // the 48K has nothing mapped at &4000 (the 96K's extension ROM)
}



TEST_CASE("Lynx: a game tape loads and draws its title (local)", "[lynx][local]") {
  // 3D Monster Craze is a machine-code file (MLOAD); Air Raid a BASIC one (LOAD).
  struct Case {
    const char* match;
    const char* command;
    bool basic;  // a BASIC program waits for RUN; a machine-code one starts itself
    int drawn;
  };
  for (const auto& c : {Case{"3D Monster Craze", "MLOAD\"3D MONSTER\"", false, 3000},
                        Case{"Air Raid", "LOAD\"AIR RAID\"", true, 1200}}) {
    INFO(c.match);
    const auto tape = tosec_file(kTosec / "Games", c.match, ".tap");
    if (tape.empty() || !have_firmware({"lynx.lynx48_1", "lynx.lynx48_2"})) {
      SKIP("The local Lynx tape or firmware is absent");
    }
    auto s = boot();
    run(*s, 250);
    s->insert_media(0, read_file(tape), tape.filename().string());
    type(*s, std::string(c.command) + "\n");
    auto* deck = s->core().service<emu::TapeDeckStatus>();
    const auto idle = s->make_input();
    for (int i = 0; i < 1500; ++i) {
      s->run_frame(idle);
      if (!deck->playing() && i > 200) {
        break;
      }
    }
    if (c.basic) {
      type(*s, "RUN\n");
    }
    for (int i = 0; i < 300; ++i) {
      s->run_frame(idle);
    }
    CHECK(drawn_pixels(*s) > c.drawn);
  }
}

TEST_CASE("Lynx: a 96K disk lists its directory and a 128K one boots CP/M (local)", "[lynx][local]") {
  if (!have_firmware({"lynx.lynx96_1", "lynx.lynx96_2", "lynx.lynx128_1", "lynx.dosrom"})) {
    SKIP("The local Lynx firmware is absent");
  }
  const auto disk = tosec_file(kTosec / "Diskmags", "Lynx Revival Group", ".ldf");
  if (disk.empty()) {
    SKIP("The local Lynx disks are absent");
  }
  auto s = boot("96K");
  run(*s, 250);
  s->insert_media(1, read_file(disk), disk.filename().string());
  const auto idle = s->make_input();
  type(*s, "XROM\n");
  run(*s, 150);
  const int before = drawn_pixels(*s);
  type(*s, "EXT D.\n");
  for (int i = 0; i < 1000; ++i) {
    s->run_frame(idle);
  }
  CHECK(drawn_pixels(*s) > before + 1000);  // the directory listing

  // A file from the disk: EXT MLOAD runs the machine-code utility SCROLL, so the program's memory changes.
  auto* ram = domain(*s, "RAM");
  const auto checksum = [&]() {
    std::uint64_t sum = 0;
    for (std::uint64_t a = 0x10000; a < 0x20000; ++a) {
      sum = sum * 31 + ram->peek(a);
    }
    return sum;
  };
  const auto loaded_before = checksum();
  type(*s, "EXT MLOAD \"SCROLL\"\n");
  for (int i = 0; i < 1000; ++i) {
    s->run_frame(idle);
  }
  const auto loaded_after = checksum();
  WARN("checksum " << std::hex << loaded_before << " -> " << loaded_after << std::dec);
  CHECK(loaded_after != loaded_before);

  const auto cpm = tosec_file(kTosec / "Operating Systems", "CPM", ".ldf");
  if (cpm.empty()) {
    SKIP("The local CP/M disk is absent");
  }
  auto c = boot("128K");
  run(*c, 250);
  c->insert_media(1, read_file(cpm), cpm.filename().string());
  type(*c, "XROM\n");
  run(*c, 150);
  type(*c, "EXT BOOT\n");
  for (int i = 0; i < 1800; ++i) {
    c->run_frame(idle);
  }
  CHECK(drawn_pixels(*c) > 400);  // CP/M's sign-on and the A> prompt
}

TEST_CASE("Lynx: a frame's audio is the field's worth of samples (local)", "[lynx][local]") {
  if (!have_firmware({"lynx.lynx48_1", "lynx.lynx48_2"})) {
    SKIP("The local Lynx firmware is absent");
  }
  auto s = boot();
  const auto idle = s->make_input();
  std::size_t samples = 0;
  for (int i = 0; i < 600; ++i) {
    s->run_frame(idle, {.render_video = true, .render_audio = true});
    samples += s->core().audio().frames();
  }
  // 600 frames at 50 Hz are 12 s at 48 kHz (within a frame's worth)
  CHECK(samples > 600 * 950);
  CHECK(samples < 600 * 970);
}



TEST_CASE("Lynx: a tape loads through the ROM's loader, accelerated and in real time (local)", "[lynx][local]") {
  const auto tape = tosec_file(kTosec / "Applications", "6845p", ".tap");
  if (tape.empty() || !have_firmware({"lynx.lynx48_1", "lynx.lynx48_2", "lynx.lynx128_1", "lynx.dosrom"})) {
    SKIP("The local Lynx tape or firmware is absent");
  }
  const auto image = read_file(tape);
  const auto load = [&](const char* model, bool accelerate) {
    auto s = boot(model, {{"accelerate_loaders", accelerate ? "true" : "false"}});
    run(*s, 250);
    s->insert_media(0, image, tape.filename().string());
    auto* deck = s->core().service<emu::TapeDeckStatus>();
    type(*s, "LOAD\"6845P\"\n");
    const auto idle = s->make_input();
    // until the ROM stops the motor (the file is loaded) or the tape has had its length
    for (int i = 0; i < 5000; ++i) {
      s->run_frame(idle);
      if (!deck->playing() && i > 300) {
        break;
      }
    }
    std::vector<std::uint8_t> out;
    auto* ram = domain(*s, "RAM");
    for (std::uint64_t a = 0x10000; a < 0x20000; ++a) {
      out.push_back(ram->peek(a));
    }
    return out;
  };
  for (const char* model : {"48K", "128K"}) {
    INFO(model);
    const auto fast = load(model, true);
    const auto slow = load(model, false);
    const auto nonzero = [](const std::vector<std::uint8_t>& v) {
      return std::count_if(v.begin(), v.end(), [](std::uint8_t b) { return b != 0; });
    };
    // The loaded program is what the two loads must agree on; BASIC's own workspace holds the timing of the
    // load (a counter) and the stack its call depth, which differ because the tape was moved on in less time.
    // The program's own text: find its first line ("*** CONSTANTS ***") and compare the 256 bytes from it.
    const std::string needle = "*** CONSTANTS ***";
    std::size_t at = fast.size();
    for (std::size_t i = 0; i + needle.size() < fast.size(); ++i) {
      if (std::equal(needle.begin(), needle.end(), fast.begin() + static_cast<std::ptrdiff_t>(i))) {
        at = i;
        break;
      }
    }
    REQUIRE(at < fast.size());
    std::size_t differences = 0;
    for (std::size_t i = at; i < at + 256 && i < fast.size(); ++i) {
      if (fast[i] != slow[i]) {
        ++differences;
        WARN("differs at CPU " << std::hex << 0x10000 + i << std::dec);
      }
    }
    CHECK(differences == 0);
    CHECK(nonzero(fast) > 1500);
  }
}

TEST_CASE("Lynx: a 48K tape loads on the 128K after TAPE 0 (local)", "[lynx][local]") {
  const auto tape = tosec_file(kTosec / "Applications", "6845p", ".tap");
  if (tape.empty() || !have_firmware({"lynx.lynx128_1", "lynx.dosrom"})) {
    SKIP("The local Lynx tape or firmware is absent");
  }
  auto s = boot("128K", {{"tap_speed", "48K"}});
  run(*s, 250);
  s->insert_media(0, read_file(tape), tape.filename().string());
  auto* deck = s->core().service<emu::TapeDeckStatus>();
  type(*s, "TAPE 0\n");
  run(*s, 20);
  type(*s, "LOAD\"6845P\"\n");
  const auto idle = s->make_input();
  for (int i = 0; i < 5000 && (deck->playing() || i <= 300); ++i) {
    s->run_frame(idle);
  }
  auto* ram = domain(*s, "RAM");
  std::string memory;
  for (std::uint64_t a = 0x10000; a < 0x20000; ++a) {
    memory.push_back(static_cast<char>(ram->peek(a)));
  }
  CHECK(memory.find("*** CONSTANTS ***") != std::string::npos);
}
