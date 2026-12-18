// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The VIC-20 loads real software from each medium: a cartridge that starts itself, a BASIC program put in memory and
// RUN, a tape through the KERNAL (and the same bytes with loader acceleration as without it, sooner), a disk through
// a 1541; and the cartridge files' rules on built images. The software is local only (tests/data/local/vic20/media,
// from TOSEC); without it those skip.

#include "cores/registry.h"
#include "cores/vic20/cartridge.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

namespace {

using namespace vitrine;

std::filesystem::path local() { return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local"; }

bool have_roms() {
  const auto d = local() / "firmware" / "vic20";
  return std::filesystem::exists(d / "kernal.901486-07.bin") && std::filesystem::exists(d / "basic.901486-01.bin") &&
         std::filesystem::exists(d / "characters.901460-03.bin");
}

std::vector<std::uint8_t> read(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::unique_ptr<host::Session> boot(const std::string& memory = "None", const std::string& drive = "None",
                                    bool accelerate = true, bool autostart = true) {
  const auto* f = cores::find_core("vic20");
  static host::FirmwareManager fw(local() / "firmware", std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", std::string("VicPal"));
  sync.set("memory", memory);
  sync.set("drive", drive);
  sync.set("accelerate_loaders", accelerate);
  sync.set("autostart", autostart);
  emu::SettingsValues settings(f->settings_schema());
  settings.set("signal", std::string("Clean"));
  return std::make_unique<host::Session>(*f, sync, settings, o);
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  emu::RunFlags quiet;
  quiet.render_audio = false;
  quiet.render_video = false;
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle, quiet);
  }
}

std::string screen(host::Session& s) {
  auto* bus = s.core().service<emu::MemoryDomains>()->find("System Bus");
  const auto base = static_cast<std::uint64_t>(bus->peek(0x0288)) << 8;
  std::string out;
  for (int r = 0; r < 23; ++r) {
    for (int x = 0; x < 22; ++x) {
      int c = bus->peek(base + static_cast<std::uint64_t>(r * 22 + x)) & 0x7F;
      out.push_back(static_cast<char>(c < 0x20 ? c + 0x40 : c));
    }
    out.push_back('\n');
  }
  return out;
}

std::size_t slot(host::Session& s, const std::string& id) {
  const auto slots = s.core().service<emu::MediaBay>()->slots();
  for (std::size_t i = 0; i < slots.size(); ++i) {
    if (slots[i].id == id) {
      return i;
    }
  }
  FAIL("no slot " << id);
  return 0;
}

} // namespace

TEST_CASE("VIC-20: cartridge files: load addresses, raw images, mirrors and merged parts", "[vic20]") {
  using vitrine::cores::vic20::Cartridge;
  // a 4K image with its load address at $A000: mirrored at $B000
  std::vector<std::uint8_t> img(0x1002, 0);
  img[0] = 0x00;
  img[1] = 0xA0;
  img[2] = 0x11;
  img[0x1001] = 0x22;
  auto c = Cartridge::from_image(img, "x.prg");
  REQUIRE(c.block(5) != nullptr);
  CHECK(c.block(5)[0] == 0x11);
  CHECK(c.block(5)[0x1000] == 0x11);
  CHECK(c.block(5)[0x1FFF] == 0x22);
  CHECK(c.block(1) == nullptr);
  // a raw 8K image named for $6000
  std::vector<std::uint8_t> raw(0x2000, 0x33);
  auto r = Cartridge::from_image(raw, "Game [6000].bin");
  CHECK(r.has_block(3));
  CHECK_FALSE(r.has_block(5));
  // a raw one with no address in its name: $A000, VICE's default
  CHECK(Cartridge::from_image(raw, "game.bin").has_block(5));
  // two parts merge into a CRT that loads as one cartridge
  std::vector<std::uint8_t> a(0x2002, 0x44), b(0x2002, 0x55);
  a[0] = 0x00;
  a[1] = 0xA0;
  b[0] = 0x00;
  b[1] = 0x60;
  const emu::NamedFile parts[] = {{"g [A000].prg", a}, {"g [6000].prg", b}};
  const auto crt = Cartridge::merge_parts(parts);
  REQUIRE_FALSE(crt.empty());
  const auto m = Cartridge::from_image(crt, "g.crt");
  CHECK(m.block(5)[0] == 0x44);
  CHECK(m.block(3)[0] == 0x55);
  // not a cartridge
  CHECK_THROWS(Cartridge::from_image(std::vector<std::uint8_t>(100, 0), "x.bin"));
}

TEST_CASE("VIC-20: a cartridge at $A000 starts itself (local)", "[vic20]") {
  const auto file = local() / "vic20" / "media" / "gorf.crt";
  if (!have_roms() || !std::filesystem::exists(file)) {
    SKIP("The VIC-20 ROMs or the test cartridge are not in tests/data/local");
  }
  auto s = boot();
  s->core().service<emu::MediaBay>()->insert(slot(*s, "cartridge"), read(file), "gorf.crt");
  run(*s, 300);
  auto* dbg = s->core().service<emu::Debuggable>();
  std::uint64_t pc = 0;
  for (const auto& r : dbg->registers()) {
    if (r.name == "PC") pc = r.value;
  }
  const auto text = screen(*s);
  INFO(text);
  CHECK(text.find("CBM BASIC") == std::string::npos);  // no BASIC: the game took over at reset
  CHECK(((pc >= 0xA000 && pc < 0xC000) || pc < 0x2000));
}

TEST_CASE("VIC-20: a BASIC program put in memory and RUN (local)", "[vic20]") {
  const auto file = local() / "vic20" / "media" / "blitz.prg";
  if (!have_roms() || !std::filesystem::exists(file)) {
    SKIP("The VIC-20 ROMs or the test program are not in tests/data/local");
  }
  for (const char* memory : {"None", "8K"}) {
    INFO(memory);
    auto s = boot(memory);
    const auto prg = read(file);
    s->core().service<emu::MediaBay>()->insert(slot(*s, "tape"), prg, "blitz.prg");
    run(*s, 400);
    // the program's lines at BASIC's start (moved to $1201 with 8K), linked, and RUN
    auto* bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
    const auto txttab = bus->peek(0x2B) | bus->peek(0x2C) << 8;
    CHECK(txttab == (std::string(memory) == "None" ? 0x1001 : 0x1201));
    CHECK(bus->peek(static_cast<std::uint64_t>(txttab) + 2) == prg[4]);  // the first line's number
    const auto text = screen(*s);
    INFO(text);
    CHECK(text.find("BLITZ") != std::string::npos);  // its title page: it ran
  }
}

TEST_CASE("VIC-20: a tape loads through the KERNAL, the same with loader acceleration and sooner (local)",
          "[vic20]") {
  const auto file = local() / "vic20" / "media" / "abductor.tap";
  if (!have_roms() || !std::filesystem::exists(file)) {
    SKIP("The VIC-20 ROMs or the test tape are not in tests/data/local");
  }
  const auto tape = read(file);
  // until the KERNAL has the program in and stops the motor (the first file), and its frame
  const auto load = [&](bool accelerate, int& frames) {
    auto s = boot("None", "None", accelerate);
    s->core().service<emu::MediaBay>()->insert(slot(*s, "tape"), tape, "abductor.tap");
    auto* light = s->core().service<emu::DriveLight>();
    bool started = false;
    frames = 0;
    for (; frames < 12000; ++frames) {
      run(*s, 1);
      const bool on = light->light_on();
      started = started || on;
      if (started && !on && screen(*s).find("LOADING") != std::string::npos) {
        break;
      }
    }
    std::vector<std::uint8_t> ram;
    auto* bus = s->core().service<emu::MemoryDomains>()->find("System Bus");
    // BASIC's memory (the screen at $1E00 shows the cursor as it blinks, the jiffy clock moves on), and where the load ended
    for (std::uint64_t a = 0x1000; a < 0x1E00; ++a) {
      ram.push_back(bus->peek(a));
    }
    ram.push_back(bus->peek(0xAE));
    ram.push_back(bus->peek(0xAF));
    return ram;
  };
  int real_frames = 0, fast_frames = 0;
  const auto real = load(false, real_frames);
  const auto fast = load(true, fast_frames);
  INFO("real time " << real_frames << " frames, accelerated " << fast_frames);
  CHECK(real_frames < 12000);
  REQUIRE(real.size() == fast.size());
  std::size_t differ = 0, first = real.size();
  for (std::size_t i = 0; i < real.size(); ++i) {
    if (real[i] != fast[i]) {
      ++differ;
      first = std::min(first, i);
    }
  }
  INFO("bytes differing: " << differ << ", the first at $" << std::hex << (0x1000 + first));
  CHECK(differ == 0);
  CHECK(fast_frames < real_frames * 3 / 4);
}

TEST_CASE("VIC-20: a disk loads through a 1541 (local)", "[vic20]") {
  const auto file = local() / "vic20" / "media" / "alienhunter.d64";
  const auto c64 = local() / "firmware" / "c64";
  if (!have_roms() || !std::filesystem::exists(file) || !std::filesystem::exists(c64 / "1541-II.251968-03.bin")) {
    SKIP("The VIC-20 ROMs, a 1541 ROM or the test disk are not in tests/data/local");
  }
  auto s = boot("None", "1541II");
  run(*s, 150);
  s->core().service<emu::MediaBay>()->insert(slot(*s, "drive8"), read(file), "alienhunter.d64");
  std::string text;
  for (int i = 0; i < 60 && text.find("LOADING") == std::string::npos; ++i) {
    run(*s, 50);
    text = screen(*s);
  }
  INFO(text);
  CHECK(text.find("SEARCHING FOR *") != std::string::npos);
  CHECK(text.find("LOADING") != std::string::npos);
  run(*s, 1500);
  text = screen(*s);
  INFO(text);
  CHECK(text.find("?FILE NOT FOUND") == std::string::npos);
  CHECK(text.find("?DEVICE NOT PRESENT") == std::string::npos);
}

TEST_CASE("VIC-20: the light pen held to the picture latches where it points (local)", "[vic20]") {
  if (!have_roms()) {
    SKIP("The VIC-20 ROMs are not in tests/data/local/firmware/vic20");
  }
  const auto* f = cores::find_core("vic20");
  static host::FirmwareManager fw(local() / "firmware", std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", std::string("VicPal"));
  sync.set("port", std::string("LightPen"));
  sync.set("drive", std::string("None"));
  emu::SettingsValues settings(f->settings_schema());
  settings.set("signal", std::string("Clean"));
  host::Session s(*f, sync, settings, o);
  auto in = s.make_input();
  const auto x = s.controller().find_axis("Pen X"), y = s.controller().find_axis("Pen Y");
  const auto on = s.controller().find_button("Pen On Screen");
  REQUIRE((x && y && on));
  // the middle of the picture: frame pixel 16 + 120 (cycle 41), line 28 + 142
  in.set_axis(*x, 512);
  in.set_axis(*y, 512);
  in.set_pressed(*on, true);
  for (int i = 0; i < 10; ++i) {
    s.run_frame(in);
  }
  auto* vic = s.core().service<emu::MemoryDomains>()->find("VIC");
  REQUIRE(vic != nullptr);
  const int lp_x = vic->peek(6), lp_y = vic->peek(7);
  INFO("LPX " << lp_x << " LPY " << lp_y);
  CHECK(lp_y >= 84);
  CHECK(lp_y <= 86);
  CHECK(lp_x >= 82);
  CHECK(lp_x <= 88);
}

TEST_CASE("VIC-20: a program file loaded from a disk made for it (local)", "[vic20]") {
  const auto file = local() / "vic20" / "media" / "blitz.prg";
  const auto c64 = local() / "firmware" / "c64";
  if (!have_roms() || !std::filesystem::exists(file) || !std::filesystem::exists(c64 / "1541-II.251968-03.bin")) {
    SKIP("The VIC-20 ROMs, a 1541 ROM or the test program are not in tests/data/local");
  }
  const auto* f = cores::find_core("vic20");
  static host::FirmwareManager fw(local() / "firmware", std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", std::string("VicPal"));
  sync.set("drive", std::string("1541II"));
  sync.set("program_load", std::string("Disk"));
  emu::SettingsValues settings(f->settings_schema());
  settings.set("signal", std::string("Clean"));
  host::Session s(*f, sync, settings, o);
  s.core().service<emu::MediaBay>()->insert(slot(s, "tape"), read(file), "blitz.prg");
  std::string text;
  for (int i = 0; i < 40 && text.find("BLITZ") == std::string::npos; ++i) {
    run(s, 50);
    text = screen(s);
  }
  INFO(text);
  CHECK(text.find("BLITZ") != std::string::npos);  // loaded by LOAD"*",8 from the made disk, and RUN
}

TEST_CASE("VIC-20: the paddles turn the VIC's pot registers; their buttons are the joystick's left and right (local)",
          "[vic20]") {
  if (!have_roms()) {
    SKIP("The VIC-20 ROMs are not in tests/data/local/firmware/vic20");
  }
  const auto* f = cores::find_core("vic20");
  static host::FirmwareManager fw(local() / "firmware", std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("port", std::string("Paddles"));
  sync.set("drive", std::string("None"));
  emu::SettingsValues settings(f->settings_schema());
  settings.set("signal", std::string("Clean"));
  host::Session s(*f, sync, settings, o);
  auto in = s.make_input();
  const auto x = s.controller().find_axis("P1 Paddle X"), y = s.controller().find_axis("P1 Paddle Y");
  const auto fire = s.controller().find_button("P1 Paddle X Fire");
  REQUIRE((x && y && fire));
  in.set_axis(*x, 55);
  in.set_axis(*y, 200);
  in.set_pressed(*fire, true);
  for (int i = 0; i < 3; ++i) {
    s.run_frame(in);
  }
  auto* bus = s.core().service<emu::MemoryDomains>()->find("System Bus");
  CHECK(bus->peek(0x9008) == 255 - 55);  // (a knob turned right counts lower)
  CHECK(bus->peek(0x9009) == 255 - 200);
  // the X paddle's button is joystick left: VIA1 PA4, low
  CHECK((bus->peek(0x9111) & 0x10) == 0);
}

namespace {

void press_keys(host::Session& s, std::initializer_list<std::string> names) {
  auto in = s.make_input();
  for (const auto& n : names) {
    const auto b = s.controller().find_button(n);
    REQUIRE(b.has_value());
    in.set_pressed(*b, true);
  }
  for (int i = 0; i < 3; ++i) {
    s.run_frame(in);
  }
  run(s, 3);
}

void type_line(host::Session& s, const std::string& text) {
  for (const char c : text) {
    if (c == '"') {
      press_keys(s, {"Key Left Shift", "Key 2"});
    } else if (c == ' ') {
      press_keys(s, {"Key Space"});
    } else if (c == ',') {
      press_keys(s, {"Key Comma"});
    } else {
      press_keys(s, {std::string("Key ") + c});
    }
  }
  press_keys(s, {"Key Return"});
}

} // namespace

TEST_CASE("VIC-20: a BASIC SAVE to a blank tape LOADs back on a fresh machine (local)", "[vic20]") {
  if (!have_roms()) {
    SKIP("The VIC-20 ROMs are not in tests/data/local");
  }
  // (autostart off: putting a tape in at READY. would type LOAD and RUN over the test's own typing)
  auto source = boot("None", "None", true, false);
  run(*source, 200);
  auto* deck = source->core().service<emu::TapeDeckStatus>();
  auto* bay = source->core().service<emu::MediaBay>();
  REQUIRE(deck != nullptr);
  const auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  source->insert_media(deck->media_slot(), blank->image, "blank.tap");
  type_line(*source, "10 PRINT 42");
  press_keys(*source, {"Record Tape"});
  REQUIRE(deck->tape_recording());
  type_line(*source, "SAVE \"T\",1");
  run(*source, 1500);
  INFO(screen(*source));
  press_keys(*source, {"Stop Tape"});
  const auto written = bay->written(deck->media_slot(), bay->current(deck->media_slot()).value_or(0));
  REQUIRE(written.has_value());

  auto target = boot("None", "None", true, false);
  run(*target, 200);
  target->insert_media(deck->media_slot(), written->image, "saved.tap");
  type_line(*target, "LOAD \"T\",1");
  run(*target, 30);
  press_keys(*target, {"Play Tape"});
  int frames = 0;
  for (; frames < 3000; frames += 25) {
    run(*target, 25);
    const auto text = screen(*target);
    if (text.find("LOADING") != std::string::npos && text.rfind("READY.") > text.find("LOADING")) {
      break;
    }
  }
  INFO(screen(*target));
  REQUIRE(frames < 3000);
  type_line(*target, "RUN");
  run(*target, 20);
  INFO(screen(*target));
  CHECK(screen(*target).find("42") != std::string::npos);
}
