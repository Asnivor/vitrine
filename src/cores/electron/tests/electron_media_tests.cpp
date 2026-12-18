// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Electron's media and expansions: tapes (and loader acceleration), Plus 1 cartridges, joysticks and printer,
// Plus 3 discs under ADFS and DFS; and the ULA's sound and its contention. The ROMs and the commercial media are
// local only (tests/data/local); without them these skip. The ADFS disc is built here.

#include "cores/electron/tests/electron_test_support.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstring>

using namespace vitrine;
using namespace vitrine::electron_test;

namespace {

// Types a line: letters, digits and the symbols below; RETURN at the end.
void type_line(host::Session& s, const std::string& text, std::initializer_list<const char*> held = {}) {
  auto press = [&](std::initializer_list<std::string> keys) {
    auto in = s.make_input();
    for (const char* h : held) in.set_pressed(*s.controller().find_button(h), true);
    for (const auto& k : keys) {
      const auto b = s.controller().find_button(k);
      REQUIRE(b.has_value());
      in.set_pressed(*b, true);
    }
    for (int i = 0; i < 3; ++i) s.run_frame(in);
    auto up = s.make_input();
    for (const char* h : held) up.set_pressed(*s.controller().find_button(h), true);
    for (int i = 0; i < 3; ++i) s.run_frame(up);
  };
  for (const char c : text) {
    switch (c) {
    case ' ': press({"Key SPACE"}); break;
    case '"': press({"Key SHIFT", "Key 2"}); break;
    case '*': press({"Key SHIFT", "Key Colon"}); break;
    case ':': press({"Key Colon"}); break;
    case ';': press({"Key SemiColon"}); break;
    case ',': press({"Key Comma"}); break;
    case '.': press({"Key Period"}); break;
    case '(': press({"Key SHIFT", "Key 8"}); break;
    case ')': press({"Key SHIFT", "Key 9"}); break;
    case '&': press({"Key SHIFT", "Key 6"}); break;
    case '?': press({"Key SHIFT", "Key Slash"}); break;
    case '=': press({"Key SHIFT", "Key Minus"}); break;
    case '-': press({"Key Minus"}); break;
    default: press({std::string("Key ") + static_cast<char>(std::toupper(static_cast<unsigned char>(c)))}); break;
    }
  }
  press({"Key RETURN"});
}

// SHIFT+BREAK: the filing system boots its disc.
void shift_break(host::Session& s) {
  auto in = s.make_input();
  in.set_pressed(*s.controller().find_button("Key SHIFT"), true);
  in.set_pressed(*s.controller().find_button("Key BREAK"), true);
  for (int i = 0; i < 5; ++i) s.run_frame(in);
  in.set_pressed(*s.controller().find_button("Key BREAK"), false);
  for (int i = 0; i < 40; ++i) s.run_frame(in);
}

std::filesystem::path tape(const char* name) { return media_dir() / "uef" / name; }

// An ADFS disc (the old map, an M disc: 80 tracks of 16 sectors on one side) with its files in $, as ADFS lays one
// out: the free space map in sectors 0 and 1, the root directory in 2-6, the files after it.
std::vector<std::uint8_t> adfs_disc(const std::vector<std::pair<std::string, std::vector<std::uint8_t>>>& files,
                                    std::uint8_t boot_option) {
  constexpr int kSectors = 1280;
  std::vector<std::uint8_t> img(kSectors * 256, 0);
  const auto put3 = [](std::uint8_t* p, std::uint32_t v) {
    p[0] = static_cast<std::uint8_t>(v);
    p[1] = static_cast<std::uint8_t>(v >> 8);
    p[2] = static_cast<std::uint8_t>(v >> 16);
  };
  const auto put4 = [](std::uint8_t* p, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) p[i] = static_cast<std::uint8_t>(v >> (8 * i));
  };
  // the map's checksum: the bytes from 254 down to 0 added with their carries
  const auto checksum = [](const std::uint8_t* sector) {
    int total = 255;
    for (int i = 254; i >= 0; --i) {
      if (total > 255) total = (total + 1) & 0xFF;
      total += sector[i];
    }
    return static_cast<std::uint8_t>(total & 0xFF);
  };
  std::uint8_t* dir = img.data() + 2 * 256;
  std::memcpy(dir + 1, "Hugo", 4);
  int next = 7, entry = 5;
  for (const auto& [name, data] : files) {
    std::uint8_t* e = dir + entry;
    for (int i = 0; i < 10; ++i) e[i] = i < static_cast<int>(name.size()) ? static_cast<std::uint8_t>(name[static_cast<std::size_t>(i)]) : 0x0D;
    e[0] |= 0x80;  // R
    e[1] |= 0x80;  // W
    put4(e + 10, 0xFFFF0E00);
    put4(e + 14, 0xFFFF802B);
    put4(e + 18, static_cast<std::uint32_t>(data.size()));
    put3(e + 22, static_cast<std::uint32_t>(next));
    std::copy(data.begin(), data.end(), img.begin() + next * 256);
    next += static_cast<int>((data.size() + 255) / 256);
    entry += 26;
  }
  dir[0x4CC] = '$';
  for (int i = 1; i < 10; ++i) dir[0x4CC + i] = 0x0D;
  put3(dir + 0x4D6, 2);
  const char* title = "VITRINE";
  for (int i = 0; i < 19; ++i) dir[0x4D9 + i] = i < 7 ? static_cast<std::uint8_t>(title[i]) : 0x0D;
  std::memcpy(dir + 0x4FB, "Hugo", 4);
  put3(img.data() + 0, static_cast<std::uint32_t>(next));                 // free space: one run after the files
  put3(img.data() + 256, static_cast<std::uint32_t>(kSectors - next));
  put3(img.data() + 0xFC, kSectors);
  img[256 + 0xFD] = boot_option;
  img[256 + 0xFE] = 3;
  img[0xFF] = checksum(img.data());
  img[256 + 0xFF] = checksum(img.data() + 256);
  return img;
}

} // namespace

