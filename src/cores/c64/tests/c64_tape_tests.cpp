// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The datasette: a PRG in the tape slot becomes a tape saved as the KERNAL saves it, and LOAD then PLAY reads it
// through the C64's own KERNAL (the Open ROMs', and Commodore's where the ROMs are local), the program then
// running; a TAP image of the same tape loads the same; the tape panel names the file.

#include "cores/registry.h"
#include "devices/storage/tape/formats/c64tap/cbm_tape.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <filesystem>
#include <memory>
#include <string>

namespace {

using namespace vitrine;

std::filesystem::path local_firmware() {
  return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local" / "firmware" / "c64";
}

std::unique_ptr<host::Session> boot(const std::string& model, const std::string& roms,
                                    const std::string& program_load = "Tape", const std::string& drive = "Auto",
                                    bool autostart = false) {
  const auto* f = cores::find_core("c64");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw(local_firmware(), std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", model);
  sync.set("rom_set", roms);
  sync.set("program_load", program_load);
  sync.set("drive", drive);
  sync.set("autostart", autostart);  // (off: most tests type their own LOADs)
  emu::SettingsValues settings(f->settings_schema());
  settings.set("signal", "Clean");  // (no monitor to draw: quicker)
  return std::make_unique<host::Session>(*f, sync, settings, o);
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

void press(host::Session& s, std::initializer_list<std::string> names, int hold = 3, int gap = 3) {
  auto in = s.make_input();
  for (const auto& n : names) {
    const auto b = s.controller().find_button(n);
    REQUIRE(b.has_value());
    in.set_pressed(*b, true);
  }
  for (int i = 0; i < hold; ++i) {
    s.run_frame(in);
  }
  run(s, gap);
}

void type(host::Session& s, const std::string& text) {
  for (const char c : text) {
    if (c == '"') {
      press(s, {"Key Left Shift", "Key 2"});
    } else if (c == ' ') {
      press(s, {"Key Space"});
    } else if (c == ',') {
      press(s, {"Key Comma"});
    } else {
      press(s, {std::string("Key ") + c});
    }
  }
  press(s, {"Key Return"});
}

std::string screen(host::Session& s) {
  auto* ram = s.core().service<emu::MemoryDomains>()->main_memory();
  std::string out;
  for (int r = 0; r < 25; ++r) {
    for (int c = 0; c < 40; ++c) {
      const int v = ram->peek(static_cast<std::uint64_t>(0x0400 + r * 40 + c)) & 0x7F;
      out += v == 0 ? '@' : v < 27 ? static_cast<char>('A' + v - 1) : v < 64 ? static_cast<char>(v) : '?';
    }
    out += '\n';
  }
  return out;
}

// 10 PRINT "TAPE OK": a BASIC program as a PRG (its load address, $0801, first)
std::vector<std::uint8_t> program() {
  std::vector<std::uint8_t> line = {0x0A, 0x00, 0x99, 0x20, 0x22};
  for (const char c : std::string("TAPE OK")) {
    line.push_back(static_cast<std::uint8_t>(c));
  }
  line.push_back(0x22);
  line.push_back(0x00);
  const auto next = static_cast<std::uint16_t>(0x0801 + 2 + line.size());
  std::vector<std::uint8_t> prg = {0x01, 0x08, static_cast<std::uint8_t>(next & 0xFF), static_cast<std::uint8_t>(next >> 8)};
  prg.insert(prg.end(), line.begin(), line.end());
  prg.push_back(0x00);
  prg.push_back(0x00);
  return prg;
}

// LOAD "",1, PLAY, and run until BASIC is READY. again; then the program in memory, and RUN prints.
void load_and_run(host::Session& s, std::vector<std::uint8_t> image, const std::string& name) {
  run(s, 150);
  s.insert_media(0, std::move(image), name);
  type(s, "LOAD \"\",1");  // device 1, the tape (a bare LOAD is the Open ROMs' disk)
  run(s, 30);
  press(s, {"Play Tape"});
  int frames = 0;
  for (; frames < 3000; frames += 25) {
    run(s, 25);
    const auto text = screen(s);
    if (text.find("LOADING") != std::string::npos && text.rfind("READY.") > text.find("LOADING")) {
      break;
    }
  }
  INFO(screen(s));
  REQUIRE(frames < 3000);
  const auto prg = program();
  auto* ram = s.core().service<emu::MemoryDomains>()->main_memory();
  for (std::size_t i = 2; i < prg.size(); ++i) {
    CHECK(ram->peek(0x0801 + i - 2) == prg[i]);
  }
  type(s, "RUN");
  run(s, 20);
  INFO(screen(s));
  CHECK(screen(s).find("TAPE OK") != std::string::npos);
}

} // namespace

TEST_CASE("C64 tape: a PRG LOADs from the datasette through the Open ROMs' KERNAL", "[c64][tape]") {
  auto s = boot("C64Ntsc", "OpenRoms");
  load_and_run(*s, program(), "test.prg");
  // the tape panel: the header names the file
  const auto details = s->core().service<emu::TapeDeckStatus>()->block_details();
  REQUIRE(!details.empty());
  CHECK(details[0].title == "Header: TEST");
  CHECK(details[0].checksum_ok == true);
}

TEST_CASE("C64 tape: a PRG LOADs through Commodore's KERNAL", "[c64][tape]") {
  if (!std::filesystem::exists(local_firmware())) {
    SKIP("Commodore's ROMs are local only");
  }
  for (const char* model : {"C64Ntsc", "C64Pal"}) {
    INFO(model);
    auto s = boot(model, "Commodore");
    load_and_run(*s, program(), "test.prg");
  }
}

namespace {

// The program's tape as a TAP (version 1), as the KERNAL saves it.
std::vector<std::uint8_t> program_tap() {
  const auto prg = program();
  const auto pulses = devices::cbm_tape::encode_file("TEST", devices::cbm_tape::FileType::Relocatable, 0x0801,
                                                     std::span(prg).subspan(2), 985'248 / 2);
  std::vector<std::uint8_t> body;
  for (const auto c : pulses) {
    if (c / 8 >= 1 && c / 8 <= 255 && c % 8 == 0) {
      body.push_back(static_cast<std::uint8_t>(c / 8));
    } else {
      body.insert(body.end(), {0, static_cast<std::uint8_t>(c), static_cast<std::uint8_t>(c >> 8), static_cast<std::uint8_t>(c >> 16)});
    }
  }
  std::vector<std::uint8_t> tap(20, 0);
  std::memcpy(tap.data(), "C64-TAPE-RAW", 12);
  tap[12] = 1;
  const auto n = static_cast<std::uint32_t>(body.size());
  for (int i = 0; i < 4; ++i) {
    tap[static_cast<std::size_t>(16 + i)] = static_cast<std::uint8_t>(n >> (8 * i));
  }
  tap.insert(tap.end(), body.begin(), body.end());
  return tap;
}

} // namespace

TEST_CASE("C64 tape: a tape put in at READY. starts itself (Start media when inserted)", "[c64][tape]") {
  for (const char* roms : {"OpenRoms", "Commodore"}) {
    if (std::string(roms) == "Commodore" && !std::filesystem::exists(local_firmware())) {
      continue;
    }
    INFO(roms);
    auto s = boot("C64Pal", roms, "Tape", "None", true);
    run(*s, 150);
    s->insert_media(0, program_tap(), "test.tap");
    for (int frames = 0; frames < 5000 && screen(*s).find("TAPE OK") == std::string::npos; frames += 25) {
      run(*s, 25);
    }
    INFO(screen(*s));
    CHECK(screen(*s).find("TAPE OK") != std::string::npos);
  }
}

TEST_CASE("C64 tape: a TAP image of the tape loads the same", "[c64][tape]") {
  const auto prg = program();
  const auto pulses = devices::cbm_tape::encode_file("TEST", devices::cbm_tape::FileType::Relocatable, 0x0801,
                                                     std::span(prg).subspan(2), 985'248 / 2);
  std::vector<std::uint8_t> body;
  for (const auto c : pulses) {
    if (c / 8 >= 1 && c / 8 <= 255 && c % 8 == 0) {
      body.push_back(static_cast<std::uint8_t>(c / 8));
    } else {
      body.insert(body.end(), {0, static_cast<std::uint8_t>(c), static_cast<std::uint8_t>(c >> 8), static_cast<std::uint8_t>(c >> 16)});
    }
  }
  std::vector<std::uint8_t> tap(20, 0);
  std::memcpy(tap.data(), "C64-TAPE-RAW", 12);
  tap[12] = 1;
  const auto n = static_cast<std::uint32_t>(body.size());
  for (int i = 0; i < 4; ++i) {
    tap[static_cast<std::size_t>(16 + i)] = static_cast<std::uint8_t>(n >> (8 * i));
  }
  tap.insert(tap.end(), body.begin(), body.end());
  auto s = boot("C64Pal", "OpenRoms");
  load_and_run(*s, tap, "test.tap");
}

TEST_CASE("C64 program files: put in memory, a BASIC program RUNs at once", "[c64][tape]") {
  for (const char* roms : {"OpenRoms", "Commodore"}) {
    if (std::string(roms) == "Commodore" && !std::filesystem::exists(local_firmware())) {
      continue;
    }
    INFO(roms);
    auto s = boot("C64Pal", roms, "Inject", "None");
    run(*s, 30);
    s->insert_media(0, program(), "test.prg");  // in before BASIC is ready: it waits for READY.
    run(*s, 250);
    INFO(screen(*s));
    CHECK(screen(*s).find("TAPE OK") != std::string::npos);
    auto* ram = s->core().service<emu::MemoryDomains>()->main_memory();
    const auto end = 0x0801 + program().size() - 2;
    CHECK((ram->peek(0x2D) | ram->peek(0x2E) << 8) == static_cast<int>(end));  // BASIC's pointers as LOAD leaves them
  }
}

TEST_CASE("C64 program files: put in memory, a state taken while waiting finishes the same", "[c64][tape][determinism]") {
  auto s = boot("C64Pal", "OpenRoms", "Inject", "None");
  run(*s, 30);
  s->insert_media(0, program(), "test.prg");
  const auto state = s->save_state();
  run(*s, 250);
  const auto after = screen(*s);
  s->load_state(state);
  run(*s, 250);
  CHECK(screen(*s) == after);
  CHECK(after.find("TAPE OK") != std::string::npos);
}

TEST_CASE("C64 program files: from a disk made for them, the 1541 loads and RUNs (local ROMs)", "[c64][tape][disk]") {
  if (!std::filesystem::exists(local_firmware() / "1541-II.251968-03.bin")) {
    SKIP("the 1541's and the C64's ROMs are local only");
  }
  auto s = boot("C64Pal", "Commodore", "Disk", "1541");
  run(*s, 200);
  s->insert_media(0, program(), "test.prg");
  for (int f = 0; f < 3000 && screen(*s).find("TAPE OK") == std::string::npos; f += 25) {
    run(*s, 25);
  }
  INFO(screen(*s));
  CHECK(screen(*s).find("LOADING") != std::string::npos);
  CHECK(screen(*s).find("TAPE OK") != std::string::npos);
}

TEST_CASE("C64 tape: a BASIC SAVE to a blank tape LOADs back on a fresh machine (local ROMs)", "[c64][tape]") {
  if (!std::filesystem::exists(local_firmware())) {
    SKIP("Commodore's ROMs are local only");
  }
  auto source = boot("C64Pal", "Commodore");
  run(*source, 150);
  auto* deck = source->core().service<emu::TapeDeckStatus>();
  auto* bay = source->core().service<emu::MediaBay>();
  REQUIRE(deck != nullptr);
  REQUIRE(bay != nullptr);
  const auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  source->insert_media(deck->media_slot(), blank->image, "blank.tap");
  type(*source, "10 PRINT 42");
  press(*source, {"Record Tape"});
  REQUIRE(deck->tape_recording());
  type(*source, "SAVE \"T\",1");
  run(*source, 1500);
  INFO(screen(*source));
  press(*source, {"Stop Tape"});
  const auto written = bay->written(deck->media_slot(), bay->current(deck->media_slot()).value_or(0));
  REQUIRE(written.has_value());
  CHECK(written->extension == "tap");

  auto target = boot("C64Pal", "Commodore");
  run(*target, 150);
  target->insert_media(deck->media_slot(), written->image, "saved.tap");
  type(*target, "LOAD \"T\",1");
  run(*target, 30);
  press(*target, {"Play Tape"});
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
  type(*target, "RUN");
  run(*target, 20);
  INFO(screen(*target));
  CHECK(screen(*target).find("42") != std::string::npos);
}
