// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Dragon loads real software: tapes (CAS) through the BASIC ROM with the motor relay, disks through
// DragonDOS, cartridges; and a state saved in the middle of a load replays exactly. The ROMs and software are
// local only (tests/data/local/firmware/dragon, tests/data/local/dragon); without them these skip.

#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"
#include "media/create/blank.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace vitrine;

std::filesystem::path local() { return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local"; }
std::filesystem::path firmware_dir() { return local() / "firmware" / "dragon"; }

std::vector<std::uint8_t> read_file(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::unique_ptr<host::Session> boot(const std::string& model, const std::string& dos, bool printer = false,
                                    bool accelerate = true, const char* drives = "2") {
  const auto* f = cores::find_core("dragon");
  static host::FirmwareManager fw(firmware_dir(), std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", model);
  sync.set("dos", dos);
  sync.set("printer", printer);
  sync.set("accelerate_loaders", accelerate);
  sync.set("disk_drives", drives);
  emu::SettingsValues settings(f->settings_schema());
  settings.set("signal", "Clean");  // (the CoCo's composite decode is slow in a debug build; not what these test)
  return std::make_unique<host::Session>(*f, sync, settings, o);
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) s.run_frame(idle);
}

// Types a line: letters, digits, space, ':' and '"' (with SHIFT), ENTER at the end.
void type_line(host::Session& s, const std::string& text) {
  auto press = [&](std::initializer_list<std::string> keys) {
    auto in = s.make_input();
    for (const auto& k : keys) {
      const auto b = s.controller().find_button(k);
      REQUIRE(b.has_value());
      in.set_pressed(*b, true);
    }
    for (int i = 0; i < 3; ++i) s.run_frame(in);
    run(s, 3);
  };
  for (const char c : text) {
    if (c == ' ') press({"Key SPACE"});
    else if (c == ':') press({"Key Colon"});
    else if (c == '"') press({"Key SHIFT", "Key 2"});
    else if (c == '.') press({"Key Period"});
    else if (c == ',') press({"Key Comma"});
    else if (c == '-') press({"Key Minus"});
    else if (c == '#') press({"Key SHIFT", "Key 3"});
    else if (c == '*') press({"Key SHIFT", "Key Colon"});
    else press({std::string("Key ") + c});
  }
  press({"Key ENTER"});
}

std::size_t slot_of(host::Session& s, const std::string& id) {
  auto* bay = s.core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  const auto slots = bay->slots();
  for (std::size_t i = 0; i < slots.size(); ++i) {
    if (slots[i].id == id) return i;
  }
  FAIL("no slot " << id);
  return 0;
}

// The text screen (32 x 16 at &0400) as ASCII (the VDG's &00-&3F inverse, &40-&7F normal).
std::string screen(host::Session& s) {
  auto* bus = s.core().service<emu::MemoryDomains>()->find("System Bus");
  std::string out;
  for (int r = 0; r < 16; ++r) {
    for (int x = 0; x < 32; ++x) {
      int c = bus->peek(0x0400 + static_cast<std::uint64_t>(r * 32 + x)) & 0x3F;
      out.push_back(static_cast<char>(c < 0x20 ? c + 0x40 : c));
    }
    out.push_back('\n');
  }
  return out;
}

// The VDG's mode as PIA1 port B drives it: bit 7 A/G (1: graphics), 4-6 GM, 3 CSS.
std::uint8_t vdg_mode(host::Session& s) {
  auto* bus = s.core().service<emu::MemoryDomains>()->find("System Bus");
  return bus->peek(0xFF22);
}

} // namespace

TEST_CASE("Dragon: Chuckie Egg loads from tape with CLOADM, the motor relay running the deck (local)", "[dragon]") {
  const auto tape = local() / "dragon" / "cas" / "Chuckie Egg (1983)(A&F Software).cas";
  if (!std::filesystem::exists(firmware_dir() / "d32.rom") || !std::filesystem::exists(tape)) {
    SKIP("The Dragon ROMs or Chuckie Egg are not in tests/data/local");
  }
  auto s = boot("Dragon32", "None");
  run(*s, 100);
  s->insert_media(slot_of(*s, "tape"), read_file(tape), tape.filename().string());
  auto* deck = s->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  CHECK_FALSE(deck->playing());  // the motor is off until the ROM turns it on
  type_line(*s, "CLOADM:EXEC");
  run(*s, 50);
  CHECK(deck->playing());
  run(*s, 4800);  // (88 s of tape)
  // the game's title screen is in a colour graphics mode
  CHECK((vdg_mode(*s) & 0x80) != 0);
}

TEST_CASE("Dragon: a state saved while a tape loads replays the load exactly (local)", "[dragon]") {
  const auto tape = local() / "dragon" / "cas" / "Chuckie Egg (1983)(A&F Software).cas";
  if (!std::filesystem::exists(firmware_dir() / "d32.rom") || !std::filesystem::exists(tape)) {
    SKIP("The Dragon ROMs or Chuckie Egg are not in tests/data/local");
  }
  auto s = boot("Dragon32", "None");
  run(*s, 100);
  s->insert_media(slot_of(*s, "tape"), read_file(tape), tape.filename().string());
  type_line(*s, "CLOADM:EXEC");
  run(*s, 600);
  const auto state = s->save_state();
  std::vector<std::uint64_t> first;
  for (int i = 0; i < 600; ++i) {
    run(*s, 1);
    first.push_back(s->digest().video ^ (s->digest().audio * 31));
  }
  const auto end_state = s->save_state();
  s->load_state(state);
  for (int i = 0; i < 600; ++i) {
    run(*s, 1);
    REQUIRE((s->digest().video ^ (s->digest().audio * 31)) == first[static_cast<std::size_t>(i)]);
  }
  CHECK(s->save_state() == end_state);  // the machine, the tape's place and all
}

TEST_CASE("Dragon: DragonDOS lists a VDK disk and runs a game from it (local)", "[dragon]") {
  const auto disk = local() / "dragon" / "disks" / "Dungeon Raid (1984)(Microdeal).vdk";
  if (!std::filesystem::exists(firmware_dir() / "ddos10.rom") || !std::filesystem::exists(disk)) {
    SKIP("The Dragon ROMs or Dungeon Raid are not in tests/data/local");
  }
  auto s = boot("Dragon32", "DragonDOS");
  run(*s, 250);
  s->insert_media(slot_of(*s, "drive_1"), read_file(disk), disk.filename().string());
  type_line(*s, "DIR");
  run(*s, 200);
  auto text = screen(*s);
  INFO(text);
  CHECK(text.find("DUNGEON .BIN") != std::string::npos);
  CHECK(text.find("FREE BYTES") != std::string::npos);
  type_line(*s, "RUN\"DUNGEON.BIN\"");
  run(*s, 600);
  text = screen(*s);
  INFO(text);
  CHECK(text.find("MICRODEAL CORNWALL") != std::string::npos);
  // the drive light and the disk panel follow the drive
  auto* info = s->core().service<emu::DiskInfo>();
  REQUIRE(info != nullptr);
  const auto report = info->disk_report(0);
  REQUIRE(report.has_value());
  CHECK(report->cylinders == 40);
}

TEST_CASE("Dragon: a cartridge goes in and starts itself (local)", "[dragon]") {
  const auto cart = local() / "dragon" / "disks" / "6809 Editor Assembler (1983)(Kerry, M.J.).dgn";
  if (!std::filesystem::exists(firmware_dir() / "d32.rom") || !std::filesystem::exists(cart)) {
    SKIP("The Dragon ROMs or the 6809 Editor Assembler cartridge are not in tests/data/local");
  }
  auto s = boot("Dragon32", "DragonDOS");
  run(*s, 10);
  s->insert_media(slot_of(*s, "cartridge"), read_file(cart), cart.filename().string());
  run(*s, 200);
  auto text = screen(*s);
  INFO(text);
  CHECK(text.find("6809 EDITOR - ASSEMBLER") != std::string::npos);
  auto* ci = s->core().service<emu::CartridgeInfo>();
  REQUIRE(ci != nullptr);
  REQUIRE(ci->cartridge_report().has_value());
  // out again: the disk cartridge is back
  s->eject_media(slot_of(*s, "cartridge"));
  run(*s, 250);
  text = screen(*s);
  INFO(text);
  CHECK(text.find("DRAGONDOS") != std::string::npos);
}

TEST_CASE("Dragon: the printer prints what PRINT #-2 sends, acknowledging each byte (local)", "[dragon]") {
  if (!std::filesystem::exists(firmware_dir() / "d32.rom")) {
    SKIP("The Dragon ROMs are not in tests/data/local/firmware/dragon");
  }
  auto s = boot("Dragon32", "None", true);
  std::string out;
  s->set_printer_sink([&](std::span<const std::uint8_t> bytes) { out.append(bytes.begin(), bytes.end()); });
  run(*s, 100);
  type_line(*s, "PRINT #-2,\"DRAGON\"");
  run(*s, 20);
  CHECK(out.find("DRAGON") != std::string::npos);
  const auto text = screen(*s);
  INFO(text);
  CHECK(text.find("OK", text.find("PRINT")) != std::string::npos);  // BASIC carried on: the printer answered
}

TEST_CASE("Dragon 64: a byte for the 6551 is printed (local)", "[dragon][printer]") {
  if (!std::filesystem::exists(firmware_dir() / "d64_1.rom") ||
      !std::filesystem::exists(firmware_dir() / "d64_2.rom")) {
    SKIP("The Dragon 64 ROMs are not in tests/data/local/firmware/dragon");
  }
  auto s = boot("Dragon64", "None", true);
  std::string out;
  s->set_printer_sink([&](std::span<const std::uint8_t> bytes) { out.append(bytes.begin(), bytes.end()); });
  run(*s, 150);
  type_line(*s, "POKE 65284,72"); // $FF04, the 6551's data
  run(*s, 60);
  CHECK(out == "H");
}

TEST_CASE("CoCo: BASIC prints with PRINT #-2 through the serial printer (local)", "[dragon][printer]") {
  if (!std::filesystem::exists(firmware_dir() / "bas12.rom") ||
      !std::filesystem::exists(firmware_dir() / "extbas11.rom")) {
    SKIP("The CoCo ROMs are not in tests/data/local/firmware/dragon");
  }
  auto s = boot("CoCo", "None", true);
  std::string out;
  s->set_printer_sink([&](std::span<const std::uint8_t> bytes) { out.append(bytes.begin(), bytes.end()); });
  run(*s, 150);
  type_line(*s, "PRINT#-2,\"HELLO\"");
  run(*s, 100);
  CHECK(out == "HELLO\r");
}

TEST_CASE("Dragon: the Tandy Color Computer 2 boots Disk Extended Color BASIC and RS-DOS reads a disk (local)",
          "[dragon]") {
  const auto disk = local() / "coco" / "dsk" / "Canyon Climber (1982)(Tandy)[26-3089].dsk";
  if (!std::filesystem::exists(firmware_dir() / "bas12.rom") || !std::filesystem::exists(firmware_dir() / "disk11.rom") ||
      !std::filesystem::exists(disk)) {
    SKIP("The CoCo ROMs or Canyon Climber are not in tests/data/local");
  }
  auto s = boot("CoCo", "RSDOS");
  run(*s, 150);
  auto text = screen(*s);
  INFO(text);
  CHECK(text.find("DISK EXTENDED COLOR BASIC 1.1") != std::string::npos);
  s->insert_media(slot_of(*s, "drive_1"), read_file(disk), disk.filename().string());
  type_line(*s, "DIR");  // (the CoCo's keyboard rows: its own wiring)
  run(*s, 200);
  text = screen(*s);
  INFO(text);
  CHECK(text.find("CANYON") != std::string::npos);
}

TEST_CASE("Dragon: a program is saved to the fourth drive and loaded from it (local)", "[dragon]") {
  struct Case {
    const char* model;
    const char* dos;
    const char* rom;
    const char* blank;
    const char* save;
    const char* load;
  };
  for (const auto& c : {Case{"CoCo", "RSDOS", "disk11.rom", "coco", "SAVE\"T:3\"", "LOAD\"T:3\""},
                        Case{"Dragon32", "DragonDOS", "ddos10.rom", "dragon", "SAVE\"T:4\"", "LOAD\"T:4\""}}) {
    INFO(c.dos);
    if (!std::filesystem::exists(firmware_dir() / c.rom) || !std::filesystem::exists(firmware_dir() / "bas12.rom") ||
        !std::filesystem::exists(firmware_dir() / "d32.rom")) {
      SKIP("The CoCo's or the Dragon's ROMs are not in tests/data/local/firmware/dragon");
    }
    const auto blanks = media::blanks();
    const auto blank = std::ranges::find(blanks, std::string_view(c.blank), &media::Blank::id);
    REQUIRE(blank != blanks.end());
    const auto image = media::make_blank(*blank, {});
    auto session = boot(c.model, c.dos, false, true, "4");
    run(*session, 150);
    session->insert_media(slot_of(*session, "drive_4"), image, std::string("blank.") + std::string(blank->extension));
    run(*session, 20);
    type_line(*session, "10 REM FOURTH");
    type_line(*session, c.save);
    run(*session, 300);
    type_line(*session, "NEW");
    type_line(*session, "CLS");
    run(*session, 20);
    CHECK(screen(*session).find("REM") == std::string::npos);
    type_line(*session, c.load);
    run(*session, 300);
    type_line(*session, "LIST");
    run(*session, 30);
    const auto text = screen(*session);
    INFO(text);
    CHECK(text.find("10 REM FOURTH") != std::string::npos);
    CHECK(text.find("ERROR") == std::string::npos);
  }
}

TEST_CASE("Dragon: a CoCo ROM pack starts itself (Downland) (local)", "[dragon]") {
  const auto cart = local() / "coco" / "rom" / "Downland v1.1 (1984)(Tandy)[26-3046].rom";
  if (!std::filesystem::exists(firmware_dir() / "bas12.rom") || !std::filesystem::exists(cart)) {
    SKIP("The CoCo ROMs or Downland are not in tests/data/local");
  }
  auto s = boot("CoCo", "None");
  run(*s, 5);
  s->insert_media(slot_of(*s, "cartridge"), read_file(cart), cart.filename().string());
  run(*s, 200);
  CHECK((vdg_mode(*s) & 0xF0) == 0xF0);  // PMODE 4: the artefact colours' mode
  // the NTSC timing
  CHECK(s->core().refresh_rate() == Rational{14'318'180, 238'944});
}

TEST_CASE("Dragon: CSAVE records onto a tape, and CLOAD reads it back (decision 20) (local)", "[dragon]") {
  if (!std::filesystem::exists(firmware_dir() / "d32.rom")) {
    SKIP("The Dragon ROMs are not in tests/data/local/firmware/dragon");
  }
  auto s = boot("Dragon32", "None");
  run(*s, 100);
  auto* deck = s->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  const auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  s->insert_media(slot_of(*s, "tape"), blank->image, "blank.csw");
  auto press = [&](const char* button) {
    auto in = s->make_input();
    in.set_pressed(*s->controller().find_button(button), true);
    s->run_frame(in);
    run(*s, 2);
  };
  type_line(*s, "10 PRINT 6*7");
  press("Record Tape");
  type_line(*s, "CSAVE\"T\"");
  run(*s, 600);
  CHECK(deck->tape_recording());
  press("Stop Tape");
  press("RTZ Tape");
  type_line(*s, "NEW");
  type_line(*s, "CLOAD");
  run(*s, 600);
  type_line(*s, "LIST");
  run(*s, 20);
  const auto text = screen(*s);
  INFO(text);
  CHECK(text.find("10 PRINT 6*7") != std::string::npos);
}

// Loader acceleration (BITIN and CBIN run outside the CPU): the same bytes, far sooner.
TEST_CASE("Dragon: loader acceleration loads a tape the same, sooner (local)", "[dragon]") {
  const auto tape = local() / "dragon" / "cas" / "Chuckie Egg (1983)(A&F Software).cas";
  if (!std::filesystem::exists(firmware_dir() / "d32.rom") || !std::filesystem::exists(tape)) {
    SKIP("The Dragon ROMs or Chuckie Egg are not in tests/data/local");
  }
  struct Load {
    int frames = -1;
    std::vector<std::uint8_t> ram;
  };
  auto load = [&](bool accelerate) {
    auto s = boot("Dragon32", "None", false, accelerate);
    run(*s, 100);
    s->insert_media(slot_of(*s, "tape"), read_file(tape), tape.filename().string());
    type_line(*s, "CLOADM");  // (no EXEC: memory compared once loaded)
    auto* deck = s->core().service<emu::TapeDeckStatus>();
    Load r;
    // the load is over when the motor stops for the last time (the ROM stops it between the header and the data)
    bool was_playing = false;
    for (int f = 0; f < 8000; ++f) {
      run(*s, 1);
      if (was_playing && !deck->playing()) {
        r.frames = f;
      }
      was_playing = deck->playing();
    }
    run(*s, 5);
    auto* bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
    for (std::uint16_t a = 0x0600; a < 0x7F00; ++a) {
      r.ram.push_back(bus->peek(a));
    }
    return r;
  };
  const auto fast = load(true);
  const auto slow = load(false);
  REQUIRE(fast.frames > 0);
  REQUIRE(slow.frames > 0);
  INFO("accelerated " << fast.frames << " frames, real time " << slow.frames);
  CHECK(fast.frames * 3 < slow.frames);
  std::size_t differ = 0;
  for (std::size_t i = 0; i < fast.ram.size(); ++i) {
    differ += fast.ram[i] != slow.ram[i] ? 1 : 0;
  }
  INFO(differ << " bytes of &0600-&7EFF differ");
  CHECK(differ == 0);
}

TEST_CASE("Dragon: the Dragon 64's 64K-mode BASIC loads tapes accelerated too (local)", "[dragon]") {
  const auto tape = local() / "dragon" / "cas" / "Chuckie Egg (1983)(A&F Software).cas";
  if (!std::filesystem::exists(firmware_dir() / "d64_2.rom") || !std::filesystem::exists(tape)) {
    SKIP("The Dragon 64 ROMs or Chuckie Egg are not in tests/data/local");
  }
  auto s = boot("Dragon64", "None");
  run(*s, 120);
  type_line(*s, "EXEC");  // to the 64K mode (its BASIC copied into RAM: BITIN at &BCAA)
  run(*s, 120);
  s->insert_media(slot_of(*s, "tape"), read_file(tape), tape.filename().string());
  type_line(*s, "CLOADM");
  auto* deck = s->core().service<emu::TapeDeckStatus>();
  bool was_playing = false;
  int last_stop = -1;
  for (int f = 0; f < 1500; ++f) {
    run(*s, 1);
    if (was_playing && !deck->playing()) {
      last_stop = f;
    }
    was_playing = deck->playing();
  }
  // loaded (the motor stopped for good) well inside the 4,600 frames the tape plays in real time; OK on the screen
  CHECK(last_stop > 0);
  CHECK_FALSE(deck->playing());
  auto* bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
  std::string text;
  for (std::uint16_t a = 0x0400; a < 0x0600; ++a) {
    const auto c = bus->peek(a) & 0x3F;
    text += static_cast<char>(c < 32 ? c + 64 : c);
  }
  INFO(text);
  CHECK(text.find("OK") != std::string::npos);
}