TEST_CASE("Electron: a tape loads, and loads the same accelerated, sooner (local)", "[electron]") {
  const auto file = tape("parkys_peril.uef");
  if (!have_roms() || !std::filesystem::exists(file)) {
    SKIP("The Electron ROMs or the test tape are not in tests/data/local");
  }
  struct Load {
    int frames = -1;
    std::vector<std::uint8_t> ram;
    std::string screen;
  };
  auto load = [&](bool accelerate) {
    auto s = boot(false, "None", accelerate);
    run(*s, 100);
    s->insert_media(slot_of(*s, "tape"), read_file(file), file.filename().string());
    type_line(*s, "LOAD \"\"");
    auto* deck = s->core().service<emu::TapeDeckStatus>();
    Load r;
    bool was_playing = false;
    for (int f = 0; f < 3000; ++f) {
      run(*s, 1);
      if (was_playing && !deck->playing()) r.frames = f;
      was_playing = deck->playing();
    }
    auto* bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
    for (std::uint32_t a = 0x0E00; a < 0x1900; ++a) r.ram.push_back(bus->peek(a));
    r.screen = screen(*s);
    return r;
  };
  const auto fast = load(true);
  const auto slow = load(false);
  INFO("accelerated " << fast.frames << " frames, real time " << slow.frames);
  INFO(slow.screen);
  REQUIRE(slow.frames > 0);
  REQUIRE(fast.frames > 0);
  CHECK(fast.frames * 2 < slow.frames);
  CHECK(slow.screen.find("PARKY") != std::string::npos);
  CHECK(fast.ram == slow.ram);
  CHECK(fast.ram[0] == 0x0D);  // a BASIC program at PAGE (&0E00)
}

