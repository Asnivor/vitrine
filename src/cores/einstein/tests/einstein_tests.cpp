// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Tatung Einstein core: each MOS version boots (local firmware) to the Xtal MOS monitor, which runs a typed
// command; a run is deterministic and a savestate halfway carries on to the same frames; system disks boot Xtal DOS
// (and BBC BASIC) and games boot from TOSEC's set (local media).

#include "cores/einstein/keyboard.h"
#include "cores/registry.h"
#include "cores/shared/tests/local_session.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/media/media_files.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace vitrine;

namespace {

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
const std::filesystem::path kApps =
    kLocal / "einstein/tosec/Tatung Einstein TC-01 [TOSEC]/Tatung Einstein TC-01 - Applications (TOSEC-v2011-11-15_CM)";
const std::filesystem::path kGames =
    kLocal / "einstein/tosec/Tatung Einstein TC-01 [TOSEC]/Tatung Einstein TC-01 - Games (TOSEC-v2011-11-15_CM)";

bool have_firmware() {
  const auto* f = cores::find_core("einstein");
  host::FirmwareManager fw(kLocal / "firmware", {});
  for (const auto& r : f->firmware()) {
    if (fw.resolve(r).found()) {
      return true;
    }
  }
  return false;
}

std::unique_ptr<host::Session> boot(std::initializer_list<std::pair<const char*, const char*>> settings = {}) {
  const auto* f = cores::find_core("einstein");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw(kLocal / "firmware", std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  for (const auto& [k, v] : settings) {
    sync.set_from_string(k, v);
  }
  return cores::start_or_skip(*f, sync, o);
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

// Presses keys together for a few frames (a modifier goes down a frame before the rest: the MOS scans once a frame).
void press(host::Session& s, std::initializer_list<std::string> names, int frames = 6) {
  auto in = s.make_input();
  for (const auto& n : names) {
    const auto b = s.controller().find_button(n);
    REQUIRE(b.has_value());
    if (n.find("Shift") != std::string::npos || n.find("Ctrl") != std::string::npos) {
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
  run(s, 4);
}

// Types text on the Einstein keyboard (capitals, digits, space; '\n' is Enter).
void type(host::Session& s, const std::string& text, int hold = 6) {
  for (const char c : text) {
    if (c == '\n') {
      press(s, {"Key Enter"}, hold);
    } else if (c == ' ') {
      press(s, {"Key Space"}, hold);
    } else if (c == '"') {
      press(s, {"Key Shift", "Key 2"}, hold);
    } else {
      press(s, {std::string("Key ") + c}, hold);
    }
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

std::uint32_t pixel(host::Session& s, int x, int y) { return s.core().video().row(y)[static_cast<std::size_t>(x)]; }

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

int distinct_colours(host::Session& s) {
  const auto v = s.core().video();
  std::set<std::uint32_t> colours;
  for (int y = 0; y < v.height; ++y) {
    for (const auto p : v.row(y)) {
      colours.insert(p & 0xFFFFFF);
    }
  }
  return static_cast<int>(colours.size());
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

bool media_present(const std::filesystem::path& dir, const char* name) {
  return std::filesystem::exists(dir / (std::string(name) + ".zip"));
}

// Takes a TOSEC .zip's first file into drive A (the host's own archive reading); false if it is not there.
bool insert_disk(host::Session& s, const std::filesystem::path& dir, const char* name) {
  const auto p = dir / (std::string(name) + ".zip");
  if (!std::filesystem::exists(p)) {
    return false;
  }
  auto* bay = s.core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  auto files = host::read_media_files(p, *bay, 0);
  if (files.empty()) {
    return false;
  }
  bay->insert(0, std::move(files.front().data), files.front().name);
  return true;
}

void save_ppm(host::Session& s, const char* path) {
  const auto v = s.core().video();
  std::FILE* f = std::fopen(path, "wb");
  if (f == nullptr) {
    return;
  }
  std::fprintf(f, "P6 %d %d 255\n", v.width, v.height);
  for (int y = 0; y < v.height; ++y) {
    for (const auto p : v.row(y)) {
      const unsigned char rgb[3] = {static_cast<unsigned char>(p >> 16), static_cast<unsigned char>(p >> 8),
                                    static_cast<unsigned char>(p)};
      std::fwrite(rgb, 1, 3, f);
    }
  }
  std::fclose(f);
}

} // namespace

TEST_CASE("Einstein: the frame rate is the TMS9929A's 50 Hz", "[einstein]") {
  auto s = boot();
  const double hz = s->core().refresh_rate().to_double();
  CHECK(hz > 50.0);
  CHECK(hz < 50.3);
}

TEST_CASE("Einstein: every MOS version boots to the Xtal MOS monitor (local)", "[einstein][local]") {
  if (!have_firmware()) {
    SKIP("the Einstein MOS ROMs are not in tests/data/local/firmware");
  }
  for (const char* mos : {"1.2", "1.21"}) {
    INFO(mos);
    auto s = boot({{"mos", mos}});
    run(*s, 250);
    CHECK(non_backdrop(*s) > 300); // the banner and the prompt
  }
}

TEST_CASE("Einstein: the MOS answers a typed command (local)", "[einstein][local]") {
  if (!have_firmware()) {
    SKIP("the Einstein MOS ROMs are not in tests/data/local/firmware");
  }
  auto s = boot();
  run(*s, 250);
  const int before = non_backdrop(*s);
  type(*s, "DIR\n");
  run(*s, 60);
  CHECK(non_backdrop(*s) > before + 20); // "DIR", its answer and the next prompt
}

TEST_CASE("Einstein: a run is deterministic and a savestate halfway replays it (local)", "[einstein][local]") {
  if (!have_firmware()) {
    SKIP("the Einstein MOS ROMs are not in tests/data/local/firmware");
  }
  auto a = boot();
  run(*a, 200);
  const auto state = a->save_state();
  run(*a, 200);
  const auto expected = a->digest();

  auto b = boot();
  run(*b, 400);
  CHECK(b->digest() == expected);

  auto c = boot();
  c->load_state(state);
  CHECK(c->save_state() == state); // the state round-trips exactly
  run(*c, 200);
  CHECK(c->digest() == expected);
}

TEST_CASE("Einstein: the keyboard matrix is complete", "[einstein]") {
  std::set<std::string> controls;
  for (const auto& row : cores::einstein::kMatrix) {
    for (const char* name : row) {
      if (name != nullptr) {
        controls.insert(name);
      }
    }
  }
  for (const char* name : {"Key Break", "Key F0", "Key F1", "Key F2", "Key F3", "Key F4", "Key F5", "Key F6",
                           "Key F7", "Key Esc", "Key Enter", "Key Space", "Key A", "Key Z", "Key 0", "Key 9"}) {
    CHECK(controls.count(name) == 1);
  }
}

TEST_CASE("Einstein: a system disk boots Xtal DOS and BASIC (local)", "[einstein][disk][local]") {
  if (!have_firmware() || !media_present(kApps, "BBC BASIC v2.31 (1984)(Russell, R.T.)")) {
    SKIP("the Einstein MOS or the BBC BASIC disk is not in tests/data/local");
  }
  auto s = boot();
  REQUIRE(insert_disk(*s, kApps, "BBC BASIC v2.31 (1984)(Russell, R.T.)"));
  run(*s, 3000);
  const int xtal = non_backdrop(*s);
  CHECK(xtal > 300); // the XtalDOS banner and its prompt
  CHECK(distinct_colours(*s) >= 2);
  // load BBC BASIC from the disk: the XtalDOS prompt runs a file by name (the keys held longer: this DOS's debounce
  // is slower than the MOS monitor's)
  type(*s, "BBCBASIC", 14);
  type(*s, "\n", 14);
  run(*s, 600);
  const int basic = non_backdrop(*s);
  INFO("XtalDOS " << xtal << ", BBC BASIC " << basic);
  CHECK(basic > xtal + 300); // the banner and the BASIC prompt
  // and BASIC runs a typed line
  type(*s, "PRINT 42", 14);
  type(*s, "\n", 14);
  run(*s, 200);
  CHECK(non_backdrop(*s) > basic + 20); // the echo, "42" and the next prompt
}

TEST_CASE("Einstein: a game boots from a disk (local)", "[einstein][disk][local]") {
  if (!have_firmware() || !media_present(kGames, "Starquake (19xx)(Merlin Software)")) {
    SKIP("the Einstein MOS or Starquake is not in tests/data/local");
  }
  auto s = boot();
  REQUIRE(insert_disk(*s, kGames, "Starquake (19xx)(Merlin Software)"));
  run(*s, 3000);
  INFO("colours " << distinct_colours(*s) << ", non-backdrop " << non_backdrop(*s));
  CHECK(distinct_colours(*s) >= 4);
  CHECK(non_backdrop(*s) > 5000);
  CHECK((pixel(*s, 0, 0) & 0xFFFFFF) == 0); // the game's black border
}

TEST_CASE("Einstein: a second drive is a sync setting (local)", "[einstein][local]") {
  if (!have_firmware()) {
    SKIP("the Einstein MOS ROMs are not in tests/data/local/firmware");
  }
  auto one = boot();
  CHECK(one->core().service<emu::MediaBay>()->slots().size() == 1);
  auto two = boot({{"disk_drives", "2"}});
  CHECK(two->core().service<emu::MediaBay>()->slots().size() == 2);
  const auto* drives = two->core().service<emu::DriveActivity>();
  REQUIRE(drives != nullptr);
  CHECK(drives->drives().size() == 2);
  CHECK(drives->drives()[0].kind == "3inch");
}

TEST_CASE("Einstein: a disk goes in and comes out again (local)", "[einstein][disk][local]") {
  if (!media_present(kApps, "XtalDOS (1984)(Tatung)")) {
    SKIP("the XtalDOS disk is not in tests/data/local");
  }
  auto s = boot();
  auto* bay = s->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  REQUIRE(bay->slots().size() == 1); // one drive by default
  REQUIRE(insert_disk(*s, kApps, "XtalDOS (1984)(Tatung)"));
  CHECK(bay->current(0).has_value());
  CHECK(bay->write_protected(0).has_value());
  CHECK(bay->set_write_protected(0, true));
  CHECK(bay->write_protected(0) == true);
  bay->remove(0, *bay->current(0));
  CHECK_FALSE(bay->current(0).has_value());
}

// A screenshot tool (hidden): VITRINE_EINSTEIN_OUT names a PPM, VITRINE_EINSTEIN_FRAMES the frames, and
// VITRINE_EINSTEIN_DISK a disk image (a .dsk) to put in drive A.
TEST_CASE("Einstein: dump a picture (tool)", "[.einsteinshot]") {
  const char* frames = std::getenv("VITRINE_EINSTEIN_FRAMES");
  const char* out = std::getenv("VITRINE_EINSTEIN_OUT");
  const char* disk = std::getenv("VITRINE_EINSTEIN_DISK");
  auto s = boot();
  if (disk != nullptr) {
    s->insert_media(0, read_file(disk), std::filesystem::path(disk).filename().string());
  }
  run(*s, frames != nullptr ? std::atoi(frames) : 250);
  if (out != nullptr) {
    save_ppm(*s, out);
  }
}


TEST_CASE("Einstein: TOSEC games that showed a blank screen reach XtalDOS and run (local)", "[einstein][disk][local]") {
  if (!have_firmware()) {
    SKIP("the Einstein MOS ROMs are not in tests/data/local/firmware");
  }
  struct Game {
    const char* title;
    const char* path;
    const char* command;
  };
  const Game games[] = {
      {"Chuckie Egg",
       "einstein/tosec-2025/Tatung/Einstein TC-01/Games/[DSK]/Chuckie Egg (1984)(Tatung Einsoft)/Chuckie Egg "
       "(1984)(Tatung Einsoft).dsk",
       "CHUCKIE"},
      {"Disco Dan",
       "einstein/tosec-2025/Tatung/Einstein TC-01/Games/[DSK]/Disco Dan (1984)(Tatung Einsoft)/Disco Dan "
       "(1984)(Tatung Einsoft).dsk",
       "DISCO"},
  };
  for (const auto& g : games) {
    INFO(g.title);
    const auto path = kLocal / g.path;
    if (!std::filesystem::exists(path)) {
      SKIP("the TOSEC Einstein game is not in tests/data/local");
    }
    auto s = boot();
    s->insert_media(0, read_file(path), path.filename().string());
    // The disk boots XtalDOS (the MOS's I/O map must not alias the unmapped ports the boot code
    // touches onto the VDP, or the screen stays blank) and its prompt is readable.
    run(*s, 1500);
    INFO("XtalDOS: non-backdrop " << non_backdrop(*s) << ", colours " << distinct_colours(*s));
    CHECK(non_backdrop(*s) > 300);
    CHECK(distinct_colours(*s) >= 2);
    type(*s, g.command, 14);
    type(*s, "\n", 14);
    run(*s, 1800);
    INFO("game: non-backdrop " << non_backdrop(*s) << ", colours " << distinct_colours(*s));
    CHECK(non_backdrop(*s) > 3000);
    CHECK(distinct_colours(*s) >= 4);
    CHECK((pixel(*s, 0, 0) & 0xFFFFFF) == 0); // the game's black border
  }
}

TEST_CASE("Einstein: BBC BASIC saves a program and the written disk reloads it (local)",
          "[einstein][disk][local]") {
  if (!have_firmware() || !media_present(kApps, "BBC BASIC v2.31 (1984)(Russell, R.T.)")) {
    SKIP("the Einstein MOS or the BBC BASIC disk is not in tests/data/local");
  }
  auto s = boot();
  REQUIRE(insert_disk(*s, kApps, "BBC BASIC v2.31 (1984)(Russell, R.T.)"));
  run(*s, 3000);
  type(*s, "BBCBASIC", 14);
  type(*s, "\n", 14);
  run(*s, 600);
  type(*s, "10 PRINT 123", 14);
  type(*s, "\n", 14);
  type(*s, "SAVE \"TEST\"", 14);
  type(*s, "\n", 14);
  run(*s, 1200);
  auto* bay = s->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  const auto written = bay->written(0, 0);
  INFO("written: " << (written ? written->image.size() : 0));
  REQUIRE(written.has_value());
  CHECK(written->extension == "dsk");
  CHECK(written->image.size() > 100000);

  // Put the machine's own extended DSK back into a fresh Einstein: the saved program loads and runs.
  auto t = boot();
  t->insert_media(0, written->image, "saved.dsk");
  run(*t, 3000);
  type(*t, "BBCBASIC", 14);
  type(*t, "\n", 14);
  run(*t, 600);
  type(*t, "LOAD \"TEST\"", 14);
  type(*t, "\n", 14);
  run(*t, 800);
  const int before = non_backdrop(*t);
  type(*t, "RUN", 14);
  type(*t, "\n", 14);
  run(*t, 400);
  INFO("before RUN " << before << ", after " << non_backdrop(*t));
  CHECK(non_backdrop(*t) > before + 20); // the printed 123 and the next prompt
}

// ---- the Einstein 256 ----

namespace {

const std::filesystem::path k256Disks = kLocal / "einstein2/site/disks";

bool insert_file(host::Session& s, const std::filesystem::path& path) {
  if (!std::filesystem::exists(path)) {
    return false;
  }
  s.core().service<emu::MediaBay>()->insert(0, read_file(path), path.filename().string());
  return true;
}

} // namespace

TEST_CASE("Einstein 256: its frame rate follows the line standard's switch (local)", "[einstein][local]") {
  const double pal = boot({{"model", "TC-256"}})->core().refresh_rate().to_double();
  CHECK(pal > 50.0);
  CHECK(pal < 50.3);
  const double ntsc = boot({{"model", "TC-256"}, {"line_standard", "525"}})->core().refresh_rate().to_double();
  CHECK(ntsc > 59.8);
  CHECK(ntsc < 60.1);
}

TEST_CASE("Einstein 256: MOS 2.1 starts, and a savestate halfway replays the run (local)", "[einstein][local]") {
  auto a = boot({{"model", "TC-256"}});
  run(*a, 250);
  CHECK(non_backdrop(*a) > 300); // its banner and prompt
  CHECK(domain(*a, "Expansion VRAM") != nullptr);
  const auto state = a->save_state();
  run(*a, 200);
  const auto expected = a->digest();

  auto b = boot({{"model", "TC-256"}});
  run(*b, 450);
  CHECK(b->digest() == expected);
  auto c = boot({{"model", "TC-256"}});
  c->load_state(state);
  CHECK(c->save_state() == state);
  run(*c, 200);
  CHECK(c->digest() == expected);
}

TEST_CASE("Einstein 256: its master disk starts, and a program on it runs (local)", "[einstein][disk][local]") {
  auto s = boot({{"model", "TC-256"}});
  if (!insert_file(*s, k256Disks / "256master.dsk")) {
    SKIP("the Einstein 256's master disk is not in tests/data/local/einstein2");
  }
  run(*s, 1500);
  const int prompt = non_backdrop(*s);
  CHECK(prompt > 300);
  type(*s, "ICEM", 14);
  type(*s, "\n", 14);
  run(*s, 600);
  type(*s, " ", 14); // "Press space to Begin"
  run(*s, 400);
  INFO("colours " << distinct_colours(*s));
  CHECK(distinct_colours(*s) >= 4);
}
