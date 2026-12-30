// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// MGT's disk interfaces on a 48K (hardware/mgt_interfaces): a +D boots G+DOS from disk (the Plus D
// Disc Manager), and a DISCiPLE loads GDOS 3d from its system tape. Local: the ROMs in
// tests/data/local/firmware/zxspectrum, the media in tests/data/local/mgt; otherwise they skip.

#include "cores/registry.h"
#include "cores/zxspectrum/hardware/mgt_interfaces.h"
#include "cores/zxspectrum/media/rzx.h"
#include "cores/zxspectrum/media/snapshot.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/runner.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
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

std::unique_ptr<host::Session> boot(const char* interface) {
  emu::SettingsValues sync(zx().sync_schema());
  sync.set("machine", std::string("ZXSpectrum48"));
  sync.set("disk_interface", std::string(interface));
  host::SessionOptions o;
  o.firmware = firmware().provider(zx().firmware());
  return std::make_unique<host::Session>(zx(), sync, emu::SettingsValues(zx().settings_schema()), o);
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

// The screen as 24 lines of 32 characters, read with the 48K ROM's font (&3D00 of its own domain).
std::string screen_text(host::Session& s) {
  auto* rom = s.core().service<emu::MemoryDomains>()->find("ROM - 48K BASIC");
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

} // namespace

// RUN on a +D with no program loads +SYS from drive 1. The +D's ROM starts it with a Force Interrupt
// and waits for index pulses, so the WD1772 must turn the motor on for one (as Fuse's does).
TEST_CASE("+D: G+DOS boots from disk and runs the Disc Manager", "[zx][mgt][plusd][local]") {
  const auto disk = kLocal / "mgt/plusd_disc_manager.mgt";
  if (!have("zx.plusd") || !std::filesystem::exists(disk)) {
    SKIP("the +D ROM or the Disc Manager disk is not in tests/data/local");
  }
  auto s = boot("PlusD");
  run(*s, 150);
  s->insert_media(1, file(disk), "plusd_disc_manager.mgt");
  press(*s, {"Key R"});  // RUN
  press(*s, {"Key Return"});
  run(*s, 1200);
  CHECK(peek(*s, 0x5C3A) == 0xFF);  // ERR_NR: no report (a failed boot says CHECK DISC)
  CHECK(!s->core().counters().is_lag);  // the Disc Manager's menu is reading the keyboard
  // the interface's own memory as domains: its 8K ROM, and its 8K RAM, which now holds G+DOS from the disk
  auto* domains = s->core().service<emu::MemoryDomains>();
  auto* rom = domains->find("+D ROM");
  auto* ram = domains->find("+D RAM");
  REQUIRE(rom != nullptr);
  REQUIRE(ram != nullptr);
  CHECK(rom->size() == 0x2000);
  CHECK(ram->size() == 0x2000);
  int used = 0;
  for (std::uint64_t a = 0; a < ram->size(); ++a) {
    used += ram->peek(a) != 0 ? 1 : 0;
  }
  CHECK(used > 4096);
}

// The disk panel sees both drives: each its own report, by the disk in that drive.
TEST_CASE("+D: the disk panel's report for each drive", "[zx][mgt][plusd][diskinfo][local]") {
  if (!have("zx.plusd")) {
    SKIP("the +D ROM is not in tests/data/local");
  }
  auto s = boot("PlusD");
  const auto* info = s->core().service<emu::DiskInfo>();
  REQUIRE(info != nullptr);
  CHECK(info->disk_drives() == 2);
  const auto slots = s->core().service<emu::MediaBay>()->slots();
  std::size_t d2 = 0;
  while (d2 < slots.size() && slots[d2].id != "disk2") {
    ++d2;
  }
  REQUIRE(d2 < slots.size());
  std::vector<std::uint8_t> blank(80 * 2 * 10 * 512, 0);  // an MGT image: 80 cylinders, 2 sides, 10 x 512
  s->insert_media(d2, blank, "second.mgt");
  run(*s, 2);
  CHECK_FALSE(info->disk_report(0).has_value());
  const auto report = info->disk_report(1);
  REQUIRE(report.has_value());
  CHECK(report->name == "second.mgt");
  CHECK(report->cylinders == 80);
  s->insert_media(1, blank, "first.mgt");
  run(*s, 2);
  REQUIRE(info->disk_report(0).has_value());
  CHECK(info->disk_report(0)->name == "first.mgt");
  CHECK(info->disk_report(1)->name == "second.mgt");
}

// The +D's printer port: G+DOS's print routine (ROM &15E4) waits for BUSY (&F7 bit 7) to clear, puts the byte out
// on &F7 and pulses STROBE (bit 6 of &EF) high and low. The same, called with RANDOMIZE USR 32768, prints "HI" to
// the session's printer sink, and nothing more (the boot's write of 0 to &EF strobes nothing).
TEST_CASE("Plus D: the printer port prints to the session's sink", "[zx][mgt][plusd][local]") {
  if (!have("zx.plusd")) {
    SKIP("the +D ROM is not in tests/data/local");
  }
  auto s = boot("PlusD");
  REQUIRE(s->has_printer());
  std::string out;
  s->set_printer_sink([&](std::span<const std::uint8_t> bytes) { out.append(bytes.begin(), bytes.end()); });
  run(*s, 150);
  std::vector<std::uint8_t> code;
  for (const std::uint8_t c : {'H', 'I'}) {
    // wait: IN A,(&F7) : BIT 7,A : JR NZ,wait; OUT (&F7),c; then STROBE up and down
    code.insert(code.end(), {0xDB, 0xF7, 0xCB, 0x7F, 0x20, 0xFA, 0x3E, c, 0xD3, 0xF7, 0x3E, 0x40, 0xD3, 0xEF, 0xAF,
                             0xD3, 0xEF});
  }
  code.push_back(0xC9);  // RET
  auto* bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
  for (std::size_t i = 0; i < code.size(); ++i) {
    bus->poke(32768 + i, code[i]);
  }
  press(*s, {"Key T"});  // RANDOMIZE
  press(*s, {"Key Caps Shift", "Key Symbol Shift"});
  press(*s, {"Key L"});  // USR
  for (const char* k : {"Key 3", "Key 2", "Key 7", "Key 6", "Key 8"}) {
    press(*s, {k});
  }
  press(*s, {"Key Return"});
  run(*s, 20);
  CHECK(out == "HI");
}

// LOAD "" on a DISCiPLE with GDOS 3d's system tape: the BASIC and its code load (CONFIG1_C at 40300).
TEST_CASE("DISCiPLE: GDOS 3d loads from its system tape", "[zx][mgt][disciple][local]") {
  const auto tape = kLocal / "mgt/disciple_system_tape_v3d.tzx";
  if (!have("zx.disciple") || !std::filesystem::exists(tape)) {
    SKIP("the DISCiPLE ROM or its system tape is not in tests/data/local");
  }
  auto s = boot("Disciple");
  run(*s, 150);
  s->insert_media(0, file(tape), "disciple_system_tape_v3d.tzx");
  press(*s, {"Key J"});
  press(*s, {"Key Symbol Shift", "Key P"});
  press(*s, {"Key Symbol Shift", "Key P"});
  press(*s, {"Key Return"});
  run(*s, 16000);
  const std::uint8_t expected[] = {0x21, 0x3B, 0x9F, 0x22, 0x87, 0x9D, 0x21, 0xA4};
  for (std::size_t i = 0; i < sizeof expected; ++i) {
    INFO("byte " << i);
    CHECK(peek(*s, static_cast<std::uint16_t>(40300 + i)) == expected[i]);
  }
}

// LOAD "" on a +D with its system tape (TOSEC's v2a, MGT's own; the older local dump has CONFIG3_C as &FF only,
// backlog 14): the BASIC and its code load, CONFIG3_C's 60 bytes at 49000 among them.
TEST_CASE("Plus D: the system tape's code loads (v2a)", "[zx][mgt][plusd][local]") {
  const auto tape = kLocal / "mgt/plusd_system_tape_v2a.tzx";
  if (!have("zx.plusd") || !std::filesystem::exists(tape)) {
    SKIP("the +D ROM or the v2a system tape is not in tests/data/local");
  }
  auto s = boot("PlusD");
  run(*s, 150);
  s->insert_media(0, file(tape), "plusd_system_tape_v2a.tzx");
  press(*s, {"Key J"});
  press(*s, {"Key Symbol Shift", "Key P"});
  press(*s, {"Key Symbol Shift", "Key P"});
  press(*s, {"Key Return"});
  run(*s, 16000);
  const std::uint8_t expected[] = {0xCF, 0x47, 0x21, 0x00, 0xA5, 0x11, 0x00, 0x20};
  for (std::size_t i = 0; i < sizeof expected; ++i) {
    INFO("byte " << i);
    CHECK(peek(*s, static_cast<std::uint16_t>(49000 + i)) == expected[i]);
  }
}

namespace {

// A key held long enough for the system utility's keyboard reads (it scans now and then, not every frame).
void hold(host::Session& s, std::initializer_list<const char*> names, int frames = 25) {
  auto in = s.make_input();
  for (const auto* n : names) {
    if (const auto b = s.controller().find_button(n)) {
      in.set_pressed(*b, true);
    }
  }
  for (int i = 0; i < frames; ++i) {
    s.run_frame(in);
  }
  run(s, 10);
}

// Plan item 5's SAVE, LOAD and (the +D's: 4 in its menu) snapshot button, on a machine that has just booted its new
// system disk (G+DOS or GDOS, whose commands are the same). The DISCiPLE's snapshot goes to the other drive (see
// docs/disciple.md), so it isn't tried there.
void save_load_and_snapshot(host::Session& machine, bool snapshot = true) {
  auto* s = &machine;
  // SAVE and LOAD: SAVE d1"scr" CODE 16384,4096 (the screen's top two thirds, which hold the DOS's
  // banner and don't change while typing), then LOAD d1"scr" CODE 32768: the same bytes back. (Not the ROM: the DOS
  // runs with the interface's own ROM and RAM paged in at $0000-$1FFF, so a SAVE from there saves those, as on
  // the hardware.)
  // each key held 8 frames and let go for 12 (GDOS misses quicker ones: "4096" became "496")
  const auto type = [&](std::initializer_list<std::initializer_list<const char*>> keys) {
    for (const auto& k : keys) {
      hold(*s, k, 8);
      run(*s, 2);
    }
  };
  const std::initializer_list<const char*> quote = {"Key Symbol Shift", "Key P"};
  const std::initializer_list<const char*> code = {"Key Caps Shift", "Key Symbol Shift"};  // E mode, then I: CODE
  type({{"Key P"}, quote, {"Key V"}, {"Key I"}, {"Key T"}, {"Key R"}, {"Key I"}, {"Key N"}, {"Key E"}, quote,
        {"Key Return"}});  // PRINT "vitrine" at the top (GDOS, unlike G+DOS, leaves the screen blank)
  run(*s, 50);
  std::vector<std::uint8_t> saved(4096);
  for (std::uint16_t i = 0; i < 4096; ++i) {
    saved[i] = peek(*s, static_cast<std::uint16_t>(16384 + i));
  }
  type({{"Key S"}, {"Key D"}, {"Key 1"}, quote, {"Key S"}, {"Key C"}, {"Key R"}, quote, code, {"Key I"}, {"Key 1"},
        {"Key 6"}, {"Key 3"}, {"Key 8"}, {"Key 4"}, {"Key Symbol Shift", "Key N"}, {"Key 4"}, {"Key 0"}, {"Key 9"},
        {"Key 6"}, {"Key Return"}});
  run(*s, 1500);
  CHECK(peek(*s, 0x5C3A) == 0xFF);  // 0 OK
  type({{"Key J"}, {"Key D"}, {"Key 1"}, quote, {"Key S"}, {"Key C"}, {"Key R"}, quote, code, {"Key I"}, {"Key 3"},
        {"Key 2"}, {"Key 7"}, {"Key 6"}, {"Key 8"}, {"Key Return"}});
  run(*s, 1500);
  CHECK(peek(*s, 0x5C3A) == 0xFF);
  int same = 0;
  int lit = 0;
  for (std::uint16_t i = 0; i < 4096; ++i) {
    same += peek(*s, static_cast<std::uint16_t>(32768 + i)) == saved[i] ? 1 : 0;
    lit += saved[i] != 0 ? 1 : 0;
  }
  CHECK(lit > 20);  // (the text: something to compare)
  CHECK(same == 4096);

  // LPRINT "hi" (E mode, then C): the DOS's own print routine (G+DOS's in its ROM, GDOS's loaded with it) sends it
  // through the interface's printer port to the session's sink
  std::string printed;
  s->set_printer_sink([&](std::span<const std::uint8_t> bytes) { printed.append(bytes.begin(), bytes.end()); });
  type({code, {"Key C"}, quote, {"Key H"}, {"Key I"}, quote, {"Key Return"}});
  run(*s, 100);
  INFO("printed: " << printed);
  CHECK(printed.starts_with("hi"));
  s->set_printer_sink(nullptr);

  if (!snapshot) {
    return;
  }
  // the snapshot button: BORDER 2 first (BORDCR, &5C48, a mark the reset undoes), then NMI and 4 save a
  // 48K snapshot ("Snap" and a letter). After a reset and RUN the border is the default again; LOAD p<n>, its number in
  // the catalogue (by name, "Snap C" is an invalid file name), brings the snapshot's machine back, its border with it
  type({{"Key B"}, {"Key 2"}, {"Key Return"}});
  run(*s, 50);
  const auto bordcr = peek(*s, 0x5C48);
  hold(*s, {"Snapshot Button"}, 4);
  run(*s, 50);
  hold(*s, {"Key 4"});
  run(*s, 3000);  // (48K to write: 97 sectors)
  hold(*s, {"Key Return"});
  run(*s, 200);
  hold(*s, {"Reset"}, 5);
  run(*s, 300);
  hold(*s, {"Key R"});
  hold(*s, {"Key Return"});
  run(*s, 1500);
  REQUIRE(peek(*s, 0x5C3A) == 0x14);  // the DOS again
  REQUIRE(peek(*s, 0x5C48) != bordcr);  // the reset's border
  // the snapshot's place in the catalogue (the utility's own files are on the disk or not, as its last question went)
  const auto* info = s->core().service<emu::DiskInfo>();
  REQUIRE(info != nullptr);
  const auto report = info->disk_report(0);
  REQUIRE(report.has_value());
  int number = 0;
  std::string names;
  for (std::size_t i = 0; i < report->files.size(); ++i) {
    names += std::to_string(i + 1) + " " + report->files[i].name + " (" + report->files[i].detail + "); ";
    if (report->files[i].name.starts_with("Snap")) {
      number = static_cast<int>(i) + 1;
      CHECK(report->files[i].detail == "48K snapshot");
    }
  }
  INFO("the disk: " << names);
  REQUIRE(number >= 1);
  REQUIRE(number <= 9);
  const std::string digit = "Key " + std::to_string(number);
  type({{"Key J"}, {"Key P"}, {digit.c_str()}, {"Key Return"}});
  run(*s, 1500);
  CHECK(peek(*s, 0x5C48) == bordcr);
  CHECK(peek(*s, 0x5C3A) == 0xFF);
}

} // namespace

// The +D's plan item 5: a system disk made with the system tape (v2a), then booted. The utility's questions all take
// their defaults (Return), it formats the blank disk in drive 1 and saves SYSTEM and itself; after a reset, RUN boots
// G+DOS from that disk ("O.K. G+DOS": ERR_NR &14), where a blank disk gives &07.
TEST_CASE("Plus D: a system disk made from the system tape boots with RUN, then SAVE, LOAD and a snapshot", "[zx][mgt][plusd][local][.slow]") {
  const auto tape = kLocal / "mgt/plusd_system_tape_v2a.tzx";
  if (!have("zx.plusd") || !std::filesystem::exists(tape)) {
    SKIP("the +D ROM or the v2a system tape is not in tests/data/local");
  }
  auto s = boot("PlusD");
  run(*s, 150);
  s->insert_media(0, file(tape), "plusd_system_tape_v2a.tzx");
  s->insert_media(1, std::vector<std::uint8_t>(819200, 0), "blank.mgt");
  press(*s, {"Key J"});
  press(*s, {"Key Symbol Shift", "Key P"});
  press(*s, {"Key Symbol Shift", "Key P"});
  press(*s, {"Key Return"});
  run(*s, 16000);
  hold(*s, {"Key Space"});  // past the title
  run(*s, 120);
  for (int i = 0; i < 30; ++i) {  // every question's default, then "format a disc?" yes, "insert it"
    hold(*s, {"Key Return"});
    run(*s, 120);
  }
  hold(*s, {"Key Y"});  // "are you sure?"
  run(*s, 4000);        // formatting
  hold(*s, {"Key Return"});  // save the utility to the disk too: yes
  run(*s, 3000);
  hold(*s, {"Reset"}, 5);
  run(*s, 300);
  hold(*s, {"Key R"});
  hold(*s, {"Key Return"});
  run(*s, 1500);
  CHECK(peek(*s, 0x5C3A) == 0x14);  // "O.K. G+DOS": booted from the new system disk
  save_load_and_snapshot(*s);
}

// The 128 with a +D boots to its menu as one without: the +D pages in on opcode fetches only. (Paged on any read, the
// 128's reset code, which reads &0008 as the operand of its delay loop's JR, gave the +D the machine at once.)
TEST_CASE("Plus D: the 128 boots to its menu with a +D", "[zx][mgt][plusd][local]") {
  if (!have("zx.plusd")) {
    SKIP("the +D ROM is not in tests/data/local");
  }
  const auto digest_after = [](const char* interface) {
    emu::SettingsValues sync(zx().sync_schema());
    sync.set("machine", std::string("ZXSpectrum128"));
    sync.set("disk_interface", std::string(interface));
    host::SessionOptions o;
    o.firmware = firmware().provider(zx().firmware());
    host::Session s(zx(), sync, emu::SettingsValues(zx().settings_schema()), o);
    run(s, 200);
    return s.digest().video;
  };
  CHECK(digest_after("PlusD") == digest_after("None"));
}

namespace {

// The screen's memory (pixels and attributes): still once a screen is drawn, though its options flash (FLASH is an
// attribute bit, the picture changes but not the memory).
std::uint64_t screen_hash(host::Session& s) {
  std::uint64_t h = 1469598103934665603ull;
  for (std::uint16_t a = 0x4000; a < 0x5B00; ++a) {
    h = (h ^ peek(s, a)) * 1099511628211ull;
  }
  return h;
}

// Runs until the screen's memory has stood still for `still` frames (or `limit` frames pass).
void settle(host::Session& s, int still = 40, int limit = 6000) {
  auto last = screen_hash(s);
  int same = 0;
  for (int i = 0; i < limit && same < still; ++i) {
    run(s, 1);
    const auto h = screen_hash(s);
    same = h == last ? same + 1 : 0;
    last = h;
  }
}

// A system utility's questions, each answered with its default (Return), until it formats the disk in drive 1: a
// question that ignores Return (the screen unchanged) is a y/n one, the last ("are you sure?"), answered Y; the
// drive's head moving across the disk says the format has begun. Then the utility's offer to save itself, taken
// (Return). False if no format began within `questions` answers.
bool make_system_disk(host::Session& s, int questions = 150) {
  const auto* info = s.core().service<emu::DiskInfo>();
  REQUIRE(info != nullptr);
  const auto formatting = [&] {
    for (int i = 0; i < 400; ++i) {
      run(s, 1);
      if (info->disk_live(0).cylinder > 2) {
        return true;
      }
    }
    return false;
  };
  settle(s);
  hold(s, {"Key Space"});  // past the title
  for (int q = 0; q < questions; ++q) {
    settle(s);
    const auto before = screen_hash(s);
    hold(s, {"Key Return"});
    settle(s);
    if (screen_hash(s) == before) {
      hold(s, {"Key Y"});
      if (formatting()) {
        while (info->disk_live(0).motor) {
          run(s, 50);
        }
        settle(s, 100);
        hold(s, {"Key Return"});  // save the utility to the disk too: yes
        run(s, 300);
        while (info->disk_live(0).motor) {
          run(s, 50);
        }
        settle(s, 100);
        return true;
      }
    }
  }
  return false;
}

} // namespace

// The DISCiPLE's tests (docs/disciple.md): a system disk made with GDOS 3d's system tape, its questions answered as
// they come (the utility draws slowly, so a fixed count of Returns doesn't work); a reset and RUN boot the system
// from it; then SAVE and LOAD, as on the +D; then a snapshot, onto drive 2 (GDOS's choice), loaded back.
TEST_CASE("DISCiPLE: a system disk made from the system tape boots with RUN, then SAVE, LOAD and a snapshot", "[zx][mgt][disciple][local][.slow]") {
  const auto tape = kLocal / "mgt/disciple_system_tape_v3d.tzx";
  if (!have("zx.disciple") || !std::filesystem::exists(tape)) {
    SKIP("the DISCiPLE ROM or its system tape is not in tests/data/local");
  }
  auto s = boot("Disciple");
  run(*s, 150);
  s->insert_media(0, file(tape), "disciple_system_tape_v3d.tzx");
  s->insert_media(1, std::vector<std::uint8_t>(819200, 0), "blank.mgt");
  press(*s, {"Key J"});
  press(*s, {"Key Symbol Shift", "Key P"});
  press(*s, {"Key Symbol Shift", "Key P"});
  press(*s, {"Key Return"});
  run(*s, 16000);
  REQUIRE(make_system_disk(*s));
  hold(*s, {"Reset"}, 5);
  run(*s, 300);
  hold(*s, {"Key R"});
  hold(*s, {"Key Return"});
  run(*s, 1500);
  REQUIRE(peek(*s, 0x5C3A) == 0x14);  // "O.K. GDOS": booted from the new system disk (a blank one gives &07)
  save_load_and_snapshot(*s, false);

  // the snapshot button: GDOS sends a snapshot to the drive other than the last one used (CAPS SHIFT, which it needs
  // down as the NMI comes, is still down when it reads it again, and flips its drive flag), so a copy of the system
  // disk goes in drive 2 first. BORDER 2 marks the machine; CAPS SHIFT and 4 are held through the button's press.
  const auto slot_of = [&](const char* id) {
    const auto slots = s->core().service<emu::MediaBay>()->slots();
    std::size_t i = 0;
    while (i < slots.size() && slots[i].id != id) {
      ++i;
    }
    REQUIRE(i < slots.size());
    return i;
  };
  const auto written = [&](std::size_t slot) {
    std::vector<std::uint8_t> image;
    for (auto& w : s->written_media()) {
      if (w.slot == slot) {
        image = std::move(w.image);
      }
    }
    REQUIRE(!image.empty());
    return image;
  };
  const auto d1 = slot_of("disk"), d2 = slot_of("disk2");
  s->insert_media(d2, written(d1), "copy.mgt");
  hold(*s, {"Key B"}, 8);
  hold(*s, {"Key 2"}, 8);
  hold(*s, {"Key Return"}, 8);
  run(*s, 50);
  const auto bordcr = peek(*s, 0x5C48);
  {
    auto in = s->make_input();
    in.set_pressed(*s->controller().find_button("Key Caps Shift"), true);
    in.set_pressed(*s->controller().find_button("Key 4"), true);
    auto with_button = in;
    with_button.set_pressed(*s->controller().find_button("Snapshot Button"), true);
    for (int i = 0; i < 30; ++i) {
      s->run_frame(i >= 2 && i < 6 ? with_button : in);
    }
  }
  run(*s, 3000);  // (48K to write)
  // drive 2's disk, with the snapshot, in drive 1: reset, RUN, and the snapshot loaded by its number
  s->insert_media(d1, written(d2), "copy.mgt");
  hold(*s, {"Reset"}, 5);
  run(*s, 300);
  hold(*s, {"Key R"});
  hold(*s, {"Key Return"});
  run(*s, 1500);
  REQUIRE(peek(*s, 0x5C3A) == 0x14);
  REQUIRE(peek(*s, 0x5C48) != bordcr);
  const auto report = s->core().service<emu::DiskInfo>()->disk_report(0);
  REQUIRE(report.has_value());
  int number = 0;
  std::string names;
  for (std::size_t i = 0; i < report->files.size(); ++i) {
    names += std::to_string(i + 1) + " " + report->files[i].name + " (" + report->files[i].detail + "); ";
    if (report->files[i].name.starts_with("Snap")) {
      number = static_cast<int>(i) + 1;
      CHECK(report->files[i].detail == "48K snapshot");
    }
  }
  INFO("the disk: " << names);
  REQUIRE(number >= 1);
  REQUIRE(number <= 9);
  const std::string digit = "Key " + std::to_string(number);
  hold(*s, {"Key J"}, 8);
  hold(*s, {"Key P"}, 8);
  hold(*s, {digit.c_str()}, 8);
  hold(*s, {"Key Return"}, 8);
  run(*s, 1500);
  CHECK(peek(*s, 0x5C48) == bordcr);
}

// The +D's 128K snapshot (docs/plusd.md, plan item 5) on a 128: the system tape from the 128's Tape Loader, the
// system disk made as the DISCiPLE's is (its questions answered as they come), then 128 BASIC (whose editor takes
// words letter by letter): run, border 2, the snapshot button and 5 (128K; it asks whether the screen changed: n);
// after a reset, run again and load p<n> bring the machine back, its border with it.
TEST_CASE("Plus D: a 128K snapshot from the snapshot button, loaded back on a 128", "[zx][mgt][plusd][local][.slow]") {
  const auto tape = kLocal / "mgt/plusd_system_tape_v2a.tzx";
  if (!have("zx.plusd") || !std::filesystem::exists(tape)) {
    SKIP("the +D ROM or the v2a system tape is not in tests/data/local");
  }
  emu::SettingsValues sync(zx().sync_schema());
  sync.set("machine", std::string("ZXSpectrum128"));
  sync.set("disk_interface", std::string("PlusD"));
  host::SessionOptions o;
  o.firmware = firmware().provider(zx().firmware());
  auto session = std::make_unique<host::Session>(zx(), sync, emu::SettingsValues(zx().settings_schema()), o);
  auto* s = session.get();
  run(*s, 200);
  s->insert_media(0, file(tape), "plusd_system_tape_v2a.tzx");
  s->insert_media(1, std::vector<std::uint8_t>(819200, 0), "blank.mgt");
  hold(*s, {"Key Return"}, 8);  // the menu's Tape Loader
  run(*s, 16500);
  REQUIRE(make_system_disk(*s));

  // a word typed in 128 BASIC, letter by letter (a space as SPACE), then ENTER; first an ENTER on the empty line, as
  // the editor takes the first keys after a report to clear it ("border 2" became "rder 2")
  const auto line = [&](const std::string& text) {
    hold(*s, {"Key Return"}, 8);
    run(*s, 50);
    for (const char c : text) {
      if (c == ' ') {
        hold(*s, {"Key Space"}, 8);
      } else {
        const std::string key = std::string("Key ") + static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        hold(*s, {key.c_str()}, 8);
      }
      run(*s, 2);
    }
    hold(*s, {"Key Return"}, 8);
  };
  const auto into_128_basic = [&] {
    hold(*s, {"Reset"}, 5);
    run(*s, 300);
    hold(*s, {"Key Caps Shift", "Key 6"}, 8);  // down: 128 BASIC
    hold(*s, {"Key Return"}, 8);
    run(*s, 100);
    line("run");
    run(*s, 1500);
  };
  into_128_basic();
  REQUIRE(peek(*s, 0x5C3A) == 0x14);  // "O.K. G+DOS"
  line("border 2");
  run(*s, 50);
  const auto bordcr = peek(*s, 0x5C48);
  hold(*s, {"Snapshot Button"}, 4);
  run(*s, 50);
  hold(*s, {"Key 5"});
  run(*s, 200);
  hold(*s, {"Key N"});  // the screen didn't change
  run(*s, 5000);        // (128K to write)
  hold(*s, {"Key Return"});
  run(*s, 200);
  into_128_basic();
  REQUIRE(peek(*s, 0x5C3A) == 0x14);
  REQUIRE(peek(*s, 0x5C48) != bordcr);
  const auto report = s->core().service<emu::DiskInfo>()->disk_report(0);
  REQUIRE(report.has_value());
  int number = 0;
  std::string names;
  for (std::size_t i = 0; i < report->files.size(); ++i) {
    names += std::to_string(i + 1) + " " + report->files[i].name + " (" + report->files[i].detail + "); ";
    if (report->files[i].name.starts_with("Snap")) {
      number = static_cast<int>(i) + 1;
      CHECK(report->files[i].detail == "128K snapshot");
    }
  }
  INFO("the disk: " << names);
  REQUIRE(number >= 1);
  REQUIRE(number <= 9);
  line("load p" + std::to_string(number));
  run(*s, 2500);
  CHECK(peek(*s, 0x5C48) == bordcr);
}

// A Zenobi adventure (TOSEC's Agatha's Folly, 1989; local in tests/data/local/mgt/tosec2023/games): its disk holds a
// BASIC loader and two 48K snapshots but no G+DOS, as Zenobi sold them to +D owners. G+DOS boots from the Disc Manager
// disk (RUN; the copy here has its AUTOMANAGE, AUTOLOADER and AUTOCODE renamed, so that G+DOS, finding no "auto"
// file, stops at BASIC instead of running one), the game's disk goes in, and LOAD p1 runs the loader; 1 picks part one, which loads the title
// screen and the first snapshot: the game starts and waits at its prompt, its code in memory as the snapshot holds it.
TEST_CASE("Plus D: a Zenobi adventure loads from its disk", "[zx][mgt][plusd][local]") {
  const auto system_disk = kLocal / "mgt/plusd_disc_manager.mgt";
  const auto game = kLocal / "mgt/tosec2023/games/Agatha's Folly (1989)(Zenobi).mgt";
  if (!have("zx.plusd") || !std::filesystem::exists(system_disk) || !std::filesystem::exists(game)) {
    SKIP("the +D ROM, the Disc Manager disk or Agatha's Folly is not in tests/data/local");
  }
  // an MGT image's sector: its tracks go side 0 then side 1 of each cylinder; track 128+ is side 1
  const auto at = [](int track, int number) {
    return static_cast<std::size_t>((((track & 0x7F) * 2 + (track >> 7)) * 10 + number - 1) * 512);
  };
  auto system = file(system_disk);
  bool renamed = false;
  for (int e = 0; e < 80; ++e) {  // the directory: tracks 0-3, two 256-byte entries a sector
    const auto entry = at(e / 20, e % 20 / 2 + 1) + static_cast<std::size_t>(e % 2) * 256;
    if (std::string(system.begin() + static_cast<std::ptrdiff_t>(entry) + 1,
                    system.begin() + static_cast<std::ptrdiff_t>(entry) + 5) == "AUTO") {
      system[entry + 1] = 'X';
      renamed = true;
    }
  }
  REQUIRE(renamed);
  auto s = boot("PlusD");
  run(*s, 150);
  s->insert_media(1, system, "plusd_disc_manager.mgt");
  press(*s, {"Key R"});  // RUN: G+DOS from the disk
  press(*s, {"Key Return"});
  run(*s, 1200);
  REQUIRE(peek(*s, 0x5C3A) == 0x14);  // ERR_NR: "O.K. G+DOS", booted with no program to run (CHECK DISC: &07)
  const auto image = file(game);
  s->insert_media(1, image, "Agatha's Folly (1989)(Zenobi).mgt");
  // each key held 8 frames, as G+DOS needs (see save_load_and_snapshot); an ENTER first clears the report
  for (const char* key : {"Key Return", "Key J", "Key P", "Key 1", "Key Return"}) {  // LOAD p1
    hold(*s, {key}, 8);
  }
  settle(*s, 100, 4000);
  hold(*s, {"Key 1"}, 8);  // the loader's menu: part one (LOAD p4, the title screen, then LOAD p2, Folly1)
  run(*s, 1500);            // (the title stands still while the snapshot loads)
  settle(*s, 100, 6000);
  CHECK(peek(*s, 0x5C3A) == 0xFF);
  CHECK(!s->core().counters().is_lag);  // the game's prompt is reading the keyboard
  // Folly1, the directory's second entry, a 48K snapshot, sector by sector: each holds 510 bytes and the next
  // sector's track and number. Its bytes are the RAM from $4000, so the game's code and data are where it put them.
  const auto entry = std::span(image).subspan(at(0, 1) + 256, 256);
  REQUIRE(entry[0] == 5);  // a 48K snapshot
  std::vector<std::uint8_t> snapshot;
  for (int t = entry[13], n = entry[14]; t != 0 && snapshot.size() < 0x10000;) {
    const auto b = std::span(image).subspan(at(t, n), 512);
    snapshot.insert(snapshot.end(), b.begin(), b.begin() + 510);
    t = b[510];
    n = b[511];
  }
  REQUIRE(snapshot.size() >= 0xC000);
  int same = 0;
  for (std::uint32_t a = 0x6000; a < 0x10000; ++a) {
    same += peek(*s, static_cast<std::uint16_t>(a)) == snapshot[a - 0x4000] ? 1 : 0;
  }
  INFO(same << " of 40960 bytes from $6000 as the snapshot holds them");
  CHECK(same > 40960 * 9 / 10);  // (the game's variables and stack have moved on since)
}

// UNI-DOS (S.D. Software, 1990; TOSEC's ROMs and disk, local in tests/data/local), a DOS with subdirectories for the
// +D and DISCiPLE, came as a replacement ROM and a disk. RUN loads its system file (CODE 8192,6654) into the
// interface's RAM, and it says "O.K. Uni-DOS". Its ROM sends a Read Address straight after the Force Interrupt that
// starts the motor, before the drive is up to speed, and gives up if no ID has come in about 1.2 seconds.
TEST_CASE("Plus D and DISCiPLE: UNI-DOS boots from its disk", "[zx][mgt][plusd][disciple][local]") {
  const auto disk = kLocal / "mgt/tosec2023/apps/Uni-Dos (1991)(S.D.).img";
  if (!have("zx.plusd.unidos") || !have("zx.disciple.unidos") || !std::filesystem::exists(disk)) {
    SKIP("the UNI-DOS ROMs or the UNI-DOS disk are not in tests/data/local");
  }
  const auto image = file(disk);
  // the system file, from its sectors (.img order: side 0's 80 tracks, then side 1's): its 9-byte header, then the code
  const auto at = [](int track, int number) {
    return static_cast<std::size_t>(((track & 0x7F) * 10 + (track >> 7) * 800 + number - 1) * 512);
  };
  std::vector<std::uint8_t> code;
  for (int t = image[13], n = image[14]; t != 0 && code.size() < 0x4000;) {
    const auto b = std::span(image).subspan(at(t, n), 512);
    code.insert(code.end(), b.begin(), b.begin() + 510);
    t = b[510];
    n = b[511];
  }
  REQUIRE(code.size() >= 9 + 6654);
  for (const auto& [interface, domain] : {std::pair{"PlusDUniDos", "+D RAM"}, {"DiscipleUniDos", "DISCiPLE RAM"}}) {
    INFO(interface);
    auto s = boot(interface);
    run(*s, 150);
    s->insert_media(1, image, "Uni-Dos (1991)(S.D.).img");
    press(*s, {"Key R"});  // RUN
    press(*s, {"Key Return"});
    run(*s, 1200);
    auto* ram = s->core().service<emu::MemoryDomains>()->find(domain);
    REQUIRE(ram != nullptr);
    int same = 0;
    for (std::uint64_t a = 0; a < 6654; ++a) {
      same += ram->peek(a) == code[9 + a] ? 1 : 0;
    }
    INFO(same << " of 6654 bytes of UNI-DOS in the interface's RAM; ERR_NR " << int(peek(*s, 0x5C3A)));
    CHECK(same > 6000);  // (its variables have moved on since it started)
    CHECK(!s->core().counters().is_lag);  // BASIC is reading the keyboard
  }
}

// The Opus Discovery (Opus Supplies, 1985) on a 48K: RUN with no program loads "run" from drive 1 (its Interface 1
// commands), its WD1770 moving each byte through the NMI. TOSEC's Opus disk of Bradway's Disc Manager starts: the
// "OPUS MANAGER" menu.
TEST_CASE("Opus Discovery: RUN boots a disk (TOSEC, local)", "[zx][mgt][opus][local]") {
  const auto disk = kLocal / "zx/opus/Disc Manager (1987)(Bradway).opd";
  if (!have("zx.opus") || !std::filesystem::exists(disk)) {
    SKIP("the Opus ROM or the Opus disk is not in tests/data/local");
  }
  auto s = boot("Opus");
  const auto slots = s->core().service<emu::MediaBay>()->slots();
  REQUIRE(slots.size() > 1);
  CHECK(slots[1].extensions.front() == "opd");
  run(*s, 150);
  s->insert_media(1, file(disk), disk.filename().string());
  const auto basic = screen_text(*s);
  press(*s, {"Key R"});  // RUN
  press(*s, {"Key Return"});
  run(*s, 1500);
  const auto text = screen_text(*s);
  INFO(text);
  INFO("ERR_NR " << int(peek(*s, 0x5C3A)));
  CHECK(text != basic);
  CHECK(text.find("OPUS MANAGER") != std::string::npos);  // its menu: Disc Doctor, File Transfer...
  CHECK(text.find("not found") == std::string::npos);
  CHECK(text.find("Nonsense") == std::string::npos);
}

// With the Opus fitted (no disk), a state saved at N/2 and reloaded runs the same (its PIA and paging in the state).
TEST_CASE("Opus Discovery: determinism", "[zx][mgt][opus][local]") {
  if (!have("zx.opus")) {
    SKIP("the Opus ROM is not in tests/data/local");
  }
  emu::SettingsValues sync(zx().sync_schema());
  sync.set("machine", std::string("ZXSpectrum48"));
  sync.set("disk_interface", std::string("Opus"));
  host::SessionOptions o;
  o.firmware = firmware().provider(zx().firmware());
  const auto report = host::verify_determinism(zx(), sync, 200, 1, o);
  INFO(report.check << " at frame " << report.frame << ": " << report.detail);
  CHECK(report.passed);
}

// The Didaktik 80 (Didaktik Skalica, 1991) on a 48K: MDOS boots from its ROM at reset (paged in by the fetch from
// &0000), and RUN loads the disk's program, its WD2797's bytes moved through the NMI. TOSEC's D80 of Ultrasoft's
// Jet-Story ("Zadaj RUN!") starts: the game's own screen, no report.
TEST_CASE("Didaktik 80: RUN boots a disk (TOSEC, local)", "[zx][mgt][d80][local]") {
  const auto disk = kLocal / "zx/d80/Jet-Story (1992)(Ultrasoft).d80";
  if (!have("zx.d80") || !std::filesystem::exists(disk)) {
    SKIP("the Didaktik 80 ROM or the D80 disk is not in tests/data/local");
  }
  auto s = boot("Didaktik80");
  const auto slots = s->core().service<emu::MediaBay>()->slots();
  REQUIRE(slots.size() > 1);
  CHECK(slots[1].extensions.front() == "d80");
  // MDOS hands over to BASIC's copyright line once it has looked at its drives
  int frames = 0;
  while (frames < 1000 && screen_text(*s).find("1982") == std::string::npos) {
    run(*s, 10);
    frames += 10;
  }
  const auto basic = screen_text(*s);
  INFO(basic);
  INFO("frames to BASIC " << frames);
  REQUIRE(basic.find("1982") != std::string::npos);
  run(*s, 30);  // (the copyright line is up before BASIC is reading the keyboard)
  s->insert_media(1, file(disk), disk.filename().string());
  press(*s, {"Key R"});  // RUN
  press(*s, {"Key Return"});
  run(*s, 2000);
  const auto text = screen_text(*s);
  INFO(text);
  INFO("ERR_NR " << int(peek(*s, 0x5C3A)));
  CHECK(text != basic);
  CHECK(text.find("OK,") == std::string::npos);
  CHECK(text.find("Nonsense") == std::string::npos);
  // the game's menu (its own font): white text with its options' ON/OFF in magenta
  int inked = 0;
  for (std::uint16_t a = 0x4000; a < 0x5800; ++a) {
    inked += peek(*s, a) != 0 ? 1 : 0;
  }
  bool magenta = false;
  for (std::uint16_t a = 0x5800; a < 0x5B00; ++a) {
    magenta = magenta || (peek(*s, a) & 0x07) == 3;
  }
  CHECK(inked > 300);
  CHECK(magenta);
}

// The Didaktik 80's later board with MDOS 2 (its WD37C65B, polled): MDOS 2 boots to BASIC and RUN loads the same
// TOSEC D80 of Jet-Story to the game's menu.
TEST_CASE("Didaktik 80 (MDOS 2): RUN boots a disk (TOSEC, local)", "[zx][mgt][d80][local]") {
  const auto disk = kLocal / "zx/d80/Jet-Story (1992)(Ultrasoft).d80";
  if (!have("zx.d80mdos2") || !std::filesystem::exists(disk)) {
    SKIP("the MDOS 2 ROM or the D80 disk is not in tests/data/local");
  }
  auto s = boot("Didaktik80Mdos2");
  int frames = 0;
  while (frames < 1000 && screen_text(*s).find("1982") == std::string::npos) {
    run(*s, 10);
    frames += 10;
  }
  const auto basic = screen_text(*s);
  INFO(basic);
  INFO("frames to BASIC " << frames);
  REQUIRE(basic.find("1982") != std::string::npos);
  run(*s, 30);
  s->insert_media(1, file(disk), disk.filename().string());
  press(*s, {"Key R"});  // RUN
  press(*s, {"Key Return"});
  run(*s, 2000);
  const auto text = screen_text(*s);
  INFO(text);
  INFO("ERR_NR " << int(peek(*s, 0x5C3A)));
  CHECK(text != basic);
  CHECK(text.find("OK,") == std::string::npos);
  int inked = 0;
  for (std::uint16_t a = 0x4000; a < 0x5800; ++a) {
    inked += peek(*s, a) != 0 ? 1 : 0;
  }
  bool magenta = false;
  for (std::uint16_t a = 0x5800; a < 0x5B00; ++a) {
    magenta = magenta || (peek(*s, a) & 0x07) == 3;
  }
  CHECK(inked > 300);
  CHECK(magenta);
}

// MDOS 2's board: a state saved at N/2 and reloaded runs the same.
TEST_CASE("Didaktik 80 (MDOS 2): determinism (local)", "[zx][mgt][d80][local]") {
  if (!have("zx.d80mdos2")) {
    SKIP("the MDOS 2 ROM is local only");
  }
  emu::SettingsValues sync(zx().sync_schema());
  sync.set("machine", std::string("ZXSpectrum48"));
  sync.set("disk_interface", std::string("Didaktik80Mdos2"));
  host::SessionOptions o;
  o.firmware = firmware().provider(zx().firmware());
  const auto report = host::verify_determinism(zx(), sync, 200, 1, o);
  INFO(report.check << " at frame " << report.frame << ": " << report.detail);
  CHECK(report.passed);
}

// The Didaktik's snapshot button: its NMI, met by the Spectrum ROM's &0066 fetch read as RST 0, traps into MDOS
// (&0000, with &0067 on the stack: its trap table's snapshot entry), which saves the 48K to drive 1 as SNAPSHOT00
// (type S) and carries on. The file appears in the disk's MDOS catalogue, and BASIC is still there. Ultrasoft's
// disks are mastered full (their FATs mark every cluster past the files used, &FFF or &DDD), where MDOS gives up
// quietly, so the test frees the FAT's clusters up to the disk's 1600 first: 12-bit entries, three bytes a pair.
TEST_CASE("Didaktik 80: the snapshot button saves the machine to disk (TOSEC, local)", "[zx][mgt][d80][local]") {
  const auto disk = kLocal / "zx/d80/Tetris 2 (1991)(Ultrasoft).d80";
  if (!have("zx.d80") || !std::filesystem::exists(disk)) {
    SKIP("the Didaktik 80 ROM or the D80 disk is not in tests/data/local");
  }
  auto s = boot("Didaktik80");
  run(*s, 250);
  REQUIRE(screen_text(*s).find("1982") != std::string::npos);
  auto image = file(disk);
  REQUIRE(image.size() == 819200);
  std::fill(image.begin() + 0x200 + 0x3C / 2 * 3, image.begin() + 0x200 + 1600 / 2 * 3, std::uint8_t{0});
  s->insert_media(1, std::move(image), disk.filename().string());
  press(*s, {"Snapshot Button"});
  run(*s, 1500);
  const auto report = s->core().service<emu::DiskInfo>()->disk_report(0);
  REQUIRE(report.has_value());
  CHECK(report->filesystem == "MDOS");
  bool saved = false;
  std::string names;
  for (const auto& f : report->files) {
    names += f.name + " " + std::to_string(f.size) + " " + f.detail + "\n";
    saved = saved || (f.name == "SNAPSHOT00" && f.detail.rfind("Snapshot", 0) == 0 && f.size >= 49152);
  }
  INFO(names);
  CHECK(saved);
  CHECK(screen_text(*s).find("1982") != std::string::npos);
}

// A D80 image read and written back is the same image (devices::flux_from_d80, d80_from_flux).
TEST_CASE("Didaktik 80: D80 images read and write back (TOSEC, local)", "[zx][d80][local]") {
  const auto disk = kLocal / "zx/d80/Tetris 2 (1991)(Ultrasoft).d80";
  if (!std::filesystem::exists(disk)) {
    SKIP("the D80 disk is not in tests/data/local");
  }
  const auto image = file(disk);
  REQUIRE(devices::is_d80_image(image));
  const auto flux = devices::flux_from_d80(image);
  CHECK(flux.cylinders() == 80);
  CHECK(flux.sides() == 2);
  CHECK(devices::d80_from_flux(flux) == image);
  // its MDOS catalogue (disk-info and the disk panel)
  const auto report = devices::analyse_disk(flux);
  CHECK(report.filesystem == "MDOS");
  REQUIRE(report.files.size() == 6);
  CHECK(report.files[0].name == "tetris");
  CHECK(report.files[0].kind == "BASIC");
  CHECK(report.files[3].name == "tet_code");
  CHECK(report.files[3].kind == "CODE");
  CHECK(report.files[3].address == 0x6B00);
  CHECK(report.files[3].length == 14983);
  CHECK(report.files[5].name == "Zadaj RUN!");
  CHECK(report.files[5].kind.empty());
}

TEST_CASE("DISCiPLE: the inhibit button keeps the interface out only while control bit 4 is set", "[zxspectrum][disciple]") {
  cores::zx::MgtInterface d(cores::zx::MgtInterface::Kind::Disciple, [] { return std::int64_t{0}; }, 3'500'000,
                     std::vector<std::uint8_t>(0x4000, 0xFF));
  bool changed = false;
  // after a reset the first &0001 doesn't page; &0008 does
  CHECK(!d.on_fetch(0x0001));
  // held, but bit 4 clear: no effect (the PAL equations; MAME's "Inhibit Button")
  d.set_inhibit_button(true);
  CHECK(d.joystick_port(0x00) == 0x40);
  d.write_port(0x1F, 0x10, changed);  // control latch: b4 set
  CHECK(d.joystick_port(0x00) == 0x00);  // inhibited: the port is left alone
  CHECK(!d.on_fetch(0x0008));
  CHECK(!d.paged());
  d.set_inhibit_button(false);
  CHECK(d.on_fetch(0x0008));
  CHECK(d.paged());
}

TEST_CASE("DISCiPLE: the inhibit button is a control only when a DISCiPLE is fitted (local)", "[zxspectrum][disciple]") {
  static host::FirmwareManager fw(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/firmware",
                                  std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  const auto* f = cores::find_core("zxspectrum");
  REQUIRE(f != nullptr);
  auto has_inhibit = [&](const std::string& iface) {
    emu::SettingsValues sync(f->sync_schema());
    sync.set("machine", std::string("ZXSpectrum48"));
    sync.set("disk_interface", iface);
    host::SessionOptions o;
    o.firmware = fw.provider(f->firmware());
    host::Session s(*f, sync, emu::SettingsValues(f->settings_schema()), o);
    const auto buttons = s.controller().buttons();
    return std::ranges::any_of(buttons, [](const auto& b) { return b.name == "Inhibit Button"; });
  };
  CHECK(!has_inhibit("None"));
  try {
    const bool disciple = has_inhibit("Disciple");
    const bool plus_d = has_inhibit("PlusD");
    CHECK(disciple);
    CHECK(!plus_d);
  } catch (const std::exception& e) {
    SKIP("the DISCiPLE and +D ROMs are local: " << e.what());
  }
}

namespace {

std::size_t slot_of(host::Session& s, const std::string& id) {
  const auto* bay = s.core().service<emu::MediaBay>();
  for (std::size_t i = 0; i < bay->slots().size(); ++i) {
    if (bay->slots()[i].id == id) {
      return i;
    }
  }
  FAIL("no slot " << id);
  return 0;
}

// A 48K with a +D about to take an interrupt, as Spectaculator's recordings start: PC at &0038, and the +D out.
cores::zx::Snapshot at_the_interrupt() {
  cores::zx::Snapshot snap;
  snap.pc = 0x0038;
  snap.sp = 0x7F00;
  snap.border = 2;
  for (const std::size_t bank : {5, 2, 0}) {
    snap.banks[bank] = std::vector<std::uint8_t>(0x4000, 0);
  }
  snap.plus_d = cores::zx::Snapshot::PlusD{};
  return snap;
}

std::vector<std::uint8_t> recording_by(const std::string& creator, int major, const cores::zx::Snapshot& snap) {
  cores::zx::Rzx rzx;
  rzx.creator = creator;
  rzx.creator_major = static_cast<decltype(rzx.creator_major)>(major);
  cores::zx::RzxSegment segment;
  segment.snapshot_ext = "szx";
  segment.snapshot = cores::zx::write_szx(snap);
  segment.frames = {{17000, 0, 0}, {17000, 0, 0}, {17000, 0, 0}};
  rzx.segments = {segment};
  return cores::zx::write_rzx(rzx);
}

} // namespace

TEST_CASE("Plus D: the SZX PLSD block", "[zx][mgt][plusd][snapshot]") {
  auto snap = at_the_interrupt();
  snap.plus_d->paged = true;
  snap.plus_d->control = 0x82;
  snap.plus_d->track = 7;
  snap.plus_d->sector = 9;
  snap.plus_d->data = 0x5A;
  snap.plus_d->ram[0x1234] = 0xA5;
  auto szx = cores::zx::write_szx(snap);
  const auto back = cores::zx::read_szx(szx);
  REQUIRE(back.plus_d);
  CHECK(back.plus_d->paged);
  CHECK(back.plus_d->control == 0x82);
  CHECK(back.plus_d->track == 7);
  CHECK(back.plus_d->sector == 9);
  CHECK(back.plus_d->data == 0x5A);
  CHECK(back.plus_d->ram[0x1234] == 0xA5);

  // a block that says it holds more than it does
  const std::string id = "PLSD";
  const auto at = std::search(szx.begin(), szx.end(), id.begin(), id.end());
  REQUIRE(at != szx.end());
  *(at + 8 + 7) = 0xFF;
  CHECK_THROWS_AS(cores::zx::read_szx(szx), cores::zx::SnapshotError);

  snap.plus_d.reset();
  CHECK_FALSE(cores::zx::read_szx(cores::zx::write_szx(snap)).plus_d);
}

TEST_CASE("Plus D: a recording carries G+DOS into another machine (local)", "[zx][mgt][plusd][rzx][local]") {
  const auto disk = kLocal / "mgt/plusd_disc_manager.mgt";
  if (!have("zx.plusd") || !std::filesystem::exists(disk)) {
    SKIP("the +D ROM or the Disc Manager disk is not in tests/data/local");
  }
  auto s = boot("PlusD");
  run(*s, 150);
  s->insert_media(1, file(disk), "plusd_disc_manager.mgt");
  press(*s, {"Key R"});
  press(*s, {"Key Return"});
  run(*s, 1200);
  CHECK(s->core().service<emu::SnapshotExport>()->snapshot_extension() == "szx");
  auto* recording = s->core().service<emu::InputRecording>();
  REQUIRE(recording != nullptr);
  REQUIRE(recording->start_recording());
  run(*s, 200);
  const auto frames = recording->recorded_frames();
  const auto done = recording->finish_recording();
  REQUIRE(done.error.empty());

  auto t = boot("PlusD");
  run(*t, 5);
  t->insert_media(slot_of(*t, "rzx"), done.file, "dos.rzx");
  run(*t, static_cast<int>(frames));
  const auto playback = t->core().service<emu::InputRecording>()->playback();
  CHECK(playback.frame == frames);
  CHECK_FALSE(playback.out_of_step);
  CHECK(t->digest().video == s->digest().video);
  auto* was = s->core().service<emu::MemoryDomains>()->find("+D RAM");
  auto* now = t->core().service<emu::MemoryDomains>()->find("+D RAM");
  int differs = 0;
  for (std::uint64_t a = 0; a < was->size(); ++a) {
    differs += was->peek(a) != now->peek(a) ? 1 : 0;
  }
  CHECK(differs == 0);
}

// Two instructions into the interrupt the +D pages in. Spectaculator's did not, and its recordings count on that.
TEST_CASE("Plus D: Spectaculator's recordings play without its paging at &003A (local)",
          "[zx][mgt][plusd][rzx][local]") {
  if (!have("zx.plusd")) {
    SKIP("the +D ROM is not in tests/data/local");
  }
  const auto trace = [](const char* interface, const char* creator) {
    auto s = boot(interface);
    run(*s, 5);
    s->insert_media(slot_of(*s, "rzx"), recording_by(creator, 90, at_the_interrupt()), "test.rzx");
    std::vector<std::uint64_t> pcs;
    s->core().service<emu::ExecHooks>()->set_exec_hook([&](std::uint64_t pc) {
      if (pcs.size() < 40) {
        pcs.push_back(pc);
      }
    });
    run(*s, 1);
    s->core().service<emu::ExecHooks>()->set_exec_hook({});
    return pcs;
  };
  const auto bare = trace("None", "Spectaculator");
  REQUIRE(bare.size() == 40);
  CHECK(bare.front() == 0x0038);
  CHECK(trace("PlusD", "Spectaculator") == bare);
  CHECK(trace("PlusD", "Fuse") != bare);
}