TEST_CASE("Acorn Electron: a BASIC SAVE to a blank tape loads back on a fresh machine (local)",
          "[electron][tape][local]") {
  if (!have_roms()) {
    SKIP("The Electron ROMs are not in tests/data/local");
  }

  const auto make_session = []() {
    const auto* f = cores::find_core("electron");
    REQUIRE(f != nullptr);
    emu::SettingsValues sync(f->sync_schema());
    sync.set("plus1", false);
    sync.set("plus3", "None");
    sync.set("accelerate_loaders", true);
    sync.set("auto_tape", false);
    return std::make_unique<host::Session>(*f, sync, emu::SettingsValues(f->settings_schema()), options());
  };

  auto source = make_session();
  run(*source, 100);
  type_line(*source, "10 PRINT 42");
  run(*source, 20);
  type_line(*source, "*TAPE");
  run(*source, 20);

  auto* deck = source->core().service<emu::TapeDeckStatus>();
  auto* bay = source->core().service<emu::MediaBay>();
  REQUIRE(deck != nullptr);
  REQUIRE(bay != nullptr);
  const auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  source->insert_media(slot_of(*source, "tape"), blank->image, "blank.csw");

  auto press_control = [&](host::Session& s, const char* name) {
    auto in = s.make_input();
    const auto button = s.controller().find_button(name);
    REQUIRE(button.has_value());
    in.set_pressed(*button, true);
    for (int i = 0; i < 6; ++i)
      s.run_frame(in);
    run(s, 4);
  };

  press_control(*source, "Record Tape");
  REQUIRE(deck->tape_recording());
  type_line(*source, "SAVE\"T\"");
  run(*source, 30);
  press_control(*source, "Key RETURN"); // ("RECORD then RETURN")
  for (int frames = 0; frames < 15'000; ++frames) {
    run(*source, 1);
  }
  press_control(*source, "Stop Tape");
  CHECK_FALSE(deck->tape_recording());

  const auto recorded = bay->written(slot_of(*source, "tape"), 0);
  INFO(screen(*source));
  REQUIRE(recorded.has_value());

  auto fresh = make_session();
  run(*fresh, 100);
  type_line(*fresh, "*TAPE");
  run(*fresh, 20);
  fresh->insert_media(slot_of(*fresh, "tape"), recorded->image, "saved.csw");
  type_line(*fresh, "LOAD\"T\"");
  press_control(*fresh, "Play Tape");
  for (int frames = 0; frames < 15'000; ++frames) {
    run(*fresh, 1);
  }
  press_control(*fresh, "Stop Tape");
  type_line(*fresh, "RUN");
  run(*fresh, 50);
  const auto text = screen(*fresh);
  INFO(text);
  CHECK(text.find("42") != std::string::npos);
}

TEST_CASE("Electron: Chuckie Egg loads from tape and runs (local)", "[electron]") {
  const auto file = tape("chuckie_egg.uef");
  if (!have_roms() || !std::filesystem::exists(file)) {
    SKIP("The Electron ROMs or Chuckie Egg are not in tests/data/local");
  }
  auto s = boot(false, "None");
  run(*s, 100);
  s->insert_media(slot_of(*s, "tape"), read_file(file), file.filename().string());
  type_line(*s, "CHAIN \"\"");
  run(*s, 1500);
  // its title screen, in mode 2 or 5: the loader has run, then the game's code
  const auto mode = reg(*s, "MODE");
  INFO("mode " << mode);
  INFO(screen(*s));
  CHECK((mode == 1 || mode == 2 || mode == 5));
  CHECK_FALSE(s->core().service<emu::TapeDeckStatus>()->playing());
}

TEST_CASE("Electron: a Plus 1 cartridge starts itself; a two-ROM one is put together (local)", "[electron]") {
  const auto dir = media_dir() / "cart";
  const auto hopper = dir / "Hopper (1984)(Acornsoft)[SCG23].rom";
  const auto lo = dir / "Starship Command (1983)(Acornsoft)[lorom][SCG22].rom";
  const auto up = dir / "Starship Command (1983)(Acornsoft)[uprom][SCG22].rom";
  if (!have_roms() || !std::filesystem::exists(hopper) || !std::filesystem::exists(lo) || !std::filesystem::exists(up)) {
    SKIP("The Electron ROMs or the cartridges are not in tests/data/local");
  }
  {
    auto s = boot(true, "None");
    s->insert_media(slot_of(*s, "cartridge"), read_file(hopper), hopper.filename().string());
    run(*s, 150);
    auto* info = s->core().service<emu::CartridgeInfo>();
    REQUIRE(info != nullptr);
    REQUIRE(info->cartridge_report().has_value());
    CHECK(info->cartridge_report()->rom == "16K");
    const auto text = screen(*s);
    INFO(text);
    CHECK(text.find("Hopper") != std::string::npos);
  }
  {
    // the lower ROM, then the upper into the same socket: one cartridge
    auto s = boot(true, "None");
    const auto slot = slot_of(*s, "cartridge_2");
    s->insert_media(slot, read_file(lo), lo.filename().string());
    s->insert_media(slot, read_file(up), up.filename().string());
    auto* bay = s->core().service<emu::MediaBay>();
    REQUIRE(bay->queue(slot).size() == 2);
    CHECK(bay->current(slot) == std::optional<std::size_t>(1));
    CHECK(bay->queue(slot)[1] == "Starship Command (1983)(Acornsoft)[SCG22].rom");
    REQUIRE(s->core().service<emu::CartridgeInfo>()->cartridge_report().has_value());
    CHECK(s->core().service<emu::CartridgeInfo>()->cartridge_report()->rom == "32K: two ROMs of 16K");
    run(*s, 200);
    // Starship Command takes over the machine (its own screen mode)
    CHECK(reg(*s, "PC") != 0);
  }
}

