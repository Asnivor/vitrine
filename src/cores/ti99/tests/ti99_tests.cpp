// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "cores/ti99/console.h"
#include "cores/ti99/disk_image.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "host/firmware/firmware_manager.h"
#include "host/media/media_files.h"
#include "host/runner.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <miniz.h>

#include <algorithm>
#include <cmath>
#include <filesystem>

namespace {
using namespace vitrine;
const auto kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

std::unique_ptr<host::Session> boot(const std::string& model, bool disk = false, const std::string& card = "TI") {
  const auto* factory = cores::find_core("ti99");
  REQUIRE(factory != nullptr);
  static host::FirmwareManager manager(kLocal / "firmware", {});
  for (const auto& requirement : factory->firmware()) {
    const bool controller = requirement.id.starts_with("ti99.disk") || requirement.id == "ti99.bwg" ||
                            requirement.id == "ti99.corcomp";
    if ((requirement.required || (disk && controller) || (model == "PAL" && requirement.id == "ti99.eu") ||
         (model == "QI" && requirement.id == "ti99.qi") ||
         (model == "TI994" && requirement.id.starts_with("ti99.4"))) &&
        !manager.resolve(requirement).found()) {
      SKIP("Missing local TI firmware " << requirement.id);
    }
  }
  host::SessionOptions options;
  options.firmware = manager.provider(factory->firmware());
  emu::SettingsValues sync(factory->sync_schema());
  sync.set("model", model);
  sync.set("disk", disk);
  sync.set("disk_card", card);
  return std::make_unique<host::Session>(*factory, sync, emu::SettingsValues(factory->settings_schema()), options);
}

void run(host::Session& session, int frames) {
  const auto input = session.make_input();
  for (int i = 0; i < frames; ++i) {
    session.run_frame(input);
  }
}

std::string screen(host::Session& session) {
  auto* vram = session.core().service<emu::MemoryDomains>()->find("VRAM");
  REQUIRE(vram);
  std::string text;
  for (int i = 0; i < 768; ++i) {
    int value = vram->peek(i);
    if (value >= 128) {
      value -= 96;
    }
    text += value >= 32 && value < 127 ? static_cast<char>(value) : '.';
    if (i % 32 == 31) {
      text += '\n';
    }
  }
  return text;
}

void press(host::Session& session, const std::string& key, bool shift = false) {
  auto input = session.make_input();
  if (shift) {
    input.set_pressed(session.controller().find_button("Key Shift").value(), true);
    session.run_frame(input);
  }
  input.set_pressed(session.controller().find_button("Key " + key).value(), true);
  for (int i = 0; i < 6; ++i) {
    session.run_frame(input);
  }
  run(session, 6);
}

TEST_CASE("TI BASIC answers the keyboard and replays (local)", "[ti99]") {
  for (const auto* model : {"NTSC", "PAL", "QI"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      run(*session, 180);
      press(*session, "Space");
      run(*session, 90);
      press(*session, "1");
      run(*session, 150);
      for (char key : std::string_view("PRINT")) {
        press(*session, std::string(1, key));
      }
      press(*session, "Space");
      press(*session, "6");
      press(*session, "8", true);
      press(*session, "7");
      const auto state = session->save_state();
      press(*session, "Enter");
      run(*session, 40);
      const auto text = screen(*session);
      INFO(text);
      REQUIRE(text.find("42") != std::string::npos);
      const auto expected = session->digest();
      session->load_state(state);
      press(*session, "Enter");
      run(*session, 40);
      CHECK(session->digest() == expected);
    }
  }
}

TEST_CASE("The first TI-99/4 has its small keyboard, its joysticks and its calculator (local)", "[ti99]") {
  auto session = boot("TI994");
  run(*session, 180);
  press(*session, "Left Space");
  run(*session, 90);
  const auto menu = screen(*session);
  INFO(menu);
  REQUIRE(menu.find("2 FOR EQUATION CALCULATOR") != std::string::npos);
  press(*session, "1");
  run(*session, 150);
  const auto enter = [&](std::string_view line) { // its signs are on SHIFT
    for (const char c : line) {
      if (c == ' ') {
        press(*session, "Space");
      } else if (c == '(' || c == ')') {
        press(*session, c == '(' ? "9" : "0", true);
      } else if (c == ',' || c == ';') {
        press(*session, c == ',' ? "." : "M", true);
      } else {
        press(*session, std::string(1, c));
      }
    }
    press(*session, "Enter");
    run(*session, 40);
  };
  enter("10 CALL JOYST(1,X,Y)");
  enter("20 PRINT X;Y");
  enter("30 GOTO 10");
  enter("RUN");
  auto input = session->make_input();
  input.set_pressed(session->controller().find_button("P1 Up").value(), true);
  input.set_pressed(session->controller().find_button("P1 Left").value(), true);
  for (int i = 0; i < 200; ++i) {
    session->run_frame(input);
  }
  const auto text = screen(*session);
  INFO(text);
  CHECK(text.find("-4  4") != std::string::npos);
}

void insert(host::Session& session, const std::string& file) {
  const auto path = kLocal / "ti99/tosec/Texas Instruments TI-99 4A [TOSEC]/Command Modules" / file;
  if (!std::filesystem::exists(path)) {
    SKIP("Missing local module " << file);
  }
  auto* bay = session.core().service<emu::MediaBay>();
  for (auto& part : host::read_media_files(path, *bay, 0)) {
    session.insert_media(0, std::move(part.data), part.name, part.path);
  }
}

TEST_CASE("TI Extended BASIC runs DSK1.LOAD (local)", "[ti99][ti99disk]") {
  const auto path =
      kLocal / "ti99/tosec/Texas Instruments TI-99 4A [TOSEC]/Various/13 Extended Basic Games (198x)(-)(PD).zip";
  if (!std::filesystem::exists(path)) {
    SKIP("Missing 13 Extended Basic Games");
  }
  auto session = boot("NTSC", true);
  insert(*session, "Extended Basic v110 (1981)(Texas Instruments)[PHM 3026].zip");
  auto* bay = session->core().service<emu::MediaBay>();
  for (auto& disk : host::read_media_files(path, *bay, 1)) {
    session->insert_media(1, std::move(disk.data), disk.name, disk.path);
  }
  run(*session, 180);
  press(*session, "Space");
  run(*session, 90);
  press(*session, "2");
  run(*session, 650);
  const auto output = screen(*session);
  INFO(output);
  INFO(session->core().service<emu::Debuggable>()->registers().front().value);
  INFO(session->core().service<emu::DriveActivity>()->drives()[0].steps);
  REQUIRE(output.find("DISKETTE MENU") != std::string::npos);
  REQUIRE(output.find("DISK? (1-3)") != std::string::npos);
  const auto state = session->save_state();
  press(*session, "1");
  run(*session, 180);
  const auto expected = session->digest();
  session->load_state(state);
  press(*session, "1");
  run(*session, 180);
  CHECK(session->digest() == expected);
}

TEST_CASE("TI command modules from TOSEC (local)", "[ti99][modules]") {
  for (const std::string title : {"Extended Basic", "Editor-Assembler", "Mini Memory", "Parsec", "TI Invaders"}) {
    DYNAMIC_SECTION(title) {
      auto session = boot("NTSC");
      if (title == "Extended Basic") {
        insert(*session, "Extended Basic v110 (1981)(Texas Instruments)[PHM 3026].zip");
      } else {
        const auto number = title == "Editor-Assembler" ? "3055"
                            : title == "Mini Memory"    ? "3058"
                            : title == "Parsec"         ? "3112"
                                                        : "3053";
        for (const auto* part : {"1", "2"}) {
          insert(*session, title + (title == "Parsec" ? " (1982)" : " (1981)") + "(Texas Instruments)(Part " + part +
                               " of 2)[PHM " + number + "].zip");
        }
      }
      run(*session, 180);
      press(*session, "Space");
      run(*session, 90);
      const auto menu = screen(*session);
      INFO(menu);
      REQUIRE(menu.find("2 FOR") != std::string::npos);
      int speech_writes = 0;
      auto* hooks = session->core().service<emu::ExecHooks>();
      hooks->set_port_write_hook([&](std::uint64_t address, std::uint8_t) {
        if ((address & 0xfc00) == 0x9400) {
          ++speech_writes;
        }
      });
      press(*session, title == "Mini Memory" ? "3" : "2");
      run(*session, 240);
      const auto output = screen(*session);
      INFO(output);
      REQUIRE(output != menu);
      if (title == "Extended Basic") {
        REQUIRE(menu.find("TI EXTENDED BASIC") != std::string::npos);
        REQUIRE(output.find("READY") != std::string::npos);
        for (char key : std::string_view("PRINT")) {
          press(*session, std::string(1, key));
        }
        press(*session, "Space");
        press(*session, "6");
        press(*session, "8", true);
        press(*session, "7");
        press(*session, "Enter");
        run(*session, 40);
        CHECK(screen(*session).find("42") != std::string::npos);
      } else if (title == "Parsec") {
        CHECK(output.find("PRESS ANY KEY TO BEGIN") != std::string::npos);
        press(*session, "Space");
        run(*session, 240);
        CHECK(speech_writes > 1);
      } else if (title == "Mini Memory") {
        auto* bus = session->core().service<emu::MemoryDomains>()->find("System Bus");
        auto* save = session->core().service<emu::SaveRam>();
        bus->poke(0x7123, 0x5a);
        CHECK(save->save_ram().at(0x123) == 0x5a);
        session->eject_media(0);
        CHECK(save->save_ram().at(0x123) == 0x5a);
      }
      hooks->set_port_write_hook({});
    }
  }
}

TEST_CASE("TI console wait states, RAM, timer and speech bus", "[ti99]") {
  const auto* factory = cores::find_core("ti99");
  emu::SettingsValues sync(factory->sync_schema()), settings(factory->settings_schema());
  const auto firmware = [](std::string_view id) {
    const bool voice = id.starts_with("ti99.speech");
    std::vector<std::uint8_t> bytes(voice ? 16384 : id.starts_with("ti99.grom") ? 6144 : 4096);
    if (voice) {
      bytes[0] = id == "ti99.speech1" ? 0x55 : 0xda;
    }
    return bytes;
  };
  cores::ti99::Console board({sync, settings, true, firmware});
  const auto initial = board.cycles_;
  board.write(0x8300, 0x1234);
  CHECK(board.read(0x8000, false) == 0x1234);
  CHECK(board.cycles_ == initial);
  board.write(0x2000, 0xabcd);
  board.write(0xa000, 0x7890);
  CHECK(board.read(0x2000, false) == 0xabcd);
  CHECK(board.read(0xa000, false) == 0x7890);
  CHECK(board.cycles_ == initial + 16);
  board.write(0x9c02, 0x1200);
  board.write(0x9c02, 0x3400);
  CHECK(board.read(0x9802, false) == 0x1200);
  CHECK(board.read(0x9802, false) == 0x3500);
  CHECK(board.read(0x9802, false) == 0x3500);
  board.cru_write(0, true);
  board.cru_write(4, true); // interval 8
  board.cru_write(0, false);
  board.cycles_ += 64;
  board.cru_write(0, true);
  CHECK(board.cru_read(1));
  CHECK_FALSE(board.cru_read(4));
  board.cycles_ += 64;
  CHECK(board.cru_read(1)); // latched seven while counter is six
  board.cru_write(0, false);
  board.cru_write(3, true); // enable timer
  board.cru_write(0, true);
  CHECK_FALSE(board.cru_read(1));
  CHECK(board.cru_read(15));
  board.cycles_ += 6 * 64;
  CHECK_FALSE(board.cru_read(15));
  board.cru_write(0, false);
  board.cru_write(3, false);
  board.rows_[6] = 0x01; // P1 fire
  board.rows_[7] = 0x10; // P2 up
  board.cru_write(18, false);
  CHECK_FALSE(board.cru_read(3));
  CHECK(board.cru_read(7));
  board.cru_write(18, true);
  CHECK(board.cru_read(3));
  CHECK_FALSE(board.cru_read(7));
  // Serial ROM sends the least significant bit first.
  for (int chip = 0; chip < 2; ++chip) {
    for (int nibble = 0; nibble < 5; ++nibble) {
      board.write(0x9400, static_cast<std::uint16_t>(nibble == 3 && chip == 1 ? 0x4400 : 0x4000));
    }
    board.write(0x9400, 0x1000); // Read Byte
    CHECK(board.read(0x9000, false) == (chip == 0 ? 0xaa00 : 0x5b00));
  }
  sync.set("ram32", false);
  sync.set("speech", false);
  cores::ti99::Console bare({sync, settings, true, firmware});
  bare.write(0xa000, 0x7890);
  CHECK(bare.read(0xa000, false) == 0);
  CHECK(bare.read(0x9000, false) == 0);
}

void basic_line(host::Session& session, std::string_view line) {
  for (char key : line) {
    press(session, key == ' ' ? "Space" : std::string(1, key), key >= 'A' && key <= 'Z');
  }
  press(session, "Enter");
  run(session, 35);
}

void enter_basic(host::Session& session) {
  run(session, 180);
  press(session, "Space");
  run(session, 90);
  press(session, "1");
  run(session, 150);
}

TEST_CASE("TI BASIC records and loads CS1 (local)", "[ti99][ti99tape]") {
  auto session = boot("NTSC");
  enter_basic(*session);
  auto* deck = session->core().service<emu::TapeDeckStatus>();
  const auto slot = deck->media_slot();
  session->insert_media(slot, deck->blank_tape()->image, "blank.csw");
  basic_line(*session, "100 PRINT 12345");
  basic_line(*session, "SAVE CS1");
  run(*session, 90);
  press(*session, "Enter");
  run(*session, 90);
  auto input = session->make_input();
  input.set_pressed(session->controller().find_button("Record Tape").value(), true);
  session->run_frame(input);
  press(*session, "Enter");
  run(*session, 1100);
  const auto saved = screen(*session);
  INFO(saved);
  const auto recording = session->core().service<emu::MediaBay>()->written(slot, 0);
  REQUIRE(recording);
  INFO(recording->image.size());
  auto reader = boot("NTSC");
  enter_basic(*reader);
  reader->insert_media(slot, recording->image, "test.csw");
  basic_line(*reader, "OLD CS1");
  run(*reader, 90);
  press(*reader, "Enter");
  run(*reader, 90);
  press(*reader, "Enter");
  run(*reader, 1100);
  press(*reader, "Enter");
  run(*reader, 60);
  basic_line(*reader, "RUN");
  const auto result = screen(*reader);
  INFO(result);
  REQUIRE(result.find("12345") != std::string::npos);
}

TEST_CASE("TI RPK resolves the fixed ROM and switched upper pages", "[ti99]") {
  const std::string layout = R"(<romset><resources>
    <rom id="fixed" file="first.bin"/><rom id="pair" file="second.bin"/>
    </resources><configuration><pcb type="paged12k">
    <socket id="rom_socket" uses="fixed"/><socket id="rom2_socket" uses="pair"/>
    </pcb></configuration></romset>)";
  std::vector<std::uint8_t> fixed(4096, 0x12), pair(8192, 0x34);
  pair[4096] = 0x56;
  mz_zip_archive archive{};
  REQUIRE(mz_zip_writer_init_heap(&archive, 0, 0));
  REQUIRE(mz_zip_writer_add_mem(&archive, "layout.xml", layout.data(), layout.size(), 0));
  REQUIRE(mz_zip_writer_add_mem(&archive, "first.bin", fixed.data(), fixed.size(), 0));
  REQUIRE(mz_zip_writer_add_mem(&archive, "second.bin", pair.data(), pair.size(), 0));
  void* data = nullptr;
  std::size_t length = 0;
  REQUIRE(mz_zip_writer_finalize_heap_archive(&archive, &data, &length));
  mz_zip_writer_end(&archive);
  std::unique_ptr<void, decltype(&mz_free)> memory(data, mz_free);
  auto module = cores::ti99::Cartridge::load({static_cast<const std::uint8_t*>(data), length}, "test.rpk");
  CHECK(module.read(0x6000) == 0x12);
  CHECK(module.read(0x7000) == 0x34);
  module.write(0x6002, 0);
  CHECK(module.read(0x6000) == 0x12);
  CHECK(module.read(0x7000) == 0x56);
}

