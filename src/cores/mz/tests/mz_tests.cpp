// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/mz/mz.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "devices/storage/floppy/media/mfm_format.h"
#include "devices/storage/quickdisk/quickdisk.h"
#include "host/firmware/firmware_manager.h"
#include "host/media/media_files.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace {
using namespace vitrine;
const auto kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

std::unique_ptr<host::Session> boot(const std::string& model, bool accelerate = true,
                                    const std::string& floppy = "None", bool compatibility = false) {
  const auto& factory = cores::mz_factory();
  static host::FirmwareManager manager(kLocal / "firmware", {});
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  const std::string id = model == "MZ-1500"   ? "mz.1500"
                         : model == "MZ-800"  ? "mz.800"
                         : model == "MZ-700"  ? "mz.700"
                         : model == "MZ-700J" ? "mz.700j"
                         : model == "MZ-80A"  ? "mz.80a"
                                              : "mz.80k";
  if (!options.firmware(id) || (model != "MZ-800" && !options.firmware(model == "MZ-1500" ? "mz.700jcg" : id + "cg"))) {
    SKIP("Missing local firmware for " << model);
  }
  if (floppy == "MZ-1E05" && !options.firmware("mz.1e05")) {
    SKIP("Missing local MZ-1E05 firmware");
  }
  if (floppy == "MZ-80FD" && !options.firmware("mz.80kfd")) {
    SKIP("Missing local MZ-80FD firmware");
  }
  emu::SettingsValues sync(factory.sync_schema());
  sync.set("model", model);
  sync.set("accelerate", accelerate);
  sync.set("floppy", floppy);
  sync.set("mz700_mode", compatibility);
  return std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
}

void run(host::Session& session, int frames) {
  const auto input = session.make_input();
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(input, {frame == frames - 1, true});
  }
}

std::string screen(host::Session& session) {
  auto* video = session.core().service<emu::MemoryDomains>()->find("VRAM");
  std::string text;
  for (int cell = 0; cell < 1000; ++cell) {
    const int code = video->peek(cell);
    if (code == 0) {
      text += ' ';
    } else if (code <= 26) {
      text += static_cast<char>('A' + code - 1);
    } else if (code >= 0x20 && code <= 0x29) {
      text += static_cast<char>('0' + code - 0x20);
    } else {
      text += code == 0x6b ? '*' : '.';
    }
    if (cell % 40 == 39) {
      text += '\n';
    }
  }
  return text;
}

void press(host::Session& session, std::string key, bool shift = false) {
  auto input = session.make_input();
  if (shift) {
    input.set_pressed(session.controller().find_button("Key SHIFT").value(), true);
    for (int frame = 0; frame < 3; ++frame) {
      session.run_frame(input);
    }
  }
  const bool control =
      key == "Play Tape" || key == "Record Tape" || key == "Stop Tape" || key == "Reset" || key == "Power";
  input.set_pressed(session.controller().find_button(control ? key : "Key " + key).value(), true);
  for (int frame = 0; frame < 6; ++frame) {
    session.run_frame(input);
  }
  run(session, 6);
}

void type(host::Session& session, std::string_view line) {
  for (char key : line) {
    if (key == '"') {
      press(session, "2", true);
    } else if (key == '*') {
      press(session, ":", true);
    } else {
      press(session, key == ' ' ? "SPACE" : std::string(1, key));
    }
  }
}

TEST_CASE("Sharp monitors accept a load command and replay it (local)", "[mz][mzboot]") {
  for (const std::string model : {"MZ-700", "MZ-700J", "MZ-80K", "MZ-80A"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      run(*session, 90);
      INFO(screen(*session));
      REQUIRE(screen(*session).find('*') != std::string::npos);
      type(*session, model == "MZ-80K" ? "LOAD" : "L"); // SP-1002 command table at &0196
      const auto state = session->save_state();
      press(*session, "CR");
      run(*session, 30);
      const auto response = screen(*session);
      INFO(response);
      REQUIRE(response.find("PLAY") != std::string::npos);
      const auto expected = session->digest();
      session->load_state(state);
      press(*session, "CR");
      run(*session, 30);
      CHECK(session->digest() == expected);
    }
  }
}

TEST_CASE("Sharp extended monitors accept M and replay a typed command (local)", "[mz][mzextended]") {
  for (const std::string model : {"MZ-1500", "MZ-800"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      run(*session, 70);
      press(*session, "M");
      run(*session, 40);
      INFO(screen(*session));
      REQUIRE(screen(*session).find("MONITOR") != std::string::npos);
      const auto state = session->save_state();
      press(*session, "L");
      CHECK(screen(*session).find("*L") != std::string::npos);
      const auto expected = session->digest();
      session->load_state(state);
      press(*session, "L");
      CHECK(session->digest() == expected);
    }
  }
}

TEST_CASE("Sharp MZ-700 switches RAM under the monitor, video and peripherals", "[mz]") {
  const auto& factory = cores::mz_factory();
  host::SessionOptions options;
  options.firmware = [](std::string_view) {
    std::vector<std::uint8_t> rom(4096);
    rom[0] = 0xc3; // JP &1200
    rom[2] = 0x12;
    return rom;
  };
  host::Session session(factory, emu::SettingsValues(factory.sync_schema()),
                        emu::SettingsValues(factory.settings_schema()), options);
  auto* domains = session.core().service<emu::MemoryDomains>();
  auto* memory = domains->main_memory();
  constexpr std::uint8_t program[] = {
      0x3e, 0x55, 0x32, 0,    0,    0x32, 0,    0xd0,          // Write through ROM and into video
      0xd3, 0xe0, 0x3a, 0,    0,    0x32, 0,    0x14,          // Read low RAM
      0xd3, 0xe2, 0x3a, 0,    0,    0x32, 1,    0x14,          // Read monitor
      0xd3, 0xe1, 0x32, 0,    0xd0, 0x32, 0,    0xe0,          // Write upper RAM
      0xd3, 0xe5, 0xd3, 0xe3, 0x3a, 0,    0xe0, 0x32, 2, 0x14, // Locked out
      0xd3, 0xe6, 0x3a, 0,    0xe0, 0x32, 3,    0x14,          // Restore RAM
      0xd3, 0xe4, 0x76};
  for (std::size_t index = 0; index < std::size(program); ++index) {
    memory->poke(0x1200 + index, program[index]);
  }
  run(session, 1);
  CHECK(memory->peek(0x1400) == 0x55);
  CHECK(memory->peek(0x1401) == 0xc3);
  CHECK(memory->peek(0x1402) == 0xff);
  CHECK(memory->peek(0x1403) == 0xc3);
  CHECK(memory->peek(0xd000) == 0xc3);
  CHECK(domains->find("System Bus")->peek(0xd000) == 0x55);
}
void insert(host::Session& session, const std::string& name) {
  const std::filesystem::path file_name(name);
  const auto path =
      kLocal / "mz/tosec/Sharp/MZ-700" / file_name.parent_path() / file_name.stem() / file_name.filename();
  if (!std::filesystem::exists(path)) {
    SKIP("Missing local cassette " << name);
  }
  auto* bay = session.core().service<emu::MediaBay>();
  for (auto& file : host::read_media_files(path, *bay, 0)) {
    session.insert_media(0, std::move(file.data), file.name, file.path);
  }
}