TEST_CASE("Electron: the Plus 3 under ADFS reads and boots a disc (local)", "[electron]") {
  if (!have_roms()) {
    SKIP("The Electron ROMs are not in tests/data/local/firmware/electron");
  }
  const std::string boot_text = "PRINT 6*7\r";
  auto disc = adfs_disc({{"!BOOT", std::vector<std::uint8_t>(boot_text.begin(), boot_text.end())}}, 3);
  auto s = boot(false, "ADFS");
  run(*s, 50);
  s->insert_media(slot_of(*s, "drive_0"), disc, "test.adm");
  type_line(*s, "*CAT");
  run(*s, 250);
  auto text = screen(*s);
  INFO(text);
  CHECK(text.find("VITRINE") != std::string::npos);
  CHECK(text.find("!BOOT") != std::string::npos);
  // SHIFT+BREAK: the boot option *EXECs !BOOT
  shift_break(*s);
  run(*s, 400);
  text = screen(*s);
  INFO(text);
  CHECK(text.find("42") != std::string::npos);
  auto* activity = s->core().service<emu::DriveActivity>();
  REQUIRE(activity != nullptr);
  CHECK(activity->drives()[0].disk);
}

TEST_CASE("Electron: the Plus 3 with the 1770 DFS reads and boots a DFS disc (local)", "[electron]") {
  const auto file = media_dir() / "ssd" / "camelot.ssd";
  if (!have_roms() || !std::filesystem::exists(file)) {
    SKIP("The Electron ROMs or the test disc are not in tests/data/local");
  }
  auto s = boot(false, "ADFSDFS");
  run(*s, 50);
  s->insert_media(slot_of(*s, "drive_0"), read_file(file), file.filename().string());
  type_line(*s, "*CAT");
  run(*s, 300);
  const auto text = screen(*s);
  INFO(text);
  CHECK(text.find("CAMELOT") != std::string::npos);
  CHECK(text.find("!BOOT") != std::string::npos);
}

TEST_CASE("Electron: the Plus 1's joysticks (ADVAL) and printer (local)", "[electron]") {
  if (!have_roms()) {
    SKIP("The Electron ROMs are not in tests/data/local/firmware/electron");
  }
  const auto* f = cores::find_core("electron");
  auto sync = sync_for(true, "None");
  sync.set("printer", true);
  host::Session s(*f, sync, emu::SettingsValues(f->settings_schema()), options());
  run(s, 100);
  // joystick 1 held left: ADVAL(1) reads high (as the BBC's pots run); its fire button in ADVAL(0)'s low bits
  type_line(s, "P.ADVAL(1) DIV 256;\" \";ADVAL(0) AND 3", {"P1 Left", "P1 Fire"});
  run(s, 20);
  auto text = screen(s);
  INFO(text);
  CHECK(text.find("255 1") != std::string::npos);
  // the printer: VDU 2 sends what is printed to it
  auto* printer = s.core().service<emu::Printer>();
  REQUIRE(printer != nullptr);
  std::string printed;
  type_line(s, "*FX5,1");
  // (a pause first: what is printed is collected frame by frame from here)
  type_line(s, "VDU 2:FOR I=1 TO 2000:NEXT:P.\"HELLO\":VDU 3");
  for (int i = 0; i < 300; ++i) {
    s.run_frame(s.make_input());
    for (const auto b : printer->printed()) printed.push_back(static_cast<char>(b));
  }
  INFO(printed);
  CHECK(printed.find("HELLO") != std::string::npos);
}