TEST_CASE("TI disk card writes inverted FM bytes to DSK3", "[ti99][ti99write]") {
  using cores::ti99::DiskCard;
  const auto* factory = cores::find_core("ti99");
  emu::SettingsValues sync(factory->sync_schema()), settings(factory->settings_schema());
  DiskCard card({sync, settings, true, [](std::string_view) { return std::vector<std::uint8_t>(4096); }});
  std::vector<std::uint8_t> disk(184320);
  card.add(2, disk, "test.dsk");
  card.cru_write(DiskCard::kCruBase, true);
  card.cru_write(DiskCard::kCruBase + 6, true); // DSK3
  card.cru_write(DiskCard::kCruBase + 7, true); // reverse side
  card.cru_write(DiskCard::kCruBase + 1, true); // motor
  card.run_to(3500000);
  card.write(0x5ffc, 0xff);                     // sector zero
  card.write(0x5ff8, 0x5f);                     // Write Sector
  card.cru_write(DiskCard::kCruBase + 2, true); // wait for DRQ
  for (int i = 0; i < 256; ++i) {
    card.write(0x5ffe, static_cast<std::uint8_t>(~i));
  }
  card.run_to(6000000);
  const auto saved = card.written(2, 0);
  REQUIRE(saved);
  for (int i = 0; i < 256; ++i) {
    disk[79 * 9 * 256 + i] = static_cast<std::uint8_t>(i);
  }
  CHECK(saved->image == disk);
}

