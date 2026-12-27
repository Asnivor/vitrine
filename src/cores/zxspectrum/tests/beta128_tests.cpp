// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Beta 128 disk interface on a 48K (the "Disk interface" setting): RANDOMIZE USR 15616 pages TR-DOS in and
// starts it, and RUN "F.D.M." at its prompt runs a TOSEC TR-DOS disk's game. Local: the TR-DOS ROM in
// tests/data/local/firmware/zxspectrum, the disk in tests/data/local/disks; otherwise it skips.

#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/runner.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <set>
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

emu::SettingsValues beta_sync() {
  emu::SettingsValues sync(zx().sync_schema());
  sync.set("machine", std::string("ZXSpectrum48"));
  sync.set("disk_interface", std::string("Beta128"));
  return sync;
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

// The screen as 24 lines of 32 characters, read with the 48K ROM's font (its &3D00, from the ROM's own domain).
std::string screen_text(host::Session& s, const char* rom_domain = "ROM - 48K BASIC") {
  auto* rom = s.core().service<emu::MemoryDomains>()->find(rom_domain);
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
      for (int g = 0; g < 96 && rom != nullptr; ++g) {
        bool same = true;
        for (int py = 0; py < 8 && same; ++py) {
          same = rom->peek(static_cast<std::uint64_t>(0x3D00 + g * 8 + py)) == cell[py];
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

std::size_t colours(host::Session& s) {
  const auto v = s.core().video();
  std::set<std::uint32_t> c;
  for (int y = 0; y < v.height; ++y) {
    for (int x = 0; x < v.width; ++x) {
      c.insert(v.row(y)[x]);
    }
  }
  return c.size();
}

// Drive A's TR-DOS catalogue, as the disk panel has it: "TR-DOS: name<t>(detail,size) ...".
std::string catalogue(host::Session& s) {
  const auto r = s.core().service<emu::DiskInfo>()->disk_report(0);
  REQUIRE(r.has_value());
  std::string names = r->filesystem + ":";
  for (const auto& f : r->files) {
    names += " " + f.name + "(" + f.detail + "," + std::to_string(f.size) + ")";
  }
  return names;
}

} // namespace

TEST_CASE("Beta 128: TR-DOS starts on a 48K and boots a disk (local)", "[zx][beta128][local]") {
  const auto disk = kLocal / "disks" /
                    "1st Division Manager (1991)(Code Masters)(48K-128K)[h Green Slimers '94][aka First Division Manager].scl";
  if (!have("zx.romtrdos") || !std::filesystem::exists(disk)) {
    SKIP("the TR-DOS ROM and the disk are local only");
  }
  host::SessionOptions o;
  o.firmware = firmware().provider(zx().firmware());
  host::Session s(zx(), beta_sync(), emu::SettingsValues(zx().settings_schema()), o);
  const auto slots = s.core().service<emu::MediaBay>()->slots();
  REQUIRE(slots.size() > 1);
  CHECK(slots[1].id == "disk");
  std::ifstream in(disk, std::ios::binary);
  s.insert_media(1, {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()}, disk.filename().string());
  run(s, 150);
  // RANDOMIZE USR 15616: TR-DOS's entry at &3D00, which pages its ROM in
  press(s, {"Key T"});
  press(s, {"Key Caps Shift", "Key Symbol Shift"});
  press(s, {"Key L"});
  for (const char* k : {"Key 1", "Key 5", "Key 6", "Key 1", "Key 6"}) {
    press(s, {k});
  }
  press(s, {"Key Return"});
  run(s, 100);
  const auto prompt = screen_text(s);
  INFO("TR-DOS:\n" << prompt);
  CHECK(prompt.find("TR-DOS") != std::string::npos);  // its title line
  // RUN "F.D.M.": the game's BASIC (the disk has no "boot")
  press(s, {"Key R"});
  press(s, {"Key Symbol Shift", "Key P"});
  for (const char* k : {"Key F", "Key D", "Key M"}) {
    press(s, {"Key Caps Shift", k});
    press(s, {"Key Symbol Shift", "Key M"});
  }
  press(s, {"Key Symbol Shift", "Key P"});
  press(s, {"Key Return"});
  run(s, 1500);
  const auto game = screen_text(s);
  INFO("then:\n" << game);
  CHECK(game != prompt);
  CHECK(game.find("No disk") == std::string::npos);
  CHECK(game.find("TR-DOS") == std::string::npos);  // (the game's loading screen over it)
  CHECK(colours(s) >= 3);
}

// On a 128: 128 BASIC (the menu's second item) runs RANDOMIZE USR 15616 through the 48 BASIC ROM, so the fetch at
// &3D00 is from it and TR-DOS pages in (with the 128's editor ROM in, &3D00 would not page it).
TEST_CASE("Beta 128: TR-DOS starts from 128 BASIC (local)", "[zx][beta128][local]") {
  if (!have("zx.romtrdos")) {
    SKIP("the TR-DOS ROM is local only");
  }
  host::SessionOptions o;
  o.firmware = firmware().provider(zx().firmware());
  auto sync = beta_sync();
  sync.set("machine", std::string("ZXSpectrum128"));
  host::Session s(zx(), sync, emu::SettingsValues(zx().settings_schema()), o);
  run(s, 200);                   // the 128's menu
  press(s, {"Key Caps Shift", "Key 6"});  // down from Tape Loader...
  press(s, {"Key Return"});                 // ...to 128 BASIC
  run(s, 50);
  for (const char c : std::string("randomize usr 15616")) {
    if (c == ' ') {
      press(s, {"Key Space"});
    } else {
      const std::string key = std::string("Key ") + static_cast<char>(c >= 'a' ? c - 'a' + 'A' : c);
      press(s, {key.c_str()});
    }
  }
  press(s, {"Key Return"});
  run(s, 100);
  const auto text = screen_text(s, "ROM - 48K BASIC");
  INFO(text);
  CHECK(text.find("TR-DOS") != std::string::npos);
}

// The magic button: its NMI pages TR-DOS in (Fuse's z80_nmi), and TR-DOS 6.04's &0066 saves the registers and
// works the drive. TR-DOS must have started first: its routine calls the 48K ROM through &5CC2, a RET TR-DOS puts
// in its system variables (before that, BASIC's memory). It saves the 48K from &4000 to the disk as "@" (CODE, at
// &FF10 as its header has it) and comes back to the TR-DOS prompt. The disk panel's catalogue shows the new file.
TEST_CASE("Beta 128: the magic button (local)", "[zx][beta128][local]") {
  const auto disk = kLocal / "disks" /
                    "1st Division Manager (1991)(Code Masters)(48K-128K)[h Green Slimers '94][aka First Division Manager].scl";
  if (!have("zx.romtrdos") || !std::filesystem::exists(disk)) {
    SKIP("the TR-DOS ROM and the disk are local only");
  }
  host::SessionOptions o;
  o.firmware = firmware().provider(zx().firmware());
  host::Session s(zx(), beta_sync(), emu::SettingsValues(zx().settings_schema()), o);
  std::ifstream in(disk, std::ios::binary);
  s.insert_media(1, {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()}, disk.filename().string());
  run(s, 150);
  press(s, {"Key T"});
  press(s, {"Key Caps Shift", "Key Symbol Shift"});
  press(s, {"Key L"});
  for (const char* k : {"Key 1", "Key 5", "Key 6", "Key 1", "Key 6"}) {
    press(s, {k});
  }
  press(s, {"Key Return"});
  run(s, 100);
  const auto before = catalogue(s);
  press(s, {"Snapshot Button"});
  run(s, 600);
  const auto after = catalogue(s);
  const auto text = screen_text(s);
  INFO("before: " << before << "\nafter: " << after << "\n" << text);
  CHECK(before.find(" @<C>") == std::string::npos);
  CHECK(after.find(" @<C>(CODE 65296,0,49152)") != std::string::npos);
  CHECK(text.find("TR-DOS") != std::string::npos);
  CHECK(text.find("A>") != std::string::npos);
}

// The Pentagon's own magic button: TR-DOS from its 128 menu (the fifth item), then the button, as on the Beta 128.
TEST_CASE("Pentagon: the magic button (local)", "[zx][beta128][local]") {
  const auto disk = kLocal / "disks" /
                    "1st Division Manager (1991)(Code Masters)(48K-128K)[h Green Slimers '94][aka First Division Manager].scl";
  if (!have("zx.romtrdos") || !have("zx.rompentagon") || !std::filesystem::exists(disk)) {
    SKIP("the Pentagon's and TR-DOS's ROMs and the disk are local only");
  }
  host::SessionOptions o;
  o.firmware = firmware().provider(zx().firmware());
  emu::SettingsValues sync(zx().sync_schema());
  sync.set("machine", std::string("Pentagon128"));
  host::Session s(zx(), sync, emu::SettingsValues(zx().settings_schema()), o);
  std::ifstream in(disk, std::ios::binary);
  s.insert_media(1, {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()}, disk.filename().string());
  run(s, 800);  // the 128 menu
  for (int i = 0; i < 4; ++i) {
    press(s, {"Key Caps Shift", "Key 6"});
  }
  press(s, {"Key Return"});
  run(s, 150);
  const auto before = catalogue(s);
  press(s, {"Snapshot Button"});
  run(s, 1500); // (65K, at the drive's own speed)
  const auto after = catalogue(s);
  const auto text = screen_text(s);
  INFO("before: " << before << "\nafter: " << after << "\n" << text);
  CHECK(before.find(" @<C>") == std::string::npos);
  // on a 128K machine it saves the 48K as "@" (its header's address 2 less: the stack differs), then bank 7 as "@7"
  // and 256 bytes as "@8"
  CHECK(after.find(" @<C>(CODE 65294,0,49152)") != std::string::npos);
  CHECK(after.find(" @7<C>(CODE 49152,16384,16384)") != std::string::npos);
  CHECK(after.find(" @8<C>(CODE 16640,256,256)") != std::string::npos);
  CHECK(text.find("A>") != std::string::npos);
}

// With the Beta 128 fitted (no disk), a state saved at N/2 and reloaded runs the same.
TEST_CASE("Beta 128: determinism on a 48K", "[zx][beta128][local]") {
  if (!have("zx.romtrdos")) {
    SKIP("the TR-DOS ROM is local only");
  }
  host::SessionOptions o;
  o.firmware = firmware().provider(zx().firmware());
  const auto report = host::verify_determinism(zx(), beta_sync(), 200, 1, o);
  INFO(report.check << " at frame " << report.frame << ": " << report.detail);
  CHECK(report.passed);
}