TEST_CASE("Electron: SOUND plays the ULA's square wave at its pitch (local)", "[electron]") {
  if (!have_roms()) {
    SKIP("The Electron ROMs are not in tests/data/local/firmware/electron");
  }
  auto s = boot(false, "None");
  run(*s, 100);
  type_line(*s, "SOUND 1,-15,53,100");  // middle C (pitch 53): 262 Hz
  std::vector<std::int16_t> left;
  for (int i = 0; i < 60; ++i) {
    s->run_frame(s->make_input());
    const auto a = s->core().audio().samples;
    for (std::size_t j = 0; j + 1 < a.size(); j += 2) left.push_back(a[j]);
  }
  // the last second: its rising zero crossings
  REQUIRE(left.size() > 48000);
  const std::size_t from = left.size() - 48000;
  int crossings = 0;
  for (std::size_t i = from + 1; i < left.size(); ++i) {
    if (left[i - 1] < 0 && left[i] >= 0) ++crossings;
  }
  INFO(crossings << " cycles a second");
  CHECK(std::abs(crossings - 262) < 6);
}

TEST_CASE("Electron: RAM is contended in modes 0-3, not in 4-6 (local)", "[electron]") {
  if (!have_roms()) {
    SKIP("The Electron ROMs are not in tests/data/local/firmware/electron");
  }
  // a loop in RAM with interrupts off (SEI: INC &70: JMP back), run a frame in MODE 0 and in MODE 4: every access is
  // to RAM, at 1 MHz; in MODE 0 the ULA holds it for 40 us of each of the 256 lines of the picture
  const auto instructions = [&](const char* mode) {
    auto s = boot(false, "None");
    run(*s, 100);
    type_line(*s, mode);
    run(*s, 20);
    auto* mem = s->core().service<emu::MemoryDomains>();
    auto* bus = mem->find("System Bus");
    const std::uint8_t code[] = {0x78, 0xE6, 0x70, 0x4C, 0x01, 0x20};
    for (std::size_t i = 0; i < sizeof code; ++i) bus->poke(0x2000 + i, code[i]);
    type_line(*s, "CALL &2000");
    run(*s, 2);
    REQUIRE(reg(*s, "PC") >= 0x2000);
    REQUIRE(reg(*s, "PC") < 0x2006);
    auto* hooks = s->core().service<emu::ExecHooks>();
    int count = 0;
    hooks->set_exec_hook([&](std::uint64_t) { ++count; });
    run(*s, 10);
    hooks->set_exec_hook({});
    return count;
  };
  const int mode0 = instructions("MODE 0");
  const int mode4 = instructions("MODE 4");
  INFO("instructions in 10 frames: MODE 0 " << mode0 << ", MODE 4 " << mode4);
  // MODE 4: 8 us a loop (5 + 3 cycles at 1 MHz), 2 instructions: 50,000 in 10 frames; MODE 0 about half that
  CHECK(mode4 > 45000);
  CHECK(mode4 < 52000);
  CHECK(mode0 * 10 > mode4 * 4);
  CHECK(mode0 * 10 < mode4 * 6);
}

TEST_CASE("Electron: First Byte's joystick interface at &FCC0 (local)", "[electron]") {
  if (!have_roms()) {
    SKIP("The Electron ROMs are not in tests/data/local/firmware/electron");
  }
  const auto* f = cores::find_core("electron");
  auto sync = sync_for(false, "None");
  sync.set("first_byte", true);
  host::Session s(*f, sync, emu::SettingsValues(f->settings_schema()), options());
  run(s, 100);
  // left and fire held: bits 2 and 4 low
  type_line(s, "P.?&FCC0", {"P1 Left", "P1 Fire"});
  run(s, 10);
  const auto text = screen(s);
  INFO(text);
  CHECK(text.find("235") != std::string::npos);
}