TEST_CASE("TI-99/4A: the double-density cards run Extended BASIC from a double-density disk (local)", "[ti99][ti99bwg]") {
  const auto path =
      kLocal / "ti99/tosec/Texas Instruments TI-99 4A [TOSEC]/Various/cSHELL99 System v2.0 (1989)(Joe Ross).zip";
  if (!std::filesystem::exists(path)) {
    SKIP("Missing cSHELL99 System disk");
  }
  const std::string card = GENERATE("BwG", "CorComp", "Myarc");
  INFO(card);
  auto session = boot("NTSC", true, card);
  insert(*session, "Extended Basic v110 (1981)(Texas Instruments)[PHM 3026].zip");
  auto* bay = session->core().service<emu::MediaBay>();
  for (auto& disk : host::read_media_files(path, *bay, 1)) {
    session->insert_media(1, std::move(disk.data), disk.name, disk.path);
  }
  run(*session, 600);
  press(*session, "Space");
  run(*session, 90);
  press(*session, "2");
  // Extended BASIC runs DSK1.LOAD from the double-density disk; cSHELL99's loader then loads its menu.
  std::string seen;
  bool running = false;
  for (int step = 0; step < 60 && !running; ++step) {
    run(*session, 100);
    seen = screen(*session);
    running = seen.find("System File Disk") != std::string::npos;
  }
  if (!running) {
    WARN(seen);
  }
  CHECK(running);
  CHECK(seen.find("I/O ERROR") == std::string::npos);
  const auto* activity = session->core().service<emu::DriveActivity>();
  REQUIRE(activity != nullptr);
  CHECK(activity->drives().size() == 4);
  CHECK(activity->drives()[0].kind == "5.25inch");
}

