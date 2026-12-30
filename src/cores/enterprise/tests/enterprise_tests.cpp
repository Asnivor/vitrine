// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Enterprise core: EXOS boots on both models from the local firmware; a run is deterministic
// and a savestate carries on to the same frames; the controller has the machine's keyboard and its
// built-in joystick; the media slots take the formats the TOSEC set has.

#include "cores/enterprise/program_disk.h"
#include "cores/registry.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"
#include "host/shelf/start_game.h"
#include "host/state/codec.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
const std::filesystem::path kShipped = std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware";

std::unique_ptr<host::Session> boot(const std::string& model = "Ep128",
                                    std::initializer_list<std::pair<const char*, const char*>> settings = {}) {
  const auto* f = cores::find_core("enterprise");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw(kLocal / "firmware", kShipped);
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", model);
  for (const auto& [k, v] : settings) {
    sync.set_from_string(k, v);
  }
  return std::make_unique<host::Session>(*f, sync, emu::SettingsValues(f->settings_schema()), o);
}

bool have_firmware() {
  const auto* f = cores::find_core("enterprise");
  host::FirmwareManager fw(kLocal / "firmware", kShipped);
  for (const auto& r : f->firmware()) {
    if (r.id == "enterprise.exos20" || r.id == "enterprise.exos21") {
      if (!fw.resolve(r).found()) {
        return false;
      }
    }
  }
  return true;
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

emu::MemoryDomain* domain(host::Session& s, std::string_view name) {
  for (auto* d : s.core().service<emu::MemoryDomains>()->domains()) {
    if (d->name() == name) {
      return d;
    }
  }
  return nullptr;
}

// True if the 64 KB Nick is fetching from has a run of printable text: EXOS has written its screen
// or its tables there, so the machine is not stuck in reset.
bool exos_has_written(host::Session& s) {
  auto* v = domain(s, "Video RAM");
  REQUIRE(v != nullptr);
  int printable = 0;
  for (std::uint64_t i = 0; i < v->size(); ++i) {
    const auto b = v->peek(i);
    if (b >= 0x20 && b < 0x7F) {
      ++printable;
    }
  }
  return printable > 100;
}

const std::filesystem::path kTosec = kLocal / "enterprise/tosec/Enterprise 64 & 128 [TOSEC]";
const std::filesystem::path kIsdosZip = kLocal / "enterprise/mame-sl/ep64_flop/ep64_flop/isdos.zip";

std::string vram_text(host::Session& s) {
  auto* v = domain(s, "Video RAM");
  if (v == nullptr) {
    return {};
  }
  std::string all(static_cast<std::size_t>(v->size()), '\0');
  for (std::uint64_t i = 0; i < v->size(); ++i) {
    all[static_cast<std::size_t>(i)] = static_cast<char>(v->peek(i));
  }
  return all;
}

bool has_text(host::Session& s, std::string_view text) {
  return vram_text(s).find(text) != std::string::npos;
}

bool wait_for_text(host::Session& s, std::string_view text, int frames) {
  for (int i = 0; i < frames; ++i) {
    run(s, 1);
    if (has_text(s, text)) {
      return true;
    }
  }
  return false;
}

void tap(host::Session& s, const char* key, bool shift = false) {
  auto in = s.make_input();
  in.set_pressed(*s.controller().find_button(key), true);
  if (shift) {
    in.set_pressed(*s.controller().find_button("Key Left Shift"), true);
  }
  for (int i = 0; i < 4; ++i) {
    s.run_frame(in);
  }
  run(s, 8);
}

void type_line(host::Session& s, std::string_view text) {
  for (const char c : text) {
    if (c == ' ') {
      tap(s, "Key Space");
    } else if (c == '"') {
      tap(s, "Key 2", true); // (Shift+2; Shift+@ is the backtick)
    } else if (c == '(' || c == ')') {
      tap(s, c == '(' ? "Key 8" : "Key 9", true);
    } else if (c == '+') {
      tap(s, "Key Semicolon", true);
    } else if (c == ':') {
      tap(s, "Key Colon");
    } else if (c == '.') {
      tap(s, "Key Period");
    } else if (c >= 'A' && c <= 'Z') {
      tap(s, (std::string("Key ") + c).c_str(), true);
    } else {
      tap(s, (std::string("Key ") + c).c_str());
    }
  }
}

// From reset: the EXOS logo, a key into the Word Processor, F8 to EXOS's prompt, then the device name
// EXDOS starts the EXDOS command interpreter.
// Without a disk: from reset, the EXOS logo, a key into the Word Processor, F8 to EXOS's prompt, then
// the device name EXDOS starts EXDOS's command interpreter.
bool enter_exdos(host::Session& s) {
  run(s, 460);  // the RAM test and the logo
  tap(s, "Key Space");
  if (!wait_for_text(s, "WORD PROCESSOR", 400)) {
    return false;
  }
  tap(s, "Key F8");
  if (!wait_for_text(s, "Press ENTER", 300)) {
    return false;
  }
  type_line(s, "EXDOS");
  tap(s, "Key Return");
  return wait_for_text(s, "EXDOS version", 500);
}

// With a bootable disk, the key at the logo boots EXDOS off the disk; EXDOS runs EXDOS.INI: IS-DOS's
// date and time prompts (accept the defaults), then IS-DOS.
bool start_isdos(host::Session& s) {
  run(s, 460);
  tap(s, "Key Space");
  if (!wait_for_text(s, "Enter new date", 600)) {
    return false;
  }
  tap(s, "Key Return");
  if (!wait_for_text(s, "Enter new time", 400)) {
    return false;
  }
  tap(s, "Key Return");
  return wait_for_text(s, "IS-DOS version", 800) && wait_for_text(s, "A>", 300);
}

std::vector<std::uint8_t> isdos_image() {
  const auto bytes = read_file(kIsdosZip);
  if (bytes.empty()) {
    return {};
  }
  host::ZipReader zip(std::as_bytes(std::span(bytes)));
  auto entry = zip.read("isdos3_5.img");
  if (!entry) {
    return {};
  }
  std::vector<std::uint8_t> out(entry->size());
  if (!out.empty()) {
    std::memcpy(out.data(), entry->data(), out.size());
  }
  return out;
}

bool contains_bytes(const std::vector<std::uint8_t>& image, std::string_view needle) {
  const std::string_view data(reinterpret_cast<const char*>(image.data()), image.size());
  return data.find(needle) != std::string_view::npos;
}

} // namespace

