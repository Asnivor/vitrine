// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/mz/mz.h"
#include "host/firmware/firmware_manager.h"
#include "host/media/media_files.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>

namespace {
using namespace vitrine;
const auto kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

std::unique_ptr<host::Session> boot(const std::string& model, bool accelerate = true) {
  const auto& factory = cores::mz_factory();
  static host::FirmwareManager manager(kLocal / "firmware", {});
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  const std::string id = model == "MZ-700"    ? "mz.700"
                         : model == "MZ-700J" ? "mz.700j"
                         : model == "MZ-80A"  ? "mz.80a"
                                              : "mz.80k";
  if (!options.firmware(id) || !options.firmware(id + "cg")) {
    SKIP("Missing local firmware for " << model);
  }
  emu::SettingsValues sync(factory.sync_schema());
  sync.set("model", model);
  sync.set("accelerate", accelerate);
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
  input.set_pressed(session.controller().find_button(key == "Play Tape" ? key : "Key " + key).value(), true);
  for (int frame = 0; frame < 6; ++frame) {
    session.run_frame(input);
  }
  run(session, 6);
}

void type(host::Session& session, std::string_view line) {
  for (char key : line) {
    if (key == '*') {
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

TEST_CASE("MZ-80A display origin wraps inside the two KiB video RAM (local)", "[mz]") {
  auto session = boot("MZ-80A");
  run(*session, 90);
  auto* domains = session->core().service<emu::MemoryDomains>();
  auto* memory = domains->main_memory();
  auto* video = domains->find("VRAM");
  memory->poke(0x117d, 0xff);
  memory->poke(0x117e, 0x07);
  video->poke(0x7ff, 0);
  video->poke(0, 5); // E begins the second cell
  run(*session, 2);
  const auto picture = session->core().video();
  CHECK(picture.row(42)[33] == 0xff000000);
  CHECK(picture.row(42)[41] == 0xff66ff88);
  CHECK(picture.row(42)[46] == 0xff000000);
}
} // namespace