TEST_CASE("TI-99/4A BwG loads a single-density program from disk (local)", "[ti99][ti99bwg]") {
  const auto path =
      kLocal / "ti99/tosec/Texas Instruments TI-99 4A [TOSEC]/Various/13 Extended Basic Games (198x)(-)(PD).zip";
  if (!std::filesystem::exists(path)) {
    SKIP("Missing 13 Extended Basic Games disk");
  }
  auto session = boot("NTSC", true, "BwG");
  insert(*session, "Extended Basic v110 (1981)(Texas Instruments)[PHM 3026].zip");
  auto* bay = session->core().service<emu::MediaBay>();
  for (auto& disk : host::read_media_files(path, *bay, 1)) {
    session->insert_media(1, std::move(disk.data), disk.name, disk.path);
  }
  run(*session, 600);
  press(*session, "Space");
  run(*session, 90);
  press(*session, "2");
  std::string seen;
  bool menu = false;
  for (int step = 0; step < 60 && !menu; ++step) {
    run(*session, 100);
    seen = screen(*session);
    menu = seen.find("DISKETTE MENU") != std::string::npos;
  }
  if (!menu) {
    WARN(seen);
  }
  CHECK(menu);
}

TEST_CASE("TI-99/4A BwG replays deterministically (local)", "[ti99][ti99bwg]") {
  const auto* factory = cores::find_core("ti99");
  static host::FirmwareManager manager(kLocal / "firmware", {});
  bool rom = false;
  for (const auto& requirement : factory->firmware()) {
    if (requirement.id == "ti99.bwg") {
      rom = manager.resolve(requirement).found();
    }
  }
  if (!rom) {
    SKIP("Missing local TI BwG firmware");
  }
  host::SessionOptions options;
  options.firmware = manager.provider(factory->firmware());
  emu::SettingsValues sync(factory->sync_schema());
  sync.set("disk", true);
  sync.set("disk_card", "BwG");
  const auto report = host::verify_determinism(*factory, sync, 120, 1, options);
  INFO(report.check << " at frame " << report.frame << ": " << report.detail);
  CHECK(report.passed);
}

