// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Memotech MTX core: each model boots its ROMs (local firmware) to MTX BASIC's "Ready"; a run is
// deterministic; a savestate halfway carries on to the same frames; tapes load through the ROM, in real time
// and flash-loaded.

#include "cores/mtx/crt80.h"
#include "cores/mtx/mtx_tape.h"
#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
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

bool have_firmware() {
  const auto* f = cores::find_core("mtx");
  host::FirmwareManager fw(kLocal / "firmware", {});
  for (const auto& r : f->firmware()) {
    if (r.required && !fw.resolve(r).found()) {
      return false;
    }
  }
  return true;
}

std::unique_ptr<host::Session> boot(const std::string& model = "MTX512",
                                    std::initializer_list<std::pair<const char*, const char*>> settings = {}) {
  const auto* f = cores::find_core("mtx");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw(kLocal / "firmware", std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", model);
  for (const auto& [k, v] : f->model_sync_defaults(model)) {
    sync.set(k, v);
  }
  for (const auto& [k, v] : settings) {
    sync.set_from_string(k, v);
  }
  return std::make_unique<host::Session>(*f, sync, emu::SettingsValues(f->settings_schema()), o);
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

// Presses keys together for a few frames (a shift goes down a frame before the rest, as a typist's does: the
// ROM's scan could otherwise see the key a row before the shift).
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
  run(s, 4);
}

// Types text on the MTX keyboard (capitals, digits, space, the quote and RET as \n).
void type(host::Session& s, const std::string& text) {
  for (const char c : text) {
    if (c == '\n') {
      press(s, {"Key RET"});
    } else if (c == ' ') {
      press(s, {"Key Space"});
    } else if (c == '"') {
      press(s, {"Key Left Shift", "Key 2"});
    } else if (c == '+') {
      press(s, {"Key Left Shift", "Key Semicolon"});
    } else {
      press(s, {std::string("Key ") + c});
    }
  }
}

// The frame from which MTX BASIC reads its keyboard every frame (it waits at "Ready"), or -1.
int frames_to_ready(host::Session& s, int limit) {
  const auto idle = s.make_input();
  int polled = 0;
  for (int frame = 0; frame < limit; ++frame) {
    s.run_frame(idle);
    polled = s.core().counters().is_lag ? 0 : polled + 1;
    if (polled >= 25) {
      return frame - 24;
    }
  }
  return -1;
}

// The colour of a pixel of the picture, and how many pixels differ from the backdrop's colour.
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

// The picture as a PPM file (for looking at while debugging).
[[maybe_unused]] void save_ppm(host::Session& s, const char* path) {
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

const std::filesystem::path kTapes = kLocal / "mtx/tosec/Games - [MTX]";

} // namespace

TEST_CASE("MTX .mtx: a clean encoded recording returns the same bytes", "[mtx][tape_write]") {
  std::vector<std::uint8_t> image(18, 0);
  image[0] = 0x01;
  for (std::size_t i = 1; i < 16; ++i) {
    image[i] = 'A';
  }
  const auto block = cores::mtx::mtx_record(image, "TEST");
  const std::array<devices::TapeBlock, 1> blocks{block};
  const auto written = cores::mtx::write_mtx_tape(blocks);
  REQUIRE(written.has_value());
  CHECK(*written == image);
}

TEST_CASE("MTX .mtx: a damaged recording stays CSW", "[mtx][tape_write][damage]") {
  devices::TapeBlock block;
  block.recorded = true;
  block.type = devices::TapeBlockType::DirectRecording;
  block.add_period(100, true);
  block.add_period(100, false);
  CHECK_FALSE(cores::mtx::write_mtx_tape(std::span<const devices::TapeBlock>{&block, 1}).has_value());
}

TEST_CASE("MTX: every model boots to MTX BASIC (local)", "[mtx][local]") {
  if (!have_firmware()) {
    SKIP("the MTX ROMs are not in tests/data/local/firmware");
  }
  for (const char* model : {"MTX500", "MTX512", "RS128"}) {
    INFO(model);
    auto s = boot(model);
    const int frame = frames_to_ready(*s, 600);
    CHECK(frame > 0);
    CHECK(non_backdrop(*s) > 20); // "Ready"
  }
}

TEST_CASE("MTX: BASIC runs what is typed (local)", "[mtx][local]") {
  if (!have_firmware()) {
    SKIP("the MTX ROMs are not in tests/data/local/firmware");
  }
  auto s = boot();
  REQUIRE(frames_to_ready(*s, 600) > 0);
  const int before = non_backdrop(*s);
  type(*s, "PRINT 2+3\n");
  run(*s, 20);
  CHECK(non_backdrop(*s) > before + 30);
}

TEST_CASE("MTX: the RS128 DART prints on both serial channels (local)", "[mtx][serial][local]") {
  if (!have_firmware()) {
    SKIP("the MTX ROMs are not in tests/data/local/firmware");
  }
  auto s = boot("RS128", {{"printer", "true"}});
  auto* bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
  REQUIRE(bus != nullptr);
  const std::vector<std::uint8_t> program = {
      0x3E, 0x45, 0xD3, 0x09, 0x3E, 0x0D, 0xD3, 0x09, // the CTC's channel 1 clocks channel A
      0x3E, 0x45, 0xD3, 0x0A, 0x3E, 0x0D, 0xD3, 0x0A, // and its channel 2 channel B
      0x3E, 0x18, 0xD3, 0x0D,                         // reset channel A
      0x3E, 0x04, 0xD3, 0x0D,                         // WR0 selects WR4
      0x3E, 0x44, 0xD3, 0x0D,                         // async, one stop bit
      0x3E, 0x05, 0xD3, 0x0D,                         // WR0 selects WR5
      0x3E, 0xEA, 0xD3, 0x0D,                         // transmitter enabled, 8 bits
      0x3E, 'A',  0xD3, 0x0C,                         // channel A: send A
      0x3E, 0x18, 0xD3, 0x0F,                         // reset channel B
      0x3E, 0x04, 0xD3, 0x0F,                         // WR0 selects WR4
      0x3E, 0x44, 0xD3, 0x0F,                         // async, one stop bit
      0x3E, 0x05, 0xD3, 0x0F,                         // WR0 selects WR5
      0x3E, 0xEA, 0xD3, 0x0F,                         // transmitter enabled, 8 bits
      0x3E, 'B',  0xD3, 0x0E,                         // channel B: send B
      0x18, 0xFE,                                     // loop
  };
  for (std::size_t i = 0; i < program.size(); ++i) {
    bus->poke(0x8000 + i, program[i]);
  }
  auto* debug = s->core().service<emu::Debuggable>();
  REQUIRE(debug != nullptr);
  REQUIRE(debug->set_register("SP", 0xA000));
  REQUIRE(debug->set_register("PC", 0x8000));
  const auto* printer = s->core().service<emu::Printer>();
  REQUIRE(printer != nullptr);
  std::string text;
  for (int frame = 0; frame < 600; ++frame) {
    s->run_frame(s->make_input());
    text.append(printer->printed().begin(), printer->printed().end());
  }
  CHECK(text.find("A") != std::string::npos);
  CHECK(text.find("B") != std::string::npos);
}

TEST_CASE("MTX: a run is deterministic and a savestate halfway replays it (local)", "[mtx][local]") {
  if (!have_firmware()) {
    SKIP("the MTX ROMs are not in tests/data/local/firmware");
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
  run(*c, 200);
  CHECK(c->digest() == expected);
}

namespace {

// LOAD "" with a tape in: the frames until the game's picture is up (its black backdrop), or -1 within `limit`.
int frames_to_load(const std::filesystem::path& tape,
                   std::initializer_list<std::pair<const char*, const char*>> settings, int limit) {
  auto s = boot("MTX512", settings);
  REQUIRE(frames_to_ready(*s, 600) > 0);
  s->insert_media(0, read_file(tape), tape.filename().string());
  type(*s, "LOAD \"\"\n");
  const auto idle = s->make_input();
  for (int frame = 0; frame < limit; ++frame) {
    s->run_frame(idle);
    if ((pixel(*s, 0, 0) & 0xFFFFFF) == 0 && non_backdrop(*s) > 500) {
      return frame;
    }
  }
  return -1;
}

const std::filesystem::path kKilopede = kTapes / "Kilopede (1983)(Continental Software)[a].mtx";

} // namespace

// The ROM's LOAD reads a .MTX file record by record in real time (each a leader, a sync and its bytes, every
// bit timed by CTC channel 3's interrupts), and the game runs itself: Kilopede's title (its name record, the
// system variables, the program and its variables, about 30 seconds of tape).
TEST_CASE("MTX: a .MTX tape loads in real time (local)", "[mtx][tape][local]") {
  if (!have_firmware() || !std::filesystem::exists(kKilopede)) {
    SKIP("the MTX ROMs or Kilopede are not in tests/data/local");
  }
  const int frames = frames_to_load(kKilopede, {{"accelerate_loaders", "false"}}, 2000);
  INFO(frames);
  CHECK(frames > 1200);
}

// The same load with the loader accelerated: every bit still read from the signal, in a fraction of the frames.
TEST_CASE("MTX: loader acceleration loads a .MTX tape much sooner (local)", "[mtx][tape][local]") {
  if (!have_firmware() || !std::filesystem::exists(kKilopede)) {
    SKIP("the MTX ROMs or Kilopede are not in tests/data/local");
  }
  const int frames = frames_to_load(kKilopede, {}, 2000);
  INFO(frames);
  CHECK(frames > 0);
  CHECK(frames < 400);
}

TEST_CASE("MTX: flash loading takes a .MTX tape at once (local)", "[mtx][tape][local]") {
  if (!have_firmware() || !std::filesystem::exists(kKilopede)) {
    SKIP("the MTX ROMs or Kilopede are not in tests/data/local");
  }
  const int frames = frames_to_load(kKilopede, {{"flash_load", "true"}}, 2000);
  INFO(frames);
  CHECK(frames >= 0);
  CHECK(frames < 100);
}

// A survey (hidden; local): every .MTX game in tests/data/local/mtx/gamebase flash-loaded with LOAD "", its
// picture after `VITRINE_MTX_FRAMES` frames (default 600) kept as a PPM in VITRINE_MTX_OUT, for looking at.
TEST_CASE("MTX: survey the games (local)", "[.mtxgames]") {
  const char* out = std::getenv("VITRINE_MTX_OUT");
  const char* frames_env = std::getenv("VITRINE_MTX_FRAMES");
  const int frames = frames_env != nullptr ? std::atoi(frames_env) : 600;
  const auto dir = kLocal / "mtx/gamebase";
  const char* only = std::getenv("VITRINE_MTX_ONLY");  // a part of the names to survey
  const char* after = std::getenv("VITRINE_MTX_TYPE"); // text typed once loaded (RUN), then the frames again
  const char* model = std::getenv("VITRINE_MTX_MODEL");
  const char* flash = std::getenv("VITRINE_MTX_FLASH");
  const char* vdp = std::getenv("VITRINE_MTX_VDP"); // Real or Ideal
  if (!have_firmware() || out == nullptr || !std::filesystem::exists(dir)) {
    SKIP("needs the ROMs, tests/data/local/mtx/gamebase and VITRINE_MTX_OUT");
  }
  for (const auto& entry : std::filesystem::directory_iterator(dir)) {
    auto ext = entry.path().extension().string();
    for (auto& c : ext) {
      c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    if (ext != ".mtx" || (only != nullptr && entry.path().filename().string().find(only) == std::string::npos)) {
      continue;
    }
    auto s = boot(model != nullptr ? model : "MTX512",
                  {{"flash_load", flash != nullptr ? flash : "true"}, {"vdp_timing", vdp != nullptr ? vdp : "Real"}});
    REQUIRE(frames_to_ready(*s, 600) > 0);
    s->insert_media(0, read_file(entry.path()), entry.path().filename().string());
    type(*s, "LOAD \"\"\n");
    run(*s, frames);
    if (after != nullptr) {
      std::string text = after;
      for (auto& c : text) {
        c = c == '/' ? '\n' : c;
      }
      type(*s, text);
      run(*s, frames);
    }
    const auto* deck = s->core().service<emu::TapeDeckStatus>();
    std::fprintf(stderr, "%-70s tape %5.1f of %5.1f s, lag %llu\n", entry.path().filename().string().c_str(),
                 deck->position_seconds(), deck->length_seconds(),
                 static_cast<unsigned long long>(s->core().counters().lag_count));
    const auto name = std::filesystem::path(out) / (entry.path().stem().string() + ".ppm");
    save_ppm(*s, name.string().c_str());
  }
}

namespace {

const std::filesystem::path kGames = kLocal / "mtx/memu/games.mfloppy";
const std::filesystem::path kSystem = kLocal / "mtx/memu/andy_sys.mfloppy";
const std::filesystem::path kGameBase = kLocal / "mtx/gamebase";

bool have_disk_firmware() {
  const auto* f = cores::find_core("mtx");
  host::FirmwareManager fw(kLocal / "firmware", {});
  for (const auto& r : f->firmware()) {
    if ((r.id == "mtx.sdx" || r.id == "mtx.cpm") && !fw.resolve(r).found()) {
      return false;
    }
  }
  return have_firmware();
}

} // namespace

// The SDX: its ROM (in slot 5) adds the USER commands; USER DIR reads the disk's catalogue through the WD1793.
TEST_CASE("MTX: the SDX reads a disk's catalogue (local)", "[mtx][disk][local]") {
  if (!have_disk_firmware() || !std::filesystem::exists(kGames)) {
    SKIP("the SDX ROM or MEMU's games.mfloppy are not in tests/data/local");
  }
  auto s = boot("MTX512", {{"disk_system", "SDX"}});
  s->insert_media(1, read_file(kGames), "games.mfloppy");
  REQUIRE(frames_to_ready(*s, 900) > 0);
  const int before = non_backdrop(*s);
  type(*s, "USER DIR\n");
  run(*s, 1500);
  CHECK(non_backdrop(*s) > before + 2000); // a screenful of names
  const auto* drives = s->core().service<emu::DriveActivity>();
  REQUIRE(drives != nullptr);
  CHECK(drives->drives().size() == 2);
}

// CP/M: the boot ROM (slot 4) sets up the 80-column board's 6845 and boots CP/M from drive A; the picture is
// the board's monitor.
TEST_CASE("MTX: CP/M boots from the SDX onto the 80-column board (local)", "[mtx][disk][local]") {
  if (!have_disk_firmware() || !std::filesystem::exists(kGames)) {
    SKIP("the SDX and CP/M ROMs or MEMU's games.mfloppy are not in tests/data/local");
  }
  auto s = boot("MTX512", {{"disk_system", "CPM"}});
  s->insert_media(1, read_file(kGames), "games.mfloppy");
  run(*s, 2500);
  const auto v = s->core().video();
  CHECK(v.width == 640);
  int lit = 0;
  for (int y = 0; y < v.height; ++y) {
    for (const auto p : v.row(y)) {
      lit += (p & 0xFFFFFF) != 0;
    }
  }
  CHECK(lit > 2000); // CP/M's sign-on and the disk's configuration report

  // and a state there replays (the disk, the FDC, the board in it)
  const auto state = s->save_state();
  run(*s, 100);
  const auto expected = s->digest();
  s->load_state(state);
  run(*s, 100);
  CHECK(s->digest() == expected);
}

// The FDX: its own boot PROM (FDX01-V03, in slot 4) drives the FDCX1 at &40-&47, an FD1791 whose data the board
// moves by DMA, and boots CP/M from a type 03 disk (40 tracks, double-sided) onto the 80-column board. The disk is
// the first 320K of MEMU's system disk: CP/M's system tracks lie on cylinder 0 in either type.
TEST_CASE("MTX: the FDX boots CP/M through its FDCX1 and its own PROM (local)", "[mtx][disk][local]") {
  {
    const auto* f = cores::find_core("mtx");
    host::FirmwareManager fw(kLocal / "firmware", {});
    bool fdx = false;
    for (const auto& r : f->firmware()) {
      fdx = fdx || (r.id == "mtx.fdx" && fw.resolve(r).found());
    }
    if (!fdx || !have_firmware() || !std::filesystem::exists(kSystem)) {
      SKIP("the FDX boot PROM or MEMU's andy_sys.mfloppy are not in tests/data/local");
    }
  }
  const auto lit_after_boot = [](const std::vector<std::uint8_t>& disk) {
    auto s = boot("MTX512", {{"disk_system", "FDX"}});
    s->insert_media(1, disk, "system.mfloppy");
    run(*s, 2500);
    const auto v = s->core().video();
    CHECK(v.width == 640);
    int lit = 0;
    for (int y = 0; y < v.height; ++y) {
      for (const auto p : v.row(y)) {
        lit += (p & 0xFFFFFF) != 0;
      }
    }
    return std::pair{lit, std::move(s)};
  };
  // the type 07 disk itself gets no further than the BIOS's sign-on (the PROM boots type 03, a track's step
  // apart): four lines
  const auto stuck = lit_after_boot(read_file(kSystem)).first;
  auto disk = read_file(kSystem);
  disk.resize(320 * 1024); // type 03
  auto [lit, s] = lit_after_boot(disk);
  INFO("lit " << lit << ", stopped at the sign-on " << stuck);
  CHECK(lit > stuck * 2); // and CONFIG's report and the A> prompt

  const auto state = s->save_state();
  run(*s, 100);
  const auto expected = s->digest();
  s->load_state(state);
  run(*s, 100);
  CHECK(s->digest() == expected);
}

// The single-drive FDX without CP/M: its BASIC ROM (slot 5) reads a type 03 disk's catalogue through the FDCX1.
TEST_CASE("MTX: the FDX's BASIC ROM reads a disk's catalogue through the FDCX1 (local)", "[mtx][disk][local]") {
  {
    const auto* f = cores::find_core("mtx");
    host::FirmwareManager fw(kLocal / "firmware", {});
    bool rom = false;
    for (const auto& r : f->firmware()) {
      rom = rom || (r.id == "mtx.fdxbas" && fw.resolve(r).found());
    }
    if (!rom || !have_firmware() || !std::filesystem::exists(kSystem)) {
      SKIP("the FDX BASIC ROM or MEMU's andy_sys.mfloppy are not in tests/data/local");
    }
  }
  auto disk = read_file(kSystem);
  disk.resize(320 * 1024); // type 03
  auto s = boot("MTX512", {{"disk_system", "FDXBASIC"}});
  s->insert_media(1, disk, "system03.mfloppy");
  REQUIRE(frames_to_ready(*s, 900) > 0);
  const int before = non_backdrop(*s);
  type(*s, "USER DIR\n");
  run(*s, 1500);
  CHECK(non_backdrop(*s) > before + 2000); // a screenful of names
}

// The 80-column board's PROMs: an 8K dump is the graphics PROM then the alpha; a 4K one the alpha alone, the
// graphics set then worked out from the code.
TEST_CASE("MTX: the 80-column board takes its graphics and alpha PROMs from an 8K dump", "[mtx]") {
  const auto shown_row0 = [](cores::mtx::Crt80& b, std::uint8_t code, std::uint8_t attr) {
    b.write(0x38, 1); // 80 columns, 1 row of 10 lines
    b.write(0x39, 80);
    b.write(0x38, 6);
    b.write(0x39, 1);
    b.write(0x38, 9);
    b.write(0x39, 9);
    b.write(0x38, 10);
    b.write(0x39, 0x20); // no cursor
    b.write(0x32, code);
    b.write(0x33, attr);
    b.write(0x31, 0xE0); // write both latches, address 0
    b.write(0x30, 0);
    b.render(0);
    std::uint8_t bits = 0;
    for (int x = 0; x < 8; ++x) {
      bits = static_cast<std::uint8_t>((bits << 1) | ((b.pixels()[x] & 0xFFFFFF) == 0xFFFFFF ? 1 : 0));
    }
    return bits;
  };
  std::vector<std::uint8_t> prom(8192, 0);
  prom[0x41 * 16] = 0xA5;        // graphics PROM, code &41, row 0
  prom[4096 + 0x41 * 16] = 0x3C; // alpha PROM, 'A', row 0
  cores::mtx::Crt80 both;
  both.set_font(prom);
  CHECK(shown_row0(both, 'A', 0x07) == 0x3C); // white on black
  CHECK(shown_row0(both, 'A', 0x87) == 0xA5); // the graphics set

  cores::mtx::Crt80 alpha;
  alpha.set_font(std::span(prom).subspan(4096));
  CHECK(shown_row0(alpha, 'A', 0x07) == 0x3C);
  CHECK(shown_row0(alpha, 'A', 0x87) == 0xF0); // (worked out: &41's bit 0, the top left block)
}

// A .RUN file goes in once BASIC has started, and runs.
TEST_CASE("MTX: a .RUN program loads and runs (local)", "[mtx][local]") {
  const auto file = kGameBase / "TOADO.RUN";
  if (!have_firmware() || !std::filesystem::exists(file)) {
    SKIP("the MTX ROMs or TOADO.RUN are not in tests/data/local");
  }
  auto s = boot();
  std::size_t slot = 0;
  const auto slots = s->core().service<emu::MediaBay>()->slots();
  for (std::size_t i = 0; i < slots.size(); ++i) {
    slot = slots[i].id == "run" ? i : slot;
  }
  s->insert_media(slot, read_file(file), "TOADO.RUN");
  run(*s, 400);
  CHECK(non_backdrop(*s) > 5000); // Toado's title
}

TEST_CASE("MTX: four Silicon Discs, each at its own ports", "[mtx]") {
  if (!have_firmware()) {
    SKIP("the MTX ROMs are not in tests/data/local");
  }
  // For each disc: to sector 3, a byte that is the port's own number; then all are read back to 9000.
  std::vector<std::uint8_t> program{0x00, 0x80, 0, 0, 0xF3}; // where it goes and how long it is; DI
  const auto to_sector = [&](std::uint8_t disc) {
    const auto port = static_cast<std::uint8_t>(0x50 + 4 * disc);
    program.insert(program.end(), {0x3E, 0x03, 0xD3, port, 0xAF, 0xD3, static_cast<std::uint8_t>(port + 1)});
    return static_cast<std::uint8_t>(port + 3);
  };
  for (std::uint8_t disc = 0; disc < 4; ++disc) {
    const std::uint8_t data = to_sector(disc);
    program.insert(program.end(), {0x3E, data, 0xD3, data}); // LD A,data; OUT (data),A
  }
  for (std::uint8_t disc = 0; disc < 4; ++disc) {
    const std::uint8_t data = to_sector(disc);
    program.insert(program.end(), {0xDB, data, 0x32, disc, 0x90}); // IN A,(data); LD (9000+disc),A
  }
  program.insert(program.end(), {0x18, 0xFE}); // JR $
  program[2] = static_cast<std::uint8_t>(program.size() - 4);

  for (const bool all : {true, false}) {
    auto s = boot("MTX512", {{"silicon_disc", "512K"}, {"silicon_discs", all ? "4" : "1"}});
    const auto slots = s->core().service<emu::MediaBay>()->slots();
    const auto slot = std::ranges::find(slots, "run", &emu::MediaSlot::id) - slots.begin();
    s->insert_media(static_cast<std::size_t>(slot), program, "discs.run");
    run(*s, 400);
    auto* bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
    REQUIRE(bus != nullptr);
    CHECK(bus->peek(0x9000) == 0x53);
    for (std::uint32_t disc = 1; disc < 4; ++disc) {
      CHECK(bus->peek(0x9000 + disc) == (all ? 0x53 + 4 * disc : 0xFF));
    }
  }
}

// SAVE onto a blank tape (the deck recording the cassette output, timed by CTC channel 1), then LOAD it back on
// another machine: the program comes back.
TEST_CASE("MTX: a program SAVEd to tape LOADs back (local)", "[mtx][tape][local]") {
  if (!have_firmware()) {
    SKIP("the MTX ROMs are not in tests/data/local/firmware");
  }
  auto a = boot();
  REQUIRE(frames_to_ready(*a, 600) > 0);
  type(*a, "10 PRINT 12345\n");
  auto* deck = a->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  a->insert_media(0, blank->image, "blank.csw");
  press(*a, {"Record Tape"});
  type(*a, "SAVE \"A\"\n");
  run(*a, 1500);
  press(*a, {"Stop Tape"});
  auto* bay = a->core().service<emu::MediaBay>();
  const auto written = bay->written(0, 0);
  REQUIRE(written.has_value());

  auto b = boot();
  REQUIRE(frames_to_ready(*b, 600) > 0);
  b->insert_media(0, written->image, "saved.csw");
  type(*b, "LOAD \"\"\n");
  run(*b, 1200);
  const int before = non_backdrop(*b);
  type(*b, "LIST\n");
  run(*b, 30);
  CHECK(non_backdrop(*b) > before + 100); // the line listed
}

// The CFX: its ROM (slots 4 and 5) adds the USER commands for a CompactFlash card on its 82C55; USER DIR lists
// the card's files through the ATA registers.
TEST_CASE("MTX: the CFX reads a CompactFlash card's catalogue (local)", "[mtx][disk][local]") {
  const auto card = kLocal / "mtx/cfx/CFX-sample-img (GOOD)-type18-SDdisc.bin";
  const auto* f = cores::find_core("mtx");
  host::FirmwareManager fw(kLocal / "firmware", {});
  bool rom = false;
  for (const auto& r : f->firmware()) {
    rom = rom || (r.id == "mtx.cfx" && fw.resolve(r).found());
  }
  if (!have_firmware() || !rom || !std::filesystem::exists(card)) {
    SKIP("the CFX ROM or the CFX sample card are not in tests/data/local");
  }
  auto s = boot("MTX512", {{"disk_system", "CFX"}});
  s->insert_media(1, read_file(card), "card.bin");
  run(*s, 500);
  type(*s, "\n");
  run(*s, 100);
  const int before = non_backdrop(*s);
  type(*s, "USER DIR\n");
  run(*s, 1500);
  CHECK(non_backdrop(*s) > before + 2000);
}

// The .MTX stream's signal, as the ROM's SAVE writes it (no ROMs needed): a lead-in, 1500 cycles of the leader,
// the sync (the last high half a period longer, three periods low), then each byte's bits least significant
// first, a 0 a period high and a period low, a 1 two and two; stopped after a byte, the head is past it.
TEST_CASE("MTX: a .MTX file's signal and where the head stops", "[mtx]") {
  using cores::mtx::kPeriodCycles;
  cores::mtx::MtxTapeStream t;
  const std::vector<std::uint8_t> data = {0x01, 0x80, 0xFF};
  t.load(data);
  t.play(0);
  std::int64_t now = 0;
  std::vector<std::int64_t> halves;
  bool level = t.level(0);
  CHECK(level);
  for (int i = 0; i < 3000 + 2 + 48 + 2; ++i) {
    const auto e = t.next_edge();
    if (e == cores::mtx::MtxTapeStream::kNever) {
      break;
    }
    halves.push_back(e - now);
    now = e;
    const bool l = t.level(now);
    CHECK(l != level);
    level = l;
  }
  REQUIRE(halves.size() == 1 + 3000 + 1 + 48);
  CHECK(halves[0] == 10 * kPeriodCycles);   // the lead-in
  CHECK(halves[1] == kPeriodCycles);        // the leader
  CHECK(halves[3000] == 2 * kPeriodCycles); // its last high half, longer
  CHECK(halves[3001] == 3 * kPeriodCycles); // the sync
  // byte 0 (&01): bit 0 a 1, then seven 0s
  CHECK(halves[3002] == 2 * kPeriodCycles);
  CHECK(halves[3003] == 2 * kPeriodCycles);
  CHECK(halves[3004] == kPeriodCycles);
  // byte 1 (&80): its bit 7 a 1
  CHECK(halves[3002 + 16 + 14] == 2 * kPeriodCycles);
  CHECK(halves[3002 + 16 + 12] == kPeriodCycles);
  // stopped as the loader stops it, after timing byte 1's last bit: the next record starts at byte 2
  cores::mtx::MtxTapeStream u;
  u.load(data);
  u.play(0);
  std::int64_t at = 0;
  for (int i = 0; i < 1 + 3000 + 1 + 32 - 1; ++i) {
    at = u.next_edge();
    u.level(at);
  }
  u.stop(at + 100);
  CHECK(u.position() == 2);
}