void load(host::Session& session, std::string_view command) {
  type(session, command);
  press(session, "CR");
  run(session, 20);
  press(session, "Play Tape");
}

TEST_CASE("MZ-700 BASIC SAVE and LOAD on the 800 and 1500 (local)", "[mz][mzrecord]") {
  for (const std::string model : {"MZ-1500", "MZ-800"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model, true, "None", true);
      insert(*session, "Applications/BASIC Interpreter 1Z-013B v1.0 (1983)(Sharp Corp).mzf");
      run(*session, 60);
      press(*session, "C");
      run(*session, 25);
      press(*session, "Play Tape");
      run(*session, 290);
      const auto command = [&](std::string_view line) {
        type(*session, line);
        press(*session, "CR");
        run(*session, 20);
      };
      command("10 PRINT 42");
      auto* bay = session->core().service<emu::MediaBay>();
      auto* tape = session->core().service<emu::TapeDeckStatus>();
      session->insert_media(0, tape->blank_tape()->image, "Blank.csw");
      command("SAVE \"T\"");
      press(*session, "Record Tape");
      run(*session, 1500);
      press(*session, "Stop Tape");
      auto saved = bay->written(0, bay->current(0).value());
      INFO(screen(*session));
      REQUIRE(saved);
      CAPTURE(saved->image.size());
      REQUIRE(saved->image.size() > 30000);
      command("NEW");
      session->insert_media(0, saved->image, "Saved.csw");
      load(*session, "LOAD");
      run(*session, 1450);
      command("RUN");
      const auto result = screen(*session);
      INFO(result);
      REQUIRE(result.find("RUN") != std::string::npos);
      CHECK(result.find("42", result.rfind("RUN")) != std::string::npos);
    }
  }
}