TEST_CASE("TI-99/4A Parsec's speech sounds through the Speech Synthesizer (local)", "[ti99][speech]") {
  const auto* factory = cores::find_core("ti99");
  REQUIRE(factory != nullptr);
  static host::FirmwareManager manager(kLocal / "firmware", {});
  bool speech_roms = true;
  for (const auto& requirement : factory->firmware()) {
    if (requirement.id.starts_with("ti99.speech") && !manager.resolve(requirement).found()) {
      speech_roms = false;
    }
  }
  if (!speech_roms) {
    SKIP("Missing local TI speech vocabulary ROMs");
  }
  auto session = boot("NTSC");
  for (const auto* part : {"1", "2"}) {
    insert(*session, std::string("Parsec (1982)(Texas Instruments)(Part ") + part + " of 2)[PHM 3112].zip");
  }
  run(*session, 180);
  press(*session, "Space");
  run(*session, 90);
  press(*session, "2");
  run(*session, 240);
  const auto prompt = screen(*session);
  INFO(prompt);
  REQUIRE(prompt.find("PRESS ANY KEY TO BEGIN") != std::string::npos);
  int speech_writes = 0;
  auto* hooks = session->core().service<emu::ExecHooks>();
  hooks->set_port_write_hook([&](std::uint64_t address, std::uint8_t) {
    if ((address & 0xfc00) == 0x9400) {
      ++speech_writes;
    }
  });
  press(*session, "Space");
  constexpr int kFrames = 360;
  constexpr int kSpeechLevel = 250;  // above the low-level tail after the phrase
  std::size_t channel_samples = 0, active = 0, first_active = 0, last_active = 0;
  bool seen = false;
  int peak = 0;
  double sum_squares = 0.0;
  const auto input = session->make_input();
  for (int frame = 0; frame < kFrames; ++frame) {
    session->run_frame(input);
    for (const auto v : session->core().audio().samples) {
      const auto amplitude = std::abs(static_cast<int>(v));
      if (amplitude > kSpeechLevel) {
        if (!seen) {
          first_active = channel_samples;
          seen = true;
        }
        last_active = channel_samples;
        ++active;
      }
      if (amplitude > peak) {
        peak = amplitude;
      }
      sum_squares += static_cast<double>(v) * static_cast<double>(v);
      ++channel_samples;
    }
  }
  hooks->set_port_write_hook({});
  const auto total_seconds = static_cast<double>(channel_samples / emu::kAudioChannels) / emu::kAudioSampleRate;
  const auto active_seconds = static_cast<double>(active / emu::kAudioChannels) / emu::kAudioSampleRate;
  const auto span_seconds =
      static_cast<double>((last_active - first_active) / emu::kAudioChannels) / emu::kAudioSampleRate;
  const auto rms = std::sqrt(sum_squares / static_cast<double>(channel_samples));
  INFO("speech writes " << speech_writes << ", audio " << total_seconds << " s, active " << active_seconds
                         << " s, span " << span_seconds << " s, peak " << peak << ", rms " << rms);
  CHECK(speech_writes > 1);
  CHECK(peak > 1000);
  CHECK(active_seconds > 0.25);
  CHECK(span_seconds > 1.0);
  CHECK(span_seconds < 4.0);
}

