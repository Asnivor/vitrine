// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Sinclair's Interface 1 on a 48K (hardware/interface1): a BASIC program FORMATs a blank cartridge, SAVEs the screen
// to it, LOADs it back and CATs it; RUN with no program loads a TOSEC Microdrive game's "run"; the machine with it
// fitted is deterministic. Local: the Interface 1 ROMs in tests/data/local/firmware/zxspectrum, the cartridges in
// tests/data/local/zx/mdr; otherwise they skip.

#include "cores/registry.h"
#include "cores/zxspectrum/hardware/interface1.h"
#include "cores/zxspectrum/media/mdr_catalogue.h"
#include "cores/zxspectrum/media/snapshot.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/runner.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <span>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

const emu::CoreFactory& zx() {
  const auto* f = cores::find_core("zxspectrum");
  REQUIRE(f != nullptr);
  return *f;
}

host::FirmwareManager& firmware() {
  static host::FirmwareManager fw(kLocal / "firmware/zxspectrum", std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  return fw;
}

bool have(const char* id) {
  for (const auto& r : zx().firmware()) {
    if (r.id == id) {
      return firmware().resolve(r).found();
    }
  }
  return false;
}

std::vector<std::uint8_t> file(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

emu::SettingsValues sync_with_if1(const char* edition = "Edition2", bool printer = false) {
  emu::SettingsValues sync(zx().sync_schema());
  sync.set("machine", std::string("ZXSpectrum48"));
  sync.set("interface1", std::string(edition));
  sync.set("flash_load", true);
  sync.set("printer", printer);
  return sync;
}

std::unique_ptr<host::Session> boot(const char* edition = "Edition2", bool printer = false) {
  host::SessionOptions o;
  o.firmware = firmware().provider(zx().firmware());
  return std::make_unique<host::Session>(zx(), sync_with_if1(edition, printer),
                                         emu::SettingsValues(zx().settings_schema()), o);
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

void press(host::Session& s, std::initializer_list<const char*> names) {
  auto in = s.make_input();
  for (const auto* n : names) {
    for (std::size_t i = 0; i < s.controller().buttons().size(); ++i) {
      if (s.controller().buttons()[i].name == n) {
        in.set_pressed(i, true);
      }
    }
  }
  for (int i = 0; i < 4; ++i) {
    s.run_frame(in);
  }
  run(s, 6);
}

std::uint8_t peek(host::Session& s, std::uint16_t addr) {
  return s.core().service<emu::MemoryDomains>()->find("System Bus")->peek(addr);
}

// The screen as 24 lines of 32 characters, read with the 48K ROM's font (&3D00).
std::string screen_text(host::Session& s) {
  std::string out;
  for (int row = 0; row < 24; ++row) {
    std::string line;
    for (int col = 0; col < 32; ++col) {
      std::uint8_t cell[8];
      for (int py = 0; py < 8; ++py) {
        const int y = row * 8 + py;
        cell[py] = peek(s, static_cast<std::uint16_t>(0x4000 | ((y & 0xC0) << 5) | ((y & 0x07) << 8) | ((y & 0x38) << 2) | col));
      }
      char c = '?';
      for (int g = 0; g < 96; ++g) {
        bool same = true;
        for (int py = 0; py < 8 && same; ++py) {
          same = peek(s, static_cast<std::uint16_t>(0x3D00 + g * 8 + py)) == cell[py];
        }
        if (same) {
          c = static_cast<char>(' ' + g);
          break;
        }
      }
      line += c;
    }
    while (!line.empty() && line.back() == ' ') {
      line.pop_back();
    }
    out += line + "\n";
  }
  return out;
}

// A .tap block: length, then flag, bytes, checksum.
void tap_block(std::vector<std::uint8_t>& tap, std::vector<std::uint8_t> body) {
  std::uint8_t x = 0;
  for (const auto b : body) {
    x ^= b;
  }
  body.push_back(x);
  tap.push_back(static_cast<std::uint8_t>(body.size() & 0xFF));
  tap.push_back(static_cast<std::uint8_t>(body.size() >> 8));
  tap.insert(tap.end(), body.begin(), body.end());
}

// A BASIC line: its number, its bytes (text and tokens; a number as its digits then its hidden 5-byte form), ENTER.
struct Basic {
  std::vector<std::uint8_t> bytes;
  void line(int number, std::initializer_list<std::vector<std::uint8_t>> parts) {
    std::vector<std::uint8_t> body;
    for (const auto& p : parts) {
      body.insert(body.end(), p.begin(), p.end());
    }
    body.push_back(0x0D);
    bytes.push_back(static_cast<std::uint8_t>(number >> 8));
    bytes.push_back(static_cast<std::uint8_t>(number & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>(body.size() & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>(body.size() >> 8));
    bytes.insert(bytes.end(), body.begin(), body.end());
  }
  static std::vector<std::uint8_t> text(const std::string& t) { return {t.begin(), t.end()}; }
  static std::vector<std::uint8_t> num(int n) {
    auto v = text(std::to_string(n));
    v.insert(v.end(), {0x0E, 0x00, 0x00, static_cast<std::uint8_t>(n & 0xFF), static_cast<std::uint8_t>(n >> 8), 0x00});
    return v;
  }
};

// A tape with an auto-running BASIC program.
std::vector<std::uint8_t> program_tape(const Basic& b) {
  std::vector<std::uint8_t> tap;
  std::vector<std::uint8_t> h{0x00, 0x00};
  std::string name = "if1test";
  name.resize(10, ' ');
  h.insert(h.end(), name.begin(), name.end());
  const int len = static_cast<int>(b.bytes.size());
  for (const int v : {len, 10, len}) {
    h.push_back(static_cast<std::uint8_t>(v & 0xFF));
    h.push_back(static_cast<std::uint8_t>(v >> 8));
  }
  tap_block(tap, h);
  std::vector<std::uint8_t> data{0xFF};
  data.insert(data.end(), b.bytes.begin(), b.bytes.end());
  tap_block(tap, data);
  return tap;
}

// LOAD "" typed at the 48K's K cursor.
void type_load(host::Session& s) {
  press(s, {"Key J"});
  press(s, {"Key Symbol Shift", "Key P"});
  press(s, {"Key Symbol Shift", "Key P"});
  press(s, {"Key Return"});
}

// Runs until the bottom lines show a report ("0 OK", or an error), up to `limit` frames; the screen's text.
std::string until_report(host::Session& s, int limit) {
  for (int f = 0; f < limit; f += 25) {
    run(s, 25);
    const auto text = screen_text(s);
    const auto bottom = text.substr(text.size() > 70 ? text.size() - 70 : 0);
    if (bottom.find(", ") != std::string::npos && bottom.find(':') != std::string::npos) {
      return text;
    }
  }
  return screen_text(s);
}

} // namespace

// The Interface 1's own BASIC on a blank cartridge (every byte &FF): FORMAT names it, SAVE * writes the screen to
// it, LOAD * reads it back, and CAT 1 lists it. The cartridge comes back as a written MDR holding the file.
TEST_CASE("Interface 1: FORMAT, SAVE, LOAD and CAT on a Microdrive cartridge", "[zx][if1][local]") {
  if (!have("zx.if1")) {
    SKIP("the Interface 1 ROM is local only (tests/data/local/firmware/zxspectrum)");
  }
  using B = Basic;
  Basic b;
  const auto m1 = [] {
    auto v = B::text("\"m\";");
    const auto one = B::num(1);
    v.insert(v.end(), one.begin(), one.end());
    v.push_back(';');
    return v;
  }();
  b.line(10, {{0xD0}, m1, B::text("\"TEST\"")});                                        // FORMAT "m";1;"TEST"
  b.line(20, {{0xF8, '*'}, m1, B::text("\"pic\""), {0xAF}, B::num(16384), {','}, B::num(6912)});  // SAVE *...CODE
  b.line(30, {{0xFB}});                                                                 // CLS
  b.line(40, {{0xEF, '*'}, m1, B::text("\"pic\""), {0xAF}});                            // LOAD *"m";1;"pic" CODE
  b.line(50, {{0xCF}, B::num(1)});                                                      // CAT 1
  std::vector<std::uint8_t> blank(cores::zx::MicrodriveCartridge::kBlockLength * 254 + 1, 0xFF);
  blank.back() = 0;  // not write protected

  auto s = boot();
  const auto slots = s->core().service<emu::MediaBay>()->slots();
  std::size_t mdr1 = slots.size();
  for (std::size_t i = 0; i < slots.size(); ++i) {
    if (slots[i].id == "mdr1") {
      mdr1 = i;
    }
  }
  REQUIRE(mdr1 < slots.size());
  run(*s, 150);
  s->insert_media(mdr1, blank, "blank.mdr", "C:/somewhere/blank.mdr");
  s->insert_media(0, program_tape(b), "if1test.tap");
  type_load(*s);
  const auto text = until_report(*s, 6000);
  INFO(text);
  CHECK(text.find("TEST") != std::string::npos);  // CAT 1: the cartridge's name...
  CHECK(text.find("pic") != std::string::npos);   // ...and its file
  CHECK(text.find("0 OK") != std::string::npos);
  const auto written = s->written_media();
  REQUIRE(written.size() == 1);
  CHECK(written[0].extension == "mdr");
  CHECK(written[0].image.size() == blank.size());
  // a record named "pic" on the cartridge (a block's record descriptor: its name at offset 15 + 4)
  bool found = false;
  for (std::size_t blk = 0; blk < 254; ++blk) {
    found = found || std::memcmp(written[0].image.data() + blk * 543 + 19, "pic", 3) == 0;
  }
  CHECK(found);
  // the catalogue the disk panel and disk-info show: the cartridge's name, the file with its header
  const auto report = cores::zx::mdr_report(cores::zx::MicrodriveCartridge::from_mdr(written[0].image), "blank.mdr");
  CHECK(report.label == "TEST");
  REQUIRE(report.files.size() == 1);
  CHECK(report.files[0].name == "pic");
  CHECK(report.files[0].detail == "CODE 16384,6912");
  CHECK(report.files[0].size == 6912 + 9);  // (the header in the first record)
  CHECK(report.free_bytes > 100'000);
  // and the disk panel's drive for Microdrive 1, the cartridge in it
  const auto* info = s->core().service<emu::DiskInfo>();
  REQUIRE(info != nullptr);
  REQUIRE(info->disk_drives() == 2);
  CHECK(info->drive_slot_id(0) == "mdr1");
  const auto live = info->disk_report(0);
  REQUIRE(live.has_value());
  CHECK(live->filesystem == "Microdrive");
}

// Eight Microdrives chained (the "microdrives" sync setting): eight slots, and CAT 8 reads the cartridge in the last.
TEST_CASE("Interface 1: CAT 8 with eight Microdrives chained (TOSEC, local)", "[zx][if1][local]") {
  const auto booty = kLocal / "zx/mdr/Booty (1984)(Firebird).mdr";
  if (!have("zx.if1") || !std::filesystem::exists(booty)) {
    SKIP("the Interface 1 ROM or the Booty cartridge is not in tests/data/local");
  }
  Basic b;
  b.line(10, {{0xCF}, Basic::num(8)});  // CAT 8
  auto sync = sync_with_if1();
  sync.set("microdrives", std::int64_t{8});
  host::SessionOptions o;
  o.firmware = firmware().provider(zx().firmware());
  auto s = std::make_unique<host::Session>(zx(), sync, emu::SettingsValues(zx().settings_schema()), o);
  const auto slots = s->core().service<emu::MediaBay>()->slots();
  std::size_t mdr8 = slots.size();
  int microdrives = 0;
  for (std::size_t i = 0; i < slots.size(); ++i) {
    if (slots[i].id.starts_with("mdr")) {
      ++microdrives;
    }
    if (slots[i].id == "mdr8") {
      mdr8 = i;
    }
  }
  CHECK(microdrives == 8);
  REQUIRE(mdr8 < slots.size());
  run(*s, 150);
  s->insert_media(mdr8, file(booty), booty.filename().string());
  s->insert_media(0, program_tape(b), "cat8.tap");
  type_load(*s);
  const auto text = until_report(*s, 6000);
  INFO(text);
  CHECK(text.find("run") != std::string::npos);  // Booty's files
  CHECK(text.find("0 OK") != std::string::npos);
  const auto* info = s->core().service<emu::DiskInfo>();
  REQUIRE(info != nullptr);
  CHECK(info->disk_drives() == 8);
  CHECK(info->drive_slot_id(7) == "mdr8");
}

// RUN with no program in memory loads "run" from Microdrive 1 (the Interface 1's own shortcut): TOSEC's Microdrive
// copies of Booty (Firebird) and Exolon (Hewson) start.
TEST_CASE("Interface 1: RUN loads a Microdrive game (TOSEC, local)", "[zx][if1][local]") {
  if (!have("zx.if1")) {
    SKIP("the Interface 1 ROM is local only (tests/data/local/firmware/zxspectrum)");
  }
  for (const char* game : {"Booty (1984)(Firebird).mdr", "Exolon (1987)(Hewson Consultants)(48K-128K).mdr"}) {
    const auto path = kLocal / "zx/mdr" / game;
    if (!std::filesystem::exists(path)) {
      SKIP("the Microdrive cartridges are local only (tests/data/local/zx/mdr)");
    }
    INFO(game);
    auto s = boot();
    const auto slots = s->core().service<emu::MediaBay>()->slots();
    std::size_t mdr1 = 0;
    for (std::size_t i = 0; i < slots.size(); ++i) {
      if (slots[i].id == "mdr1") {
        mdr1 = i;
      }
    }
    run(*s, 150);
    s->insert_media(mdr1, file(path), game);
    press(*s, {"Key R"});  // RUN
    press(*s, {"Key Return"});
    run(*s, 1500);
    const auto text = screen_text(*s);
    INFO(text);
    // the game's screen: not BASIC's (no report at the bottom), its own colours
    int colours = 0;
    std::vector<bool> seen(256);
    for (std::uint16_t a = 0x5800; a < 0x5B00; ++a) {
      const auto at = peek(*s, a);
      if (!seen[at]) {
        seen[at] = true;
        ++colours;
      }
    }
    CHECK(colours >= 4);
    CHECK(text.find("OK,") == std::string::npos);
    CHECK(text.find("not found") == std::string::npos);
    CHECK(!s->core().service<emu::MediaBay>()->queue(mdr1).empty());
  }
}

// A printer on the Interface 1's RS232 port (the Printer setting on a 48K with the Interface 1): OPEN #4;"t" and
// PRINT #4;"HI" send the text at the ROM's 9600 baud, which reaches the session's printer sink.
TEST_CASE("Interface 1: PRINT # to the RS232 port prints", "[zx][if1][printer][local]") {
  if (!have("zx.if1")) {
    SKIP("the Interface 1 ROM is local only (tests/data/local/firmware/zxspectrum)");
  }
  using B = Basic;
  Basic b;
  b.line(10, {{0xD3}, B::num(4), B::text(";\"t\":"), {0xF5, '#'}, B::num(4), B::text(";\"HI\"")});
  auto s = boot("Edition2", true);
  REQUIRE(s->has_printer());
  std::string out;
  s->set_printer_sink([&](std::span<const std::uint8_t> bytes) { out.append(bytes.begin(), bytes.end()); });
  run(*s, 150);
  s->insert_media(0, program_tape(b), "print.tap");
  type_load(*s);
  const auto text = until_report(*s, 3000);
  INFO(text);
  INFO("printed: " << out);
  CHECK(text.find("0 OK") != std::string::npos);
  CHECK(out.find("HI") != std::string::npos);
}

// With the Interface 1 fitted (no cartridge), a state saved at N/2 and reloaded runs the same.
TEST_CASE("Interface 1: determinism", "[zx][if1][local]") {
  if (!have("zx.if1")) {
    SKIP("the Interface 1 ROM is local only (tests/data/local/firmware/zxspectrum)");
  }
  host::SessionOptions o;
  o.firmware = firmware().provider(zx().firmware());
  const auto report = host::verify_determinism(zx(), sync_with_if1(), 200, 1, o);
  INFO(report.check << " at frame " << report.frame << ": " << report.detail);
  CHECK(report.passed);
}

// Snapshots: a 48K's with the Interface 1 paged in says so in a .z80 (hardware "48K + If.1", byte 36 &FF) and an
// SZX (its IF1 block), and reads back the same; one without it says nothing.
TEST_CASE("Interface 1: snapshots carry its paging", "[zx][if1]") {
  namespace zx = cores::zx;
  zx::Snapshot snap;
  snap.banks[5] = std::vector<std::uint8_t>(0x4000, 0);
  snap.banks[2] = std::vector<std::uint8_t>(0x4000, 0);
  snap.banks[0] = std::vector<std::uint8_t>(0x4000, 0);
  for (const bool paged : {true, false}) {
    snap.if1_paged = paged;
    const auto z80 = zx::write_z80(snap);
    CHECK(z80[34] == 1);
    CHECK(zx::read_z80(z80).if1_paged == paged);
    CHECK(zx::read_szx(zx::write_szx(snap)).if1_paged == paged);
  }
  snap.if1_paged.reset();
  CHECK(!zx::read_z80(zx::write_z80(snap)).if1_paged.has_value());
  CHECK(!zx::read_szx(zx::write_szx(snap)).if1_paged.has_value());
}

// The cartridge image: a short one is refused, the write-protect byte read, and the bytes come back as written.
TEST_CASE("Interface 1: MDR cartridge images", "[zx][if1]") {
  using C = cores::zx::MicrodriveCartridge;
  CHECK_THROWS(C::from_mdr(std::vector<std::uint8_t>(C::kBlockLength * 5)));
  CHECK_THROWS(C::from_mdr(std::vector<std::uint8_t>(C::kBlockLength * 20 + 7)));
  std::vector<std::uint8_t> image(C::kBlockLength * 20 + 1, 0x5A);
  image.back() = 1;
  auto c = C::from_mdr(image);
  CHECK(c.blocks() == 20);
  CHECK(c.write_protected());
  CHECK(!c.dirty());
  c.set(100, 0x12);
  CHECK(c.dirty());
  auto back = c.to_mdr();
  CHECK(back.size() == image.size());
  CHECK(back[100] == 0x12);
  CHECK(back.back() == 1);
}