TEST_CASE("MZ Quick Disk writes survive switching media and restoring a state", "[mz][mzquick]") {
  for (const std::string model : {"MZ-1500", "MZ-800"}) {
    DYNAMIC_SECTION(model) {
      const auto& factory = cores::mz_factory();
      host::SessionOptions options;
      options.firmware = [](std::string_view id) {
        std::vector<std::uint8_t> rom(id == "mz.800" ? 16384 : id == "mz.1500" ? 10240 : 4096);
        constexpr std::uint8_t kProgram[] = {
            0x3e, 5, 0xd3, 0xf7, 0x3e, 0x80, 0xd3, 0xf7, // B WR5, DTR starts the motor
            0x3e, 5, 0xd3, 0xf6, 0x3e, 0x6a, 0xd3, 0xf6, // A WR5, RTS opens the write gate
            0x76};
        std::copy(std::begin(kProgram), std::end(kProgram), rom.begin());
        return rom;
      };
      emu::SettingsValues sync(factory.sync_schema());
      sync.set("model", model);
      host::Session session(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
      auto* bay = session.core().service<emu::MediaBay>();
      const auto blank = devices::write_quick_disk(devices::blank_quick_disk());
      const auto first = bay->add(1, blank, "First.qd");
      const auto second = bay->add(1, blank, "Second.qd");
      const auto clean = session.save_state();
      run(session, 4);
      const auto written = bay->written(1, first);
      REQUIRE(written);
      CHECK(written->image != blank);
      const auto dirty = session.save_state();
      bay->select(1, second);
      CHECK_FALSE(bay->written(1, second));
      CHECK(bay->written(1, first)->image == written->image);
      session.load_state(clean);
      CHECK_FALSE(bay->written(1, first));
      session.load_state(dirty);
      REQUIRE(bay->written(1, first));
      CHECK(bay->written(1, first)->image == written->image);
    }
  }
}

TEST_CASE("Sharp BASIC computes and loads Ace Racer (local)", "[mz][mzbasic]") {
  auto session = boot("MZ-700");
  insert(*session, "Applications/BASIC Interpreter 1Z-013B v1.0 (1983)(Sharp Corp).mzf");
  run(*session, 90);
  load(*session, "L");
  run(*session, 180);
  INFO(screen(*session));
  type(*session, "PRINT 6*7");
  press(*session, "CR");
  run(*session, 20);
  const auto answer = screen(*session);
  INFO(answer);
  REQUIRE(answer.find("42") != std::string::npos);
  insert(*session, "Games/Ace Racer (19xx)(-)[Req BASIC].mzf");
  load(*session, "LOAD");
  run(*session, 160);
  INFO(screen(*session));
  REQUIRE(screen(*session).find("ACE RACER") != std::string::npos);
  type(*session, "RUN");
  press(*session, "CR");
  run(*session, 140);
  const auto title = screen(*session);
  INFO(title);
  // Ace Racer draws two barriers and the bridge between them in graphic characters.
  CHECK(title.find("LOADING") == std::string::npos);
  CHECK(title.find("..        ..") != std::string::npos);
  CHECK(title.find("............") != std::string::npos);
}

TEST_CASE("Sharp Man-Hunt machine code starts (local)", "[mz][mzgame]") {
  auto session = boot("MZ-700");
  insert(*session, "Games/Man-Hunt Game (19xx)(-).mzf");
  run(*session, 90);
  load(*session, "L");
  run(*session, 180);
  const auto title = screen(*session);
  INFO(title);
  CHECK(title.find("LOADING") == std::string::npos);
  CHECK(title.find("HUNT") != std::string::npos);
}
TEST_CASE("Sharp monitor PWM and accelerated M12 give identical data (local)", "[mz][mzpwm]") {
  std::vector<std::uint8_t> image(128, 0);
  image[0] = 1; // machine code
  image[1] = 'T';
  image[2] = 13;
  image[18] = 8;
  image[21] = image[23] = 0x20; // load and execute at &2000
  image.insert(image.end(), {0xc3, 0, 0x20, 0x55, 0xaa, 0x80, 0xff, 1});
  std::vector<std::uint8_t> reference;
  for (const std::string model : {"MZ-700", "MZ-700J", "MZ-80A", "MZ-80K", "MZ-700"}) {
    const bool fast = model != "MZ-700" || reference.empty();
    CAPTURE(model);
    auto session = boot(model, fast);
    session->insert_media(0, image, "Test.m12");
    run(*session, 90);
    load(*session, model == "MZ-80K" ? "LOAD" : "L");
    // SA-1510 spends several seconds in the motor delay at &0764.
    run(*session, fast ? 360 : 1350);
    auto* memory = session->core().service<emu::MemoryDomains>()->main_memory();
    std::vector<std::uint8_t> data;
    for (int offset = 0; offset < 8; ++offset) {
      data.push_back(memory->peek(0x2000 + offset));
    }
    CAPTURE(fast);
    CAPTURE(memory->peek(0x1102), memory->peek(0x1105));
    CAPTURE(session->core().service<emu::TapeDeckStatus>()->position_seconds());
    CAPTURE(session->core().service<emu::Debuggable>()->registers()[9].value);
    INFO(screen(*session));
    REQUIRE(data == std::vector<std::uint8_t>(image.begin() + 128, image.end()));
    if (reference.empty()) {
      reference = data;
    } else {
      CHECK(data == reference);
    }
  }
}
TEST_CASE("Sharp buzzer has a gated tone and a stable audio clock", "[mz]") {
  const auto& factory = cores::mz_factory();
  for (const std::string model : {"MZ-700", "MZ-80K", "MZ-80A"}) {
    CAPTURE(model);
    host::SessionOptions options;
    options.firmware = [](std::string_view id) {
      return std::vector<std::uint8_t>(id.ends_with("cg") && id != "mz.700cg" ? 2048 : 4096, 0x76); // HALT
    };
    emu::SettingsValues sync(factory.sync_schema());
    sync.set("model", model);
    host::Session session(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
    auto* bus = session.core().service<emu::MemoryDomains>()->find("System Bus");
    bus->poke(0xe007, 0x36); // Counter 0, mode 3
    bus->poke(0xe004, 0);
    bus->poke(0xe004, 4);
    bus->poke(0xe008, 1);
    run(session, 3);
    const auto audio = session.core().audio();
    CHECK(audio.frames() >= (model == "MZ-700" ? 958 : 799));
    const auto range = std::ranges::minmax(audio.samples);
    CHECK(range.max - range.min > 1000);
    int crossings = 0;
    for (std::size_t index = 2; index < audio.samples.size(); index += 2) {
      if (audio.samples[index - 2] < 0 && audio.samples[index] >= 0) {
        ++crossings;
      }
    }
    // PAL 1.108 MHz / 1024, monochrome 2 MHz / 1024 / 2.
    const int expected = model == "MZ-700" ? 22 : 16;
    CHECK(std::abs(crossings - expected) <= 1);
    bus->poke(0xe008, 0);
    run(session, 10);
    const auto quiet = std::ranges::minmax(session.core().audio().samples);
    CHECK(quiet.max - quiet.min < 100);
  }
}
TEST_CASE("MZ-700 PPI scans SHIFT and CR on distinct strobes", "[mz][ppi8255]") {
  const auto& factory = cores::mz_factory();
  host::SessionOptions options;
  options.firmware = [](std::string_view) {
    std::vector<std::uint8_t> rom(4096);
    constexpr std::uint8_t scan[] = {0x3e, 0x8a, 0x32, 3, 0xe0, // 8255 A and lower C output, B and upper C input
                                     0x3e, 0x88, 0x32, 0, 0xe0, 0x3a, 1, 0xe0, 0x32, 0, 0x12, // row 8
                                     0x3e, 0x80, 0x32, 0, 0xe0, 0x3a, 1, 0xe0, 0x32, 1, 0x12, // row 0
                                     0xc3, 0,    0};
    std::copy(std::begin(scan), std::end(scan), rom.begin());
    return rom;
  };
  host::Session session(factory, emu::SettingsValues(factory.sync_schema()),
                        emu::SettingsValues(factory.settings_schema()), options);
  auto input = session.make_input();
  input.set_pressed(session.controller().find_button("Key SHIFT").value(), true);
  session.run_frame(input);
  auto* memory = session.core().service<emu::MemoryDomains>()->main_memory();
  CHECK(memory->peek(0x1200) == 0xfe);
  CHECK(memory->peek(0x1201) == 0xff);
  input.set_pressed(session.controller().find_button("Key SHIFT").value(), false);
  input.set_pressed(session.controller().find_button("Key CR").value(), true);
  session.run_frame(input);
  CHECK(memory->peek(0x1200) == 0xff);
  CHECK(memory->peek(0x1201) == 0xfe);
}

TEST_CASE("MZ-700 character generator shifts E from the left inside its border (local)", "[mz]") {
  auto session = boot("MZ-700");
  run(*session, 90);
  auto* video = session->core().service<emu::MemoryDomains>()->find("VRAM");
  video->poke(0, 5);
  video->poke(0x800, 0x71);
  run(*session, 2);
  const auto picture = session->core().video();
  CHECK(picture.virtual_width * 3 == picture.virtual_height * 4);
  CHECK(picture.row(42)[31] == 0xff000000);
  CHECK(picture.row(42)[33] == 0xffffffff);
  CHECK(picture.row(42)[38] == 0xff0000ff);
}

TEST_CASE("The MZ-80A exchanges its monitor with RAM, scrolls and reverses its picture by reads", "[mz]") {
  const auto& factory = cores::mz_factory();
  host::SessionOptions options;
  options.firmware = [](std::string_view id) {
    std::vector<std::uint8_t> rom(id.ends_with("cg") ? 2048 : 4096);
    if (id.ends_with("cg")) {
      std::fill_n(rom.begin() + 8, 8, std::uint8_t{0xff}); // character 1 is a block
    } else {
      rom[0] = 0xc3; // JP &1200
      rom[2] = 0x12;
    }
    return rom;
  };
  emu::SettingsValues sync(factory.sync_schema());
  sync.set("model", "MZ-80A");
  host::Session session(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
  auto* domains = session.core().service<emu::MemoryDomains>();
  auto* memory = domains->main_memory();
  auto* bus = domains->find("System Bus");
  constexpr std::uint8_t program[] = {0x3e, 0xaa, 0x32, 0,    0xc0,       // LD A,&AA / LD (&C000),A
                                      0x3a, 0x0c, 0xe0,                   // exchange
                                      0x3a, 0,    0,    0x32, 0,    0x14, // the RAM at 0
                                      0x3a, 0,    0xc0, 0x32, 1,    0x14, // the monitor at C000
                                      0x3e, 0x77, 0x32, 1,    0,    0x32,
                                      2,    0xc0,                         // the RAM takes a write, the monitor doesn't
                                      0x3a, 0x10, 0xe0,                   // and back
                                      0x3a, 1,    0xc0, 0x32, 2,    0x14, //
                                      0x3a, 0,    0,    0x32, 3,    0x14, //
                                      0x3a, 0xff, 0xe2,                   // the picture starts at cell 255 * 8
                                      0x3a, 0x15, 0xe0,                   // reversed
                                      0x76};
  for (std::size_t index = 0; index < std::size(program); ++index) {
    memory->poke(0x1200 + index, program[index]);
  }
  domains->find("VRAM")->poke(0, 1); // which the picture reaches in its ninth cell
  run(session, 3);
  CHECK(memory->peek(0x1400) == 0xaa);
  CHECK(memory->peek(0x1401) == 0xc3);
  CHECK(memory->peek(0x1402) == 0x77);
  CHECK(memory->peek(0x1403) == 0xc3);
  CHECK(memory->peek(0xc002) == 0);

  static_cast<void>(bus->peek(0xe014)); // looking throws no switch
  static_cast<void>(bus->peek(0xe200));
  const auto state = session.save_state();
  run(session, 1);
  const auto picture = session.core().video();
  CHECK(picture.row(42)[33] == 0xff66ff88);
  CHECK(picture.row(42)[97] == 0xff000000);
  CHECK(picture.row(42)[105] == 0xff66ff88);

  host::Session other(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
  other.load_state(state);
  run(other, 1);
  CHECK(other.core().video().row(42)[97] == 0xff000000);
}

std::optional<std::vector<std::uint8_t>> read_binary(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    return std::nullopt;
  }
  return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

std::size_t slot_of(host::Session& session, std::string_view id) {
  const auto slots = session.core().service<emu::MediaBay>()->slots();
  for (std::size_t index = 0; index < slots.size(); ++index) {
    if (slots[index].id == id) {
      return index;
    }
  }
  FAIL("no media slot " << id);
}

void put_text_field(std::vector<std::uint8_t>& block, std::size_t at, const std::string& name) {
  for (std::size_t i = 0; i < 17; ++i) {
    block[at + 1 + i] = 0x20;
  }
  for (std::size_t i = 0; i < name.size() && i < 16; ++i) {
    block[at + 1 + i] = static_cast<std::uint8_t>(name[i]);
  }
  block[at + 1 + std::min<std::size_t>(name.size(), 16)] = 0x0D;
}

// An FSMZ directory block (block 16): the reserved first entry and one or two visible files.
std::vector<std::uint8_t> fsmz_directory(bool with_new_file) {
  std::vector<std::uint8_t> block(256, 0);
  block[0] = 0x80;
  block[1] = 0x01;
  block[32] = 0x01; // machine code
  put_text_field(block, 32, "OLDFILE");
  block[32 + 18] = 0;
  block[32 + 20] = 100;
  block[32 + 30] = 48;
  if (with_new_file) {
    block[64] = 0x01;
    put_text_field(block, 64, "NEWFILE");
    block[64 + 18] = 0;
    block[64 + 20] = 123;
    block[64 + 30] = 72;
  }
  return block;
}

// A boot payload for the MZ-1E05 ROM: marks 0x3000, waits for the drive ready, restores to
// cylinder 0, writes block 16 (cylinder 0, head 1, sector 1) with the NEWFILE directory and marks
// 0x3001. The data bytes are logical FSMZ bytes: the inverted bus and disk store complement them.
std::vector<std::uint8_t> boot_payload(const std::vector<std::uint8_t>& directory) {
  constexpr std::uint16_t kOrigin = 0x2000;
  std::vector<std::uint8_t> code;
  const auto u8 = [&](std::uint8_t value) { code.push_back(value); };
  const auto le16 = [&](std::uint16_t value) {
    code.push_back(static_cast<std::uint8_t>(value & 0xff));
    code.push_back(static_cast<std::uint8_t>(value >> 8));
  };
  u8(0x3e); // LD A,&A5; LD (&3000),A
  u8(0xa5);
  u8(0x32);
  le16(0x3000);
  u8(0x3e); // motor on, drive 0
  u8(0x84);
  u8(0xd3);
  u8(0xdc);
  u8(0x3e); // head 1: flux side 0
  u8(0xfe);
  u8(0xd3);
  u8(0xdd);
  const auto ready = code.size();
  u8(0xdb); // IN A,(D8); CPL; AND &80
  u8(0xd8);
  u8(0x2f);
  u8(0xe6);
  u8(0x80);
  u8(0x28);
  const auto jr_ready = code.size();
  u8(0);
  u8(0x3e); // restore
  u8(0x0b);
  u8(0x2f);
  u8(0xd3);
  u8(0xd8);
  const auto busy = code.size();
  u8(0xdb); // IN A,(D8); RRCA
  u8(0xd8);
  u8(0x0f);
  u8(0x30); // JR NC, busy
  const auto jr_busy = code.size();
  u8(0);
  u8(0x3e); // sector 1
  u8(0x01);
  u8(0x2f);
  u8(0xd3);
  u8(0xda);
  u8(0xaf); // track 0
  u8(0x2f);
  u8(0xd3);
  u8(0xd9);
  u8(0x3e); // write sector, single
  u8(0xa0);
  u8(0x2f);
  u8(0xd3);
  u8(0xd8);
  u8(0x21); // LD HL, directory
  const auto hl_at = code.size();
  le16(0x0000);
  u8(0x0e); // LD C,DB; LD B,0
  u8(0xdb);
  u8(0x06);
  u8(0x00);
  const auto data_loop = code.size();
  u8(0xdb); // busy and DRQ
  u8(0xd8);
  u8(0x2f);
  u8(0xe6);
  u8(0x03);
  u8(0xfe);
  u8(0x03);
  u8(0x20);
  const auto jr_wait = code.size();
  u8(0);
  u8(0xed); // OUTI
  u8(0xa3);
  u8(0xc2); // JP NZ, data_loop
  le16(static_cast<std::uint16_t>(kOrigin + data_loop));
  const auto done = code.size();
  u8(0xdb); // wait BUSY clear
  u8(0xd8);
  u8(0xe6);
  u8(0x01);
  u8(0x28);
  const auto jr_done = code.size();
  u8(0);
  u8(0xaf); // motor off
  u8(0xd3);
  u8(0xdc);
  u8(0x3e); // LD A,&5A; LD (&3001),A
  u8(0x5a);
  u8(0x32);
  le16(0x3001);
  u8(0x18); // JR $
  u8(0xfe);
  const auto jump_patch = [&](std::size_t at, std::size_t target) {
    code[at] = static_cast<std::uint8_t>(static_cast<int>(target) - static_cast<int>(at + 1));
  };
  jump_patch(jr_ready, ready);
  jump_patch(jr_busy, busy);
  jump_patch(jr_wait, data_loop);
  jump_patch(jr_done, done);
  const auto data_address = static_cast<std::uint16_t>(kOrigin + code.size());
  code[hl_at] = static_cast<std::uint8_t>(data_address & 0xff);
  code[hl_at + 1] = static_cast<std::uint8_t>(data_address >> 8);
  code.insert(code.end(), directory.begin(), directory.end());
  return code;
}

std::vector<std::uint8_t> fsmz_test_disk() {
  constexpr int kCylinders = 40;
  constexpr int kSectors = 16;
  constexpr int kSectorSize = 256;
  std::vector<std::uint8_t> logical(static_cast<std::size_t>(kCylinders * 2 * kSectors * kSectorSize), 0);
  const auto set_block = [&](int block, const std::vector<std::uint8_t>& data) {
    const int logical_track = block >> 4;
    const int cylinder = logical_track >> 1;
    const int head = logical_track & 1;
    const int sector = (block & 15) + 1;
    const auto at = static_cast<std::size_t>(((cylinder * 2 + head) * kSectors + (sector - 1)) * kSectorSize);
    std::copy_n(data.begin(), std::min<std::size_t>(data.size(), kSectorSize),
                logical.begin() + static_cast<std::ptrdiff_t>(at));
  };
  const auto dir = fsmz_directory(true);
  const auto payload = boot_payload(dir);
  std::vector<std::uint8_t> boot(256, 0);
  boot[0] = 0x03;
  std::memcpy(boot.data() + 1, "IPLPRO", 6);
  std::memcpy(boot.data() + 7, "TESTBOOT", 8);
  boot[15] = 0x0D;
  boot[20] = static_cast<std::uint8_t>(payload.size() & 0xff);
  boot[21] = static_cast<std::uint8_t>(payload.size() >> 8);
  boot[22] = 0x00;
  boot[23] = 0x20; // fstrt
  boot[24] = 0x00;
  boot[25] = 0x20; // fexec
  boot[30] = 32;   // first block
  set_block(0, boot);
  std::vector<std::uint8_t> dinfo(256, 0);
  dinfo[0] = 0;
  dinfo[1] = 48; // farea
  dinfo[2] = 40;
  dinfo[4] = 0x5f;
  dinfo[5] = 0x04;
  set_block(15, dinfo);
  set_block(16, fsmz_directory(false));
  for (std::size_t i = 0; i < payload.size(); i += kSectorSize) {
    std::vector<std::uint8_t> data(256, 0);
    std::copy_n(payload.begin() + static_cast<std::ptrdiff_t>(i),
                std::min<std::size_t>(kSectorSize, payload.size() - i), data.begin());
    set_block(32 + static_cast<int>(i / kSectorSize), data);
  }
  devices::FluxDisk disk;
  for (int cylinder = 0; cylinder < kCylinders; ++cylinder) {
    for (int head = 0; head < 2; ++head) {
      std::vector<devices::TrackSector> sectors;
      for (int s = 0; s < kSectors; ++s) {
        const auto at = static_cast<std::size_t>(((cylinder * 2 + head) * kSectors + s) * kSectorSize);
        devices::TrackSector ts;
        ts.c = static_cast<std::uint8_t>(cylinder);
        ts.h = static_cast<std::uint8_t>(head);
        ts.r = static_cast<std::uint8_t>(s + 1);
        ts.n = 1;
        ts.data.resize(kSectorSize);
        for (int i = 0; i < kSectorSize; ++i) {
          ts.data[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(~logical[at + static_cast<std::size_t>(i)]);
        }
        sectors.push_back(std::move(ts));
      }
      disk.set_track(cylinder, head ^ 1, devices::mfm_format::build_standard_track(sectors, 78));
    }
  }
  return devices::edsk_from_flux(disk);
}


std::vector<std::uint8_t> mz1e05_format_stream(const std::vector<std::uint8_t>& logical_directory) {
  std::vector<std::uint8_t> stream;
  const auto append = [&](int count, std::uint8_t value) {
    stream.insert(stream.end(), static_cast<std::size_t>(count), value);
  };
  append(80, 0x4E);
  append(12, 0x00);
  append(3, 0xF6);
  stream.push_back(0xFC);
  append(50, 0x4E);
  for (int r = 1; r <= 16; ++r) {
    append(12, 0x00);
    append(3, 0xF5);
    stream.push_back(0xFE);
    stream.push_back(0);
    stream.push_back(1);
    stream.push_back(static_cast<std::uint8_t>(r));
    stream.push_back(1);
    stream.push_back(0xF7); // ID CRC
    append(22, 0x4E);
    append(12, 0x00);
    append(3, 0xF5);
    stream.push_back(0xFB);
    for (int i = 0; i < 256; ++i) {
      const std::uint8_t logical = r == 1 ? logical_directory[static_cast<std::size_t>(i)] : 0;
      stream.push_back(static_cast<std::uint8_t>(~logical)); // the inverted-bus disk's bytes
    }
    stream.push_back(0xF7); // data CRC
    append(24, 0x4E);
  }
  append(46, 0x4E);
  return stream;
}

std::shared_ptr<const devices::MfmTrack> build_mz1e05_track(const std::vector<std::uint8_t>& disk_data) {
  devices::MfmTrackWriter writer;
  const auto crc_bytes = [&](std::uint16_t crc) {
    writer.write_byte(static_cast<std::uint8_t>(crc >> 8));
    writer.write_byte(static_cast<std::uint8_t>(crc));
  };
  writer.write_bytes(0x4E, 80);
  writer.write_bytes(0x00, 12);
  writer.write_sync_c2();
  writer.write_sync_c2();
  writer.write_sync_c2();
  writer.write_byte(0xFC);
  writer.write_bytes(0x4E, 50);
  for (int r = 1; r <= 16; ++r) {
    writer.write_bytes(0x00, 12);
    for (int i = 0; i < 3; ++i) {
      writer.write_sync_a1();
    }
    writer.write_byte(0xFE);
    for (const std::uint8_t b : {std::uint8_t{0}, std::uint8_t{1}, static_cast<std::uint8_t>(r), std::uint8_t{1}}) {
      writer.write_byte(b);
    }
    crc_bytes(devices::mfm_format::id_field_crc(0, 1, static_cast<std::uint8_t>(r), 1));
    writer.write_bytes(0x4E, 22);
    writer.write_bytes(0x00, 12);
    for (int i = 0; i < 3; ++i) {
      writer.write_sync_a1();
    }
    writer.write_byte(0xFB);
    auto crc = devices::crc16::kInit;
    for (int i = 0; i < 3; ++i) {
      crc = devices::crc16::update(crc, 0xA1);
    }
    crc = devices::crc16::update(crc, 0xFB);
    for (int i = 0; i < 256; ++i) {
      const std::uint8_t b = disk_data[static_cast<std::size_t>((r - 1) * 256 + i)];
      writer.write_byte(b);
      crc = devices::crc16::update(crc, b);
    }
    crc_bytes(crc);
    writer.write_bytes(0x4E, 24);
  }
  writer.write_bytes(0x4E, 46);
  return writer.build();
}

std::vector<std::uint8_t> format_payload(const std::vector<std::uint8_t>& cpu_stream) {
  constexpr std::uint16_t kOrigin = 0x2000;
  std::vector<std::uint8_t> code;
  const auto u8 = [&](std::uint8_t value) { code.push_back(value); };
  const auto le16 = [&](std::uint16_t value) {
    code.push_back(static_cast<std::uint8_t>(value & 0xff));
    code.push_back(static_cast<std::uint8_t>(value >> 8));
  };
  u8(0x3e);
  u8(0xa5);
  u8(0x32);
  le16(0x4000);
  u8(0x3e); // motor on, drive 0
  u8(0x84);
  u8(0xd3);
  u8(0xdc);
  u8(0x3e); // head 1: flux side 0
  u8(0xfe);
  u8(0xd3);
  u8(0xdd);
  const auto ready = code.size();
  u8(0xdb);
  u8(0xd8);
  u8(0x2f);
  u8(0xe6);
  u8(0x80);
  u8(0x28);
  const auto jr_ready = code.size();
  u8(0);
  u8(0x3e); // restore
  u8(0x0b);
  u8(0x2f);
  u8(0xd3);
  u8(0xd8);
  const auto busy = code.size();
  u8(0xdb);
  u8(0xd8);
  u8(0x0f);
  u8(0x30);
  const auto jr_busy = code.size();
  u8(0);
  u8(0x3e); // write track
  u8(0xf4);
  u8(0x2f);
  u8(0xd3);
  u8(0xd8);
  u8(0x21);
  const auto hl_at = code.size();
  le16(0x0000);
  u8(0x16); // 22 x 256 bytes
  u8(22);
  u8(0x0e);
  u8(0xdb);
  const auto outer = code.size();
  u8(0x06);
  u8(0x00);
  const auto inner = code.size();
  u8(0xdb);
  u8(0xd8);
  u8(0x2f);
  u8(0xe6);
  u8(0x03);
  u8(0xfe);
  u8(0x03);
  u8(0x20);
  const auto jr_wait = code.size();
  u8(0);
  u8(0xed);
  u8(0xa3);
  u8(0xc2);
  le16(static_cast<std::uint16_t>(kOrigin + inner));
  u8(0x15);                                              // DEC D
  u8(0xc2);
  le16(static_cast<std::uint16_t>(kOrigin + outer));
  const auto done = code.size();
  u8(0xdb);
  u8(0xd8);
  u8(0xe6);
  u8(0x01);
  u8(0x28);
  const auto jr_done = code.size();
  u8(0);
  u8(0xaf); // motor off
  u8(0xd3);
  u8(0xdc);
  u8(0x3e);
  u8(0x5a);
  u8(0x32);
  le16(0x4001);
  u8(0x18);
  u8(0xfe);
  const auto jump_patch = [&](std::size_t at, std::size_t target) {
    code[at] = static_cast<std::uint8_t>(static_cast<int>(target) - static_cast<int>(at + 1));
  };
  jump_patch(jr_ready, ready);
  jump_patch(jr_busy, busy);
  jump_patch(jr_wait, inner);
  jump_patch(jr_done, done);
  const auto data_address = static_cast<std::uint16_t>(kOrigin + code.size());
  code[hl_at] = static_cast<std::uint8_t>(data_address & 0xff);
  code[hl_at + 1] = static_cast<std::uint8_t>(data_address >> 8);
  code.insert(code.end(), cpu_stream.begin(), cpu_stream.end());
  return code;
}

std::vector<std::uint8_t> fsmz_format_test_disk() {
  constexpr int kCylinders = 40;
  constexpr int kSectors = 16;
  constexpr int kSectorSize = 256;
  const auto dir = fsmz_directory(true);
  const auto stream = mz1e05_format_stream(dir);
  std::vector<std::uint8_t> cpu_stream(stream.size());
  for (std::size_t i = 0; i < stream.size(); ++i) {
    cpu_stream[i] = static_cast<std::uint8_t>(~stream[i]);
  }
  const auto payload = format_payload(cpu_stream);
  std::vector<std::uint8_t> logical(static_cast<std::size_t>(kCylinders * 2 * kSectors * kSectorSize), 0);
  const auto set_block = [&](int block, const std::vector<std::uint8_t>& data) {
    const int logical_track = block >> 4;
    const int cylinder = logical_track >> 1;
    const int head = logical_track & 1;
    const int sector = (block & 15) + 1;
    const auto at = static_cast<std::size_t>(((cylinder * 2 + head) * kSectors + (sector - 1)) * kSectorSize);
    std::copy_n(data.begin(), std::min<std::size_t>(data.size(), kSectorSize),
                logical.begin() + static_cast<std::ptrdiff_t>(at));
  };
  std::vector<std::uint8_t> boot(256, 0);
  boot[0] = 0x03;
  std::memcpy(boot.data() + 1, "IPLPRO", 6);
  std::memcpy(boot.data() + 7, "TESTBOOT", 8);
  boot[15] = 0x0D;
  boot[20] = static_cast<std::uint8_t>(payload.size() & 0xff);
  boot[21] = static_cast<std::uint8_t>(payload.size() >> 8);
  boot[22] = 0x00;
  boot[23] = 0x20;
  boot[24] = 0x00;
  boot[25] = 0x20;
  boot[30] = 32;
  set_block(0, boot);
  std::vector<std::uint8_t> dinfo(256, 0);
  dinfo[1] = 48;
  dinfo[2] = 40;
  dinfo[4] = 0x5f;
  dinfo[5] = 0x04;
  set_block(15, dinfo);
  set_block(16, fsmz_directory(false));
  for (std::size_t i = 0; i < payload.size(); i += kSectorSize) {
    std::vector<std::uint8_t> data(256, 0);
    std::copy_n(payload.begin() + static_cast<std::ptrdiff_t>(i),
                std::min<std::size_t>(kSectorSize, payload.size() - i), data.begin());
    set_block(32 + static_cast<int>(i / kSectorSize), data);
  }
  devices::FluxDisk disk;
  for (int cylinder = 0; cylinder < kCylinders; ++cylinder) {
    for (int head = 0; head < 2; ++head) {
      if (cylinder == 0 && head == 1) {
        disk.set_track(0, 0, build_mz1e05_track(std::vector<std::uint8_t>(16 * 256, 0xff)));
        continue;
      }
      std::vector<devices::TrackSector> sectors;
      for (int s = 0; s < kSectors; ++s) {
        const auto at = static_cast<std::size_t>(((cylinder * 2 + head) * kSectors + s) * kSectorSize);
        devices::TrackSector ts;
        ts.c = static_cast<std::uint8_t>(cylinder);
        ts.h = static_cast<std::uint8_t>(head);
        ts.r = static_cast<std::uint8_t>(s + 1);
        ts.n = 1;
        ts.data.resize(kSectorSize);
        for (int i = 0; i < kSectorSize; ++i) {
          ts.data[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(~logical[at + static_cast<std::size_t>(i)]);
        }
        sectors.push_back(std::move(ts));
      }
      disk.set_track(cylinder, head ^ 1, devices::mfm_format::build_standard_track(sectors, 78));
    }
  }
  return devices::edsk_from_flux(disk);
}

TEST_CASE("MZ-1E05: disk-info catalogues a real FSMZ disk (local)", "[mz][mzdisk][local]") {
  const auto image = read_binary(kLocal / "mz/unicard/unicard_mz-800_sd-sample_v2/DSK/BASIC_2Z046_with_DEMO.DSK");
  if (!image) {
    SKIP("Missing local MZ-800 BASIC disk");
  }
  const auto disk = devices::load_disk_image(*image);
  const auto report = devices::analyse_disk(disk);
  CHECK(report.filesystem == "FSMZ");
  CHECK(report.cylinders == 40);
  CHECK(report.sides == 2);
  CHECK(report.free_bytes > 0);
  const auto has_file = [&](const std::string& name) {
    return std::ranges::any_of(report.files, [&](const auto& file) { return file.name == name; });
  };
  for (const char* name : {"FDCOPY", "TRANS", "AUTO RUN", "OPENING 800", "OPENING DATA"}) {
    INFO(name);
    CHECK(has_file(name));
  }
  auto session = boot("MZ-700", true, "MZ-1E05");
  const auto slot = slot_of(*session, "drive_0");
  session->insert_media(slot, *image, "BASIC_2Z046_with_DEMO.DSK");
  auto* info = session->core().service<emu::DiskInfo>();
  REQUIRE(info != nullptr);
  const auto core_report = info->disk_report(0);
  REQUIRE(core_report.has_value());
  CHECK(core_report->filesystem == "FSMZ");
  CHECK(core_report->files.size() == 5);
}

TEST_CASE("MZ-1E05: the ROM loads the boot file from the real Disk BASIC disk (local)", "[mz][mzdisk][local]") {
  const auto image = read_binary(kLocal / "mz/unicard/unicard_mz-800_sd-sample_v2/DSK/BASIC_2Z046_with_DEMO.DSK");
  if (!image) {
    SKIP("Missing local MZ-800 BASIC disk");
  }
  auto session = boot("MZ-700", true, "MZ-1E05");
  const auto slot = slot_of(*session, "drive_0");
  session->insert_media(slot, *image, "BASIC_2Z046_with_DEMO.DSK");
  auto* activity = session->core().service<emu::DriveActivity>();
  auto* light = session->core().service<emu::DriveLight>();
  REQUIRE(activity != nullptr);
  REQUIRE(light != nullptr);
  CHECK(activity->drives().size() == 2);
  CHECK(activity->drives()[0].kind == "5.25inch");
  CHECK(activity->drives()[0].disk);
  run(*session, 40);
  type(*session, "F");
  press(*session, "CR");
  bool saw_motor = false;
  bool saw_light = false;
  bool saw_loading = false;
  std::uint64_t steps = 0;
  for (int frame = 0; frame < 420; ++frame) {
    run(*session, 1);
    saw_motor = saw_motor || activity->drives()[0].motor;
    saw_light = saw_light || light->light_on();
    steps = std::max(steps, activity->drives()[0].steps);
    saw_loading = saw_loading || screen(*session).find("IPL IS LOADING MZ.2Z046") != std::string::npos;
  }
  INFO(screen(*session));
  CHECK(saw_motor);
  CHECK(saw_light);
  CHECK(steps > 0);
  CHECK(saw_loading);
}

TEST_CASE("MZ-1E05: boots a written FSMZ disk, writes a sector, and comes out through write-back",
          "[mz][mzdisk]") {
  auto session = boot("MZ-700", true, "MZ-1E05");
  const auto slot = slot_of(*session, "drive_0");
  session->insert_media(slot, fsmz_test_disk(), "test.dsk");
  auto* memory = session->core().service<emu::MemoryDomains>();
  run(*session, 40);
  type(*session, "F");
  press(*session, "CR");
  for (int frame = 0; frame < 600; ++frame) {
    run(*session, 1);
    if (memory->main_memory()->peek(0x3001) == 0x5a) {
      break;
    }
  }
  INFO(screen(*session));
  CHECK(memory->main_memory()->peek(0x3000) == 0xa5);
  CHECK(memory->main_memory()->peek(0x3001) == 0x5a);

  const auto written = session->written_media();
  REQUIRE(written.size() == 1);
  CHECK(written[0].extension == "dsk");
  const auto changed = devices::load_disk_image(written[0].image);
  const auto report = devices::analyse_disk(changed);
  CHECK(report.filesystem == "FSMZ");
  const auto file = std::ranges::find_if(report.files, [](const auto& f) { return f.name == "NEWFILE"; });
  REQUIRE(file != report.files.end());
  CHECK(file->size == 123);

  // The write also comes back from a savestate and through the disk info report after a reset.
  const auto state = session->save_state();
  auto fresh = boot("MZ-700", true, "MZ-1E05");
  fresh->insert_media(slot_of(*fresh, "drive_0"), fsmz_test_disk(), "test.dsk");
  fresh->load_state(state);
  const auto restored = fresh->core().service<emu::DiskInfo>()->disk_report(0);
  REQUIRE(restored.has_value());
  const auto restored_file =
      std::ranges::find_if(restored->files, [](const auto& f) { return f.name == "NEWFILE"; });
  CHECK(restored_file != restored->files.end());

  press(*session, "Reset");
  run(*session, 20);
  const auto after_reset = session->core().service<emu::DiskInfo>()->disk_report(0);
  REQUIRE(after_reset.has_value());
  CHECK(std::ranges::any_of(after_reset->files, [](const auto& f) { return f.name == "NEWFILE"; }));
}

TEST_CASE("MZ-700 with the MZ-1E05 replays deterministically through disk writes", "[mz][mzdisk]") {
  auto make = [] {
    auto session = boot("MZ-700", true, "MZ-1E05");
    session->insert_media(slot_of(*session, "drive_0"), fsmz_test_disk(), "test.dsk");
    run(*session, 40);
    type(*session, "F");
    press(*session, "CR");
    return session;
  };
  auto a = make();
  run(*a, 150);
  const auto saved = a->save_state();
  run(*a, 250);
  const auto expected = a->digest();
  auto b = make();
  run(*b, 150);
  b->load_state(saved);
  run(*b, 250);
  CHECK(b->digest() == expected);
}

devices::FluxDisk mrs_test_disk() {
  constexpr int kCylinders = 5;
  std::vector<std::uint8_t> fat(3 * 512, 0);
  fat[36] = 0xFA;
  fat[37] = 0xFA;
  for (int block = 38; block <= 44; ++block) {
    fat[static_cast<std::size_t>(block)] = 0xFD;
  }
  for (int i = 0; i < 36; ++i) {
    fat[static_cast<std::size_t>(i)] = 0xFF;
  }
  fat[45] = 1;
  fat[46] = 1;
  std::vector<std::uint8_t> dir(6 * 512, 0);
  const char* name = "TESTFILE";
  for (int i = 0; i < 8; ++i) {
    dir[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(name[i]);
  }
  dir[8] = 'M';
  dir[9] = 'R';
  dir[10] = 'S';
  dir[11] = 1;   // file_id
  dir[12] = 0;
  dir[13] = 0;
  dir[14] = 2;   // two 512-byte blocks
  dir[15] = 0;
  for (auto& b : fat) {
    b = static_cast<std::uint8_t>(~b);
  }
  for (auto& b : dir) {
    b = static_cast<std::uint8_t>(~b);
  }
  devices::FluxDisk disk;
  for (int cylinder = 0; cylinder < kCylinders; ++cylinder) {
    for (int side = 0; side < 2; ++side) {
      const bool boot = cylinder == 0 && side == 1;
      const int count = boot ? 16 : 9;
      const int size = boot ? 256 : 512;
      std::vector<devices::TrackSector> sectors;
      for (int s = 0; s < count; ++s) {
        devices::TrackSector ts;
        ts.c = static_cast<std::uint8_t>(cylinder);
        ts.h = static_cast<std::uint8_t>(side);
        ts.r = static_cast<std::uint8_t>(s + 1);
        ts.n = boot ? 1 : 2;
        ts.data.assign(static_cast<std::size_t>(size), 0xE5);
        if (cylinder == 2 && side == 0) {
          const int logical_sector = s + 1;
          if (logical_sector <= 3) {
            std::copy_n(fat.begin() + (logical_sector - 1) * 512, 512, ts.data.begin());
          } else {
            std::copy_n(dir.begin() + (logical_sector - 4) * 512, 512, ts.data.begin());
          }
        }
        sectors.push_back(std::move(ts));
      }
      disk.set_track(cylinder, side, devices::mfm_format::build_standard_track(sectors, 78));
    }
  }
  return disk;
}

TEST_CASE("MRS catalogues through disk-info", "[mz][mzdisk]") {
  const auto report = devices::analyse_disk(mrs_test_disk());
  CHECK(report.filesystem == "MRS");
  CHECK(report.free_bytes > 0);
  REQUIRE(report.files.size() == 1);
  CHECK(report.files[0].name == "TESTFILE.MRS");
  CHECK(report.files[0].size == 1024);
}

TEST_CASE("MZ CP/M disks catalogue through disk-info (local)", "[mz][mzdisk][local]") {
  struct Case {
    const char* file;
    const char* filesystem;
    const char* sample;
  };
  for (const auto& c : {Case{"CPMv41 Prg CPM.dsk", "MZ CP/M (SD)", "NC.COM"},
                        Case{"Martin144.dsk", "MZ CP/M (HD)", "TURBO.COM"}}) {
    CAPTURE(c.file);
    const auto image = read_binary(kLocal / "mz/unicard/unicard_mz-800_sd-sample_v2/DSK" / c.file);
    if (!image) {
      SKIP("Missing local MZ-800 CP/M disk");
    }
    const auto report = devices::analyse_disk(devices::load_disk_image(*image));
    CHECK(report.filesystem == c.filesystem);
    CHECK(report.free_bytes > 0);
    CHECK(std::ranges::any_of(report.files, [&](const auto& f) { return f.name == c.sample; }));
  }
}

TEST_CASE("MZ-80FD: the MZ-80K boots a 128-byte FM sector disk through its ROM", "[mz][mzdisk]") {
  auto session = boot("MZ-80K", true, "MZ-80FD");
  std::vector<std::uint8_t> raw(35u * 2u * 16u * 128u, 0xe5);
  // A boot file on track 0, side 0, sectors 1..14, loaded at &9800: it must start with a JP.
  const std::vector<std::uint8_t> payload{0xc3, 0x05, 0x98, 0x00, 0x00, 0x3e, 0x5a, 0x32, 0x00, 0x30, 0x18, 0xfe};
  std::copy(payload.begin(), payload.end(), raw.begin());
  const auto slot = slot_of(*session, "drive_0");
  session->insert_media(slot, raw, "boot.dsk");
  auto* activity = session->core().service<emu::DriveActivity>();
  REQUIRE(activity != nullptr);
  CHECK(activity->drives().size() == 2);
  CHECK(activity->drives()[0].kind == "5.25inch");
  CHECK(activity->drives()[0].disk);
  auto* info = session->core().service<emu::DiskInfo>();
  REQUIRE(info != nullptr);
  const auto report = info->disk_report(0);
  REQUIRE(report.has_value());
  CHECK(report->cylinders == 35);
  CHECK(report->sides == 2);
  CHECK(report->layout == "16 sectors of 128 bytes");
  run(*session, 90);
  type(*session, "FD");
  press(*session, "CR");
  run(*session, 30);
  INFO(screen(*session));
  REQUIRE(screen(*session).find("BOOT DRIVE") != std::string::npos);
  type(*session, "1");
  press(*session, "CR");
  run(*session, 80);
  auto* memory = session->core().service<emu::MemoryDomains>()->main_memory();
  CHECK(memory->peek(0x3000) == 0x5a);
  CHECK(activity->drives()[0].motor);
}

TEST_CASE("MZ-1E05: formats a track with Write Track and writes an FSMZ directory", "[mz][mzdisk]") {
  auto session = boot("MZ-700", true, "MZ-1E05");
  const auto slot = slot_of(*session, "drive_0");
  session->insert_media(slot, fsmz_format_test_disk(), "test.dsk");
  auto* memory = session->core().service<emu::MemoryDomains>();
  run(*session, 40);
  type(*session, "F");
  press(*session, "CR");
  for (int frame = 0; frame < 900; ++frame) {
    run(*session, 1);
    if (memory->main_memory()->peek(0x4001) == 0x5a) {
      break;
    }
  }
  INFO(screen(*session));
  CHECK(memory->main_memory()->peek(0x4000) == 0xa5);
  CHECK(memory->main_memory()->peek(0x4001) == 0x5a);
  const auto written = session->written_media();
  REQUIRE(written.size() == 1);
  const auto changed = devices::load_disk_image(written[0].image);
  const auto report = devices::analyse_disk(changed);
  CHECK(report.filesystem == "FSMZ");
  const auto file = std::ranges::find_if(report.files, [](const auto& f) { return f.name == "NEWFILE"; });
  REQUIRE(file != report.files.end());
  CHECK(file->size == 123);
}
} // namespace