TEST_CASE("TI-99/4A title screen (local)", "[ti99]") {
  auto session = boot("NTSC");
  run(*session, 180);
  const auto text = screen(*session);
  INFO(text);
  INFO(session->core().service<emu::Debuggable>()->registers()[0].value);
  REQUIRE(text.find("PRESS") != std::string::npos);
}

TEST_CASE("TI disks: a capture in single or double density goes in as its tracks and is saved as an HFE",
          "[ti99][flux]") {
  for (const std::size_t size : {92160u, 184320u, 368640u}) {
    CAPTURE(size);
    std::vector<std::uint8_t> dump(size);
    for (std::size_t i = 0; i < dump.size(); ++i) {
      dump[i] = static_cast<std::uint8_t>(i / 256 + i * 7);
    }
    const auto captured = devices::hfe_from_flux(*cores::ti99::read_disk_image(dump).disk);
    auto medium = cores::ti99::read_disk_image(captured);
    REQUIRE(medium.disk->captured);
    CHECK_FALSE(cores::ti99::written_disk_image(medium, "disk.hfe").has_value());
    medium.disk->write_track(0, 0, medium.disk->track(1, 0));
    const auto saved = cores::ti99::written_disk_image(medium, "disk.hfe");
    REQUIRE(saved.has_value());
    CHECK(saved->extension == "hfe");
    const auto again = cores::ti99::read_disk_image(saved->image);
    CHECK(again.disk->track(0, 0)->packed_cells() == medium.disk->track(1, 0)->packed_cells());
    CHECK(again.disk->track(39, 0)->packed_cells() == medium.disk->track(39, 0)->packed_cells());
  }
}
} // namespace