TEST_CASE("Enterprise: EXOS boots on the 64 and the 128 (local)", "[enterprise][local]") {
  if (!have_firmware()) {
    SKIP("the Enterprise's EXOS ROMs are not in tests/data/local/firmware/enterprise");
  }
  for (const char* model : {"Ep64", "Ep128"}) {
    INFO(model);
    auto s = boot(model, {{"exdos", "false"}});
    run(*s, 120);
    CHECK(exos_has_written(*s));
    // EXOS's display list: 312 lines of 64 us (50.08 Hz); the picture is the 800 x 280 a TV shows
    CHECK(s->core().refresh_rate() == Rational{4'000'000, 79'872});
    CHECK(s->core().video().width == 800);
    CHECK(s->core().video().height == 280);
  }
}

TEST_CASE("Enterprise: a run is deterministic and a savestate carries on", "[enterprise]") {
  if (!have_firmware()) {
    SKIP("the Enterprise's EXOS ROMs are not in tests/data/local/firmware/enterprise");
  }
  auto a = boot("Ep128", {{"exdos", "false"}});
  run(*a, 60);
  const auto state = a->save_state();
  run(*a, 60);
  const auto expected = a->digest();

  auto b = boot("Ep128", {{"exdos", "false"}});
  b->load_state(state);
  run(*b, 60);
  CHECK(b->digest() == expected);

  // a state reloaded mid-run gives the same next frame (each frame draws its whole picture)
  auto c = boot("Ep128", {{"exdos", "false"}});
  run(*c, 60);
  const auto st = c->save_state();
  run(*c, 1);
  const auto next = c->digest();
  run(*c, 20);
  c->load_state(st);
  run(*c, 1);
  CHECK(c->digest() == next);
}

TEST_CASE("Enterprise: the controller has the keyboard, the joystick and the tape", "[enterprise]") {
  if (!have_firmware()) {
    SKIP("the Enterprise's EXOS ROMs are not in tests/data/local/firmware/enterprise");
  }
  auto s = boot("Ep128", {{"exdos", "false"}});
  const auto& c = s->controller();
  for (const char* name :
       {"Key A",    "Key Z",           "Key 0",    "Key 9",      "Key Return", "Key Space", "Key Tab",
        "Key Esc",  "Key Right Shift", "Key Stop", "Key Hold",   "Key Erase",  "Key F1",    "Key F8",
        "Key Ctrl", "Key Lock",        "Key Alt",  "Key Insert", "Key Delete", "P1 Up",     "P1 Down",
        "P1 Left",  "P1 Right",        "P1 Fire",  "P2 Fire",    "Play Tape",  "Reset",     "Power"}) {
    INFO(name);
    CHECK(c.find_button(name).has_value());
  }
  const auto* osk = s->core().service<emu::OnScreenKeyboard>();
  REQUIRE(osk != nullptr);
  // laid out as the machine's: the function strip, four typewriter rows and the space bar, every key a button
  const auto layout = osk->keyboard_layout();
  CHECK(layout.size() == 6);
  for (const auto& row : layout) {
    for (const auto& key : row.keys) {
      if (!key.control.empty()) {
        INFO(key.control);
        CHECK(c.find_button(key.control).has_value());
      }
    }
  }
  CHECK(osk->keyboard_style().shape == "enterprise");
}

TEST_CASE("Enterprise: IS-BASIC starts from its cartridge and reads the joysticks (local)", "[enterprise][local]") {
  if (!have_firmware() || !std::filesystem::exists(kLocal / "firmware/enterprise/ep64_basic_2.1.rom")) {
    SKIP("the Enterprise's ROMs are not in tests/data/local/firmware/enterprise");
  }
  // JOY's bits: 1 right, 2 left, 4 down, 8 up, 16 fire
  const auto joy = [](const char* plugged, char number, const char* control, const char* answer) {
    auto s = boot("Ep128", {{"joystick", plugged}});
    run(*s, 460);
    tap(*s, "Key Space");
    REQUIRE(wait_for_text(*s, "bytes unused", 400));
    run(*s, 60);
    tap(*s, "Key Return"); // (it drops the first keys)
    type_line(*s, "10 WAIT DELAY 1");
    tap(*s, "Key Return");
    type_line(*s, std::string("20 PRINT 7000+JOY(") + number + ")");
    tap(*s, "Key Return");
    run(*s, 20);
    type_line(*s, "RUN");
    tap(*s, "Key Return");
    auto in = s->make_input();
    in.set_pressed(*s->controller().find_button(control), true);
    for (int i = 0; i < 100; ++i) {
      s->run_frame(in);
    }
    INFO(control << ", " << plugged);
    CHECK(has_text(*s, answer));
  };
  joy("BuiltIn", '0', "P1 Left", "7002");
  joy("Control1", '1', "P1 Up", "7008");
  joy("Control1", '1', "P1 Fire", "7016");
  joy("BuiltIn", '2', "P2 Down", "7004");
}

TEST_CASE("Enterprise: the media slots take EXDOS disks, tapes and cartridges (local)", "[enterprise][local]") {
  if (!have_firmware()) {
    SKIP("the Enterprise's EXOS ROMs are not in tests/data/local/firmware/enterprise");
  }
  auto s = boot("Ep128", {{"exdos", "true"}});  // (EXDOS is off by default: docs/enterprise.md, open items)
  const auto* bay = s->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  bool disk_slot = false, tape_slot = false, cart_slot = false;
  for (const auto& slot : bay->slots()) {
    disk_slot |= slot.id == "disk";
    tape_slot |= slot.id == "tape";
    cart_slot |= slot.id == "cart";
  }
  CHECK(disk_slot);
  CHECK(tape_slot);
  CHECK(cart_slot);
  const auto* tape = s->core().service<emu::TapeDeckStatus>();
  REQUIRE(tape != nullptr);
  CHECK(tape->controls().record == "Record Tape");
  const auto blank = tape->blank_tape();
  REQUIRE(blank.has_value());
  CHECK(blank->extension == "csw");

  const auto img = kTosec / "Enterprise 64 & 128 - Games - [IMG] (TOSEC-v2011-10-15_CM)" /
                   "Games Compilation Disk - Basic (19xx)(EP-Forever-Forum).zip";
  if (std::filesystem::exists(img)) {
    // The TOSEC file is a zip; the test uses the raw 720K image only when one is unpacked beside it.
  }
  const auto raw = kLocal / "enterprise" / "test720.img";
  if (std::filesystem::exists(raw)) {
    s->insert_media(0, read_file(raw), "test.img");
    const auto* activity = s->core().service<emu::DriveActivity>();
    REQUIRE(activity != nullptr);
    CHECK(activity->drives().size() == 1);
    CHECK(activity->drives()[0].kind == "3.5inch");
  }
}

TEST_CASE("Enterprise: EXOS's start screen, a key for the word processor, and typing (local)", "[enterprise][local]") {
  if (!have_firmware()) {
    SKIP("the Enterprise's EXOS ROMs are not in tests/data/local/firmware/enterprise");
  }
  for (const char* model : {"Ep64", "Ep128"}) {
    INFO(model);
    auto s = boot(model, {{"basic", "false"}});
    run(*s, 450);  // the RAM test (a second a 16 KB page), then the logo
    const auto video_has = [&](std::string_view text) {
      auto* v = domain(*s, "Video RAM");
      std::string all;
      for (std::uint64_t i = 0; i < v->size(); ++i) {
        all += static_cast<char>(v->peek(i));
      }
      return all.find(text) != std::string::npos;
    };
    CHECK(video_has("Intelligent Software"));
    const auto press = [&](const char* key) {
      auto in = s->make_input();
      in.set_pressed(*s->controller().find_button(key), true);
      for (int i = 0; i < 4; ++i) {
        s->run_frame(in);
      }
      run(*s, 4);
    };
    press("Key Space");
    run(*s, 100);
    CHECK(video_has("WORD PROCESSOR"));
    for (const char* k : {"Key H", "Key E", "Key L", "Key L", "Key O"}) {
      press(k);
    }
    run(*s, 20);
    CHECK((video_has("hello") || video_has("HELLO")));
  }
}

TEST_CASE("Enterprise: EXDOS starts with and without a disk and lists an IS-DOS disk (local)", "[enterprise][local]") {
  if (!have_firmware()) {
    SKIP("the Enterprise's EXOS ROMs are not in tests/data/local/firmware/enterprise");
  }
  // With the card fitted and no disk, EXOS still starts and EXDOS's command interpreter comes up.
  {
    auto s = boot("Ep128", {{"exdos", "true"}, {"basic", "false"}});
    REQUIRE(enter_exdos(*s));
    CHECK(has_text(*s, "EXDOS version"));
  }
  // With an IS-DOS disk, EXDOS runs its EXDOS.INI (date and time prompts) and boots IS-DOS; its
  // command line lists the disk.
  if (!std::filesystem::exists(kIsdosZip)) {
    SKIP("the IS-DOS disk image is not in tests/data/local/enterprise");
  }
  auto s = boot("Ep128", {{"exdos", "true"}});
  const auto image = isdos_image();
  REQUIRE_FALSE(image.empty());
  s->insert_media(0, image, "isdos3_5.img");
  REQUIRE(start_isdos(*s));
  CHECK(has_text(*s, "A>"));
  type_line(*s, ":DIR");
  tap(*s, "Key Return");
  CHECK(wait_for_text(*s, "552K free", 800));
  run(*s, 30);
  CHECK(has_text(*s, "Directory of"));
  CHECK(has_text(*s, "IS-DOS"));
}

TEST_CASE("Enterprise: IS-DOS runs a program and a saved file survives a reset (local)", "[enterprise][local]") {
  if (!have_firmware()) {
    SKIP("the Enterprise's EXOS ROMs are not in tests/data/local/firmware/enterprise");
  }
  if (!std::filesystem::exists(kIsdosZip)) {
    SKIP("the IS-DOS disk image is not in tests/data/local/enterprise");
  }
  const auto original = isdos_image();
  REQUIRE_FALSE(original.empty());
  auto s = boot("Ep128", {{"exdos", "true"}});
  s->insert_media(0, original, "isdos3_5.img");
  REQUIRE(start_isdos(*s));

  // A program loads off the disk and runs.
  type_line(*s, "CHKDSK");
  tap(*s, "Key Return");
  CHECK(wait_for_text(*s, "available disk space", 900));
  run(*s, 60);
  CHECK(has_text(*s, "IS-Chkdsk version 1.0"));
  CHECK(has_text(*s, "713K total disk space"));

  // Saving: copy a file on the disk. The write reaches MediaBay::written as a 737280-byte image with
  // the new directory entry.
  type_line(*s, "COPY EXDOS.INI TEST.INI");
  tap(*s, "Key Return");
  std::vector<std::uint8_t> written;
  for (int i = 0; i < 1200; ++i) {
    run(*s, 1);
    const auto saved = s->written_media();
    if (!saved.empty() && contains_bytes(saved.front().image, "TEST    INI")) {
      CHECK(saved.front().extension == "img");
      CHECK(saved.front().image.size() == 737280);
      written = saved.front().image;
      break;
    }
  }
  REQUIRE_FALSE(written.empty());
  CHECK(written != original);
  run(*s, 150);  // let COPY finish and the prompt return

  // Reset: EXOS's warm start comes back to the IS-DOS prompt; the directory read off the disk has
  // the new file.
  auto in = s->make_input();
  in.set_pressed(*s->controller().find_button("Reset"), true);
  s->run_frame(in);
  run(*s, 201);
  REQUIRE(wait_for_text(*s, "IS-DOS", 300));
  type_line(*s, ":DIR");
  tap(*s, "Key Return");
  CHECK(wait_for_text(*s, "551K free", 800));  // one more file than the 12 in the image
  run(*s, 30);
  CHECK(has_text(*s, "TEST"));
}

TEST_CASE("Enterprise: a run with EXDOS and a disk is deterministic and its state carries on (local)", "[enterprise][local]") {
  if (!have_firmware()) {
    SKIP("the Enterprise's EXOS ROMs are not in tests/data/local/firmware/enterprise");
  }
  if (!std::filesystem::exists(kIsdosZip)) {
    SKIP("the IS-DOS disk image is not in tests/data/local/enterprise");
  }
  const auto image = isdos_image();
  REQUIRE_FALSE(image.empty());
  auto s = boot("Ep128", {{"exdos", "true"}});
  s->insert_media(0, image, "isdos3_5.img");
  run(*s, 120);
  const auto state = s->save_state();
  run(*s, 80);
  const auto expected = s->digest();
  s->load_state(state);
  run(*s, 80);
  CHECK(s->digest() == expected);
}

TEST_CASE("Enterprise: IS-BASIC and EXDOS save and reload a BASIC program (local)", "[enterprise][local]") {
  if (!have_firmware()) {
    SKIP("the Enterprise's EXOS ROMs are not in tests/data/local/firmware/enterprise");
  }
  if (!std::filesystem::exists(kIsdosZip)) {
    SKIP("the IS-DOS disk image is not in tests/data/local/enterprise");
  }
  const auto basic = kLocal / "firmware/enterprise/ep64_basic_2.1.rom";
  if (!std::filesystem::exists(basic)) {
    SKIP("the Enterprise BASIC cartridge ROM is not in tests/data/local/firmware/enterprise");
  }

  const auto original = isdos_image();
  REQUIRE_FALSE(original.empty());
  auto s = boot("Ep128", {{"exdos", "true"}, {"auto_tape", "false"}});
  s->insert_media(0, original, "isdos3_5.img");

  const auto* bay = s->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  std::optional<std::size_t> cartridge_slot;
  std::size_t slot_index = 0;
  for (const auto& slot : bay->slots()) {
    if (slot.id == "cart") {
      cartridge_slot = slot_index;
      break;
    }
    ++slot_index;
  }
  REQUIRE(cartridge_slot.has_value());
  CHECK(*cartridge_slot == 2); // disk 0, tape 1, cartridge 2 with EXDOS fitted
  s->insert_media(*cartridge_slot, read_file(basic), "ep64_basic_2.1.rom");

  run(*s, 600);
  // The disk boots IS-DOS, which asks for the date and the time (Return keeps each); its BASIC command starts the
  // cartridge.
  bool time_prompt = false;
  for (int attempt = 0; attempt < 5 && !time_prompt; ++attempt) {
    tap(*s, "Key Return");
    time_prompt = wait_for_text(*s, "Enter new time", 150);
  }
  REQUIRE(time_prompt);
  run(*s, 50);
  tap(*s, "Key Return");
  run(*s, 200);
  type_line(*s, "BASIC");
  tap(*s, "Key Return");
  run(*s, 300);
  tap(*s, "Key Return"); // (IS-BASIC drops the first keys after it starts)
  run(*s, 100);
  type_line(*s, "10 PRINT 42");
  tap(*s, "Key Return");
  run(*s, 150);
  type_line(*s, "SAVE \"T.BAS\"");
  tap(*s, "Key Return");

  std::vector<std::uint8_t> written;
  for (int i = 0; i < 1200; ++i) {
    run(*s, 1);
    const auto saved = s->written_media();
    if (!saved.empty()) {
      CHECK(saved.front().extension == "img");
      CHECK(saved.front().image.size() == 737280);
      written = saved.front().image;
      if (contains_bytes(written, "T       BAS")) {
        break;
      }
    }
  }
  REQUIRE_FALSE(written.empty());
  CHECK(written != original);
  const auto bay_written = bay->written(0, 0);
  REQUIRE(bay_written.has_value());
  CHECK(bay_written->extension == "img");
  CHECK(bay_written->image.size() == 737280);
  CHECK(contains_bytes(bay_written->image, "T       BAS"));

  auto in = s->make_input();
  in.set_pressed(*s->controller().find_button("Reset"), true);
  s->run_frame(in);
  run(*s, 600);
  tap(*s, "Key Return");
  run(*s, 100);
  type_line(*s, "LOAD \"T.BAS\"");
  tap(*s, "Key Return");
  run(*s, 800);
  type_line(*s, "RUN");
  tap(*s, "Key Return");
  run(*s, 300);
  INFO(vram_text(*s));
  CHECK(has_text(*s, "42"));

  const auto state = s->save_state();
  run(*s, 40);
  const auto expected = s->digest();
  s->load_state(state);
  run(*s, 40);
  CHECK(s->digest() == expected);
}

// IS-BASIC saves the program to a blank CSW (SAVE returns ok, the recording has a leader and data), and a fresh
// machine reads it through B6 and RUNs it to 42.
TEST_CASE("Enterprise: a BASIC SAVE to a blank tape loads back on a fresh machine (local)", "[enterprise]") {
  if (!have_firmware()) {
    SKIP("the Enterprise's EXOS ROMs are not in tests/data/local/firmware/enterprise");
  }
  const auto basic = kLocal / "firmware/enterprise/ep64_basic_2.1.rom";
  if (!std::filesystem::exists(basic)) {
    SKIP("the Enterprise BASIC cartridge ROM is not in tests/data/local/firmware/enterprise");
  }

  auto source = boot("Ep128", {{"exdos", "false"}, {"auto_tape", "false"}});
  source->insert_media(1, read_file(basic), "ep64_basic_2.1.rom"); // (the cartridge slot without EXDOS)
  run(*source, 600);
  // IS-BASIC drops the first keys it is given after starting: a Return first, then the line.
  tap(*source, "Key Return");
  run(*source, 100);
  type_line(*source, "10 PRINT 42");
  tap(*source, "Key Return");
  run(*source, 150);

  auto* deck = source->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  const auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  source->insert_media(0, blank->image, "blank.csw"); // (the tape slot without EXDOS)
  tap(*source, "Record Tape");
  REQUIRE(deck->tape_recording());
  type_line(*source, "SAVE \"T\"");
  tap(*source, "Key Return");
  run(*source, 3000);
  tap(*source, "Stop Tape");
  REQUIRE_FALSE(deck->tape_recording());

  auto* bay = source->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  const auto written = bay->written(0, 0);
  REQUIRE(written.has_value());
  REQUIRE_FALSE(written->image.empty());
  const auto recorded = devices::read_tape(written->image);
  std::size_t pulse_count = 0;
  for (const auto& block : recorded) {
    pulse_count += block.periods.size();
  }
  CHECK(pulse_count > 100);

  auto destination = boot("Ep128", {{"exdos", "false"}, {"auto_tape", "false"}});
  destination->insert_media(1, read_file(basic), "ep64_basic_2.1.rom"); // (the cartridge slot without EXDOS)
  run(*destination, 600);
  destination->insert_media(0, written->image, "saved.csw");
  tap(*destination, "Key Return");
  run(*destination, 100);
  type_line(*destination, "LOAD \"T\"");
  tap(*destination, "Key Return");
  tap(*destination, "Play Tape");
  run(*destination, 3000);
  tap(*destination, "Stop Tape");
  type_line(*destination, "RUN");
  tap(*destination, "Key Return");
  run(*destination, 300);
  const auto text = vram_text(*destination);
  INFO(text);
  CHECK(text.find("42") != std::string::npos);
}

TEST_CASE("Enterprise: a program's files make a disk that starts it", "[enterprise]") {
  using cores::enterprise::disk_of_programs;
  constexpr std::size_t kRoot = 0xE00;
  std::vector<std::uint8_t> code(20);
  code[1] = 5;
  code[2] = 4;
  auto basic = code;
  basic[1] = 4;
  const std::vector<std::uint8_t> other(300, 0x55);
  const auto names = [](const std::vector<std::uint8_t>& disk) {
    std::vector<std::string> out;
    for (std::size_t at = kRoot; disk[at] != 0; at += 32) {
      out.emplace_back(disk.begin() + static_cast<std::ptrdiff_t>(at),
                       disk.begin() + static_cast<std::ptrdiff_t>(at + 11));
    }
    return out;
  };

  const std::vector<emu::NamedFile> game{{"set/LEVEL.DAT", other}, {"set/Some Game (1986)(Maker).com", code}};
  const auto disk = disk_of_programs(game);
  REQUIRE(disk);
  CHECK(names(*disk) == std::vector<std::string>{"START      ", "LEVEL   DAT", "SOMEGAMECOM"});

  // the machine code before the BASIC that puts it in, unless there are several
  const std::vector<emu::NamedFile> several{{"A.COM", code}, {"B.COM", code}, {"MENU.BAS", basic}};
  const auto menu = disk_of_programs(several);
  REQUIRE(menu);
  CHECK((*menu)[0x1C00 + 1] == 4);

  CHECK_FALSE(disk_of_programs(std::vector<emu::NamedFile>{{"LEVEL.DAT", other}}));
  CHECK_FALSE(disk_of_programs(std::vector<emu::NamedFile>{{"GAME.IMG", other}, {"GAME.COM", code}}));
}

TEST_CASE("Enterprise: a game's program files load by themselves (local)", "[enterprise][local]") {
  const std::vector<std::filesystem::path> files{kLocal / "enterprise/tosec/Enterprise 64 & 128 [TOSEC]" /
                                                 "Enterprise 64 & 128 - Games - [Multipart] (TOSEC-v2011-10-16_CM)" /
                                                 "Hungry Creature (1995)(Bodnar, Tamas)[basic].zip"};
  if (!have_firmware() || !std::filesystem::exists(files[0])) {
    SKIP("Hungry Creature or the Enterprise's ROMs aren't here");
  }
  auto s = boot("Ep128", {{"exdos", "true"}});
  host::insert_game(*s, files);
  host::Typist typist(s->core(), "enterprise");
  typist.type(host::game_loading(*s, files));
  auto input = s->make_input();
  bool started = false;
  for (int frame = 0; frame < 2500 && !started; ++frame) {
    typist.fill(input);
    s->run_frame(input);
    started = frame > 1000 && frame % 50 == 0 && !has_text(*s, "ok");
  }
  CHECK(started);
}

TEST_CASE("Enterprise: a game's recording in ep128emu's format loads by itself (local)", "[enterprise][local]") {
  const std::vector<std::filesystem::path> files{kLocal / "enterprise/ep128_tape/nodes_of_yesod.tap"};
  if (!have_firmware() || !std::filesystem::exists(files[0])) {
    SKIP("Nodes of Yesod or the Enterprise's ROMs aren't here");
  }
  auto s = boot("Ep128");
  host::insert_game(*s, files);
  host::Typist typist(s->core(), "enterprise");
  typist.type(host::game_loading(*s, files));
  auto input = s->make_input();
  bool loading = false;
  bool started = false;
  constexpr int kLongest = 14000; // frames: the tape is read at its real speed
  for (int frame = 0; frame < kLongest && !started; ++frame) {
    typist.fill(input);
    s->run_frame(input);
    if (frame % 50 == 0) {
      const bool shown = has_text(*s, "LOADING");
      started = loading && !shown;
      loading = loading || shown;
    }
  }
  CHECK(loading);
  CHECK(started);
}
