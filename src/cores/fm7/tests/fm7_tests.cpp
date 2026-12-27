// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/fm7/fm7.h"
#include "cores/fm7/video.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>

namespace {
using namespace vitrine;
constexpr const char* kModels[] = {"fm7", "fmnew7", "fm77av", "fm8"};
const auto kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

std::unique_ptr<host::Session> boot(const std::string& model, bool dos = false) {
  const auto& factory = cores::fm7_factory();
  static host::FirmwareManager manager(kLocal / "firmware", {});
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  const auto check = [&](const char* id) {
    if (!options.firmware(std::string("fm7.") + id)) {
      SKIP("Missing local firmware for " << id);
    }
  };
  check(model == "fm8" ? "sub8" : "subsys_c");
  check(model == "fm8" ? "basic10" : model == "fm7" ? "basic300" : "basic302");
  if (model == "fm77av") {
    for (auto id : {"initiate", "subsys_a", "subsys_b", "subsyscg"}) {
      check(id);
    }
  } else {
    check(model == "fm8" ? "bas8" : dos ? "boot_dos" : "boot_bas");
  }
  emu::SettingsValues sync(factory.sync_schema());
  sync.set("model", model);
  sync.set("boot", std::string(dos ? "dos" : "basic"));
  return std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
}

void run(host::Session& session, int frames) {
  const auto input = session.make_input();
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(input, {frame == frames - 1, true});
  }
}

// The type C monitor keeps 25 rows of 40 characters at C000. Verify
// the response on its own line, not the copy of the command.
std::string screen(host::Session& session) {
  auto* console = session.core().service<emu::MemoryDomains>()->find("Console");
  std::string text;
  for (int index = 0; index < 1000; ++index) {
    const auto value = console->peek(index);
    text += value >= 32 && value < 127 ? static_cast<char>(value) : ' ';
    if (index % 40 == 39) {
      text += '\n';
    }
  }
  return text;
}

void press(host::Session& session, const std::string& key, bool shift = false) {
  auto input = session.make_input();
  const auto& controller = session.controller();
  input.set_pressed(controller.find_button("Key SHIFT").value(), shift);
  input.set_pressed(controller.find_button(key == "Record Tape" ? key : "Key " + key).value(), true);
  session.run_frame(input, {false, true});
  run(session, 3);
}

void command(host::Session& session, std::string_view text) {
  for (char key : text) {
    constexpr std::string_view kShifted = "\"*()";
    constexpr std::string_view kLegends = "2:89";
    const auto pos = kShifted.find(key);
    if (pos != std::string_view::npos) {
      press(session, std::string(1, kLegends[pos]), true);
    } else {
      press(session, key == ' ' ? "SPACE" : std::string(1, key));
    }
  }
  press(session, "RETURN");
  run(session, 12);
}

void ready(host::Session& session) {
  run(session, 280);
  REQUIRE(screen(session).find("Ready") != std::string::npos);
  press(session, "CAPS");
}

void replay(host::Session& session) {
  const auto state = session.save_state();
  run(session, 5);
  const auto expected = session.digest();
  session.load_state(state);
  run(session, 5);
  CHECK(session.digest() == expected);
}

std::vector<std::uint8_t> local_file(std::string_view filename) {
  const auto root = kLocal / "fm7/tosec/Fujitsu/FM-7";
  if (std::filesystem::exists(root)) {
    for (const auto& entry : std::filesystem::recursive_directory_iterator(root)) {
      if (entry.path().filename() == filename) {
        std::ifstream file(entry.path(), std::ios::binary);
        return {std::istreambuf_iterator<char>(file), {}};
      }
    }
  }
  SKIP("Missing local " << filename);
}

TEST_CASE("F-BASIC types, draws and replays on each model (local)", "[fm7][fm7basic]") {
  for (const std::string model : kModels) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      ready(*session);
      auto* keys = session->core().service<emu::OnScreenKeyboard>();
      CHECK(keys->lit_keys() == std::vector<std::string>{"Key CAPS"});
      command(*session, "PRINT 6*7");
      INFO(screen(*session));
      REQUIRE(screen(*session).find("\n 42 ") != std::string::npos);
      replay(*session);
      command(*session, "LINE(10,190)-(530,150),PSET,2");
      command(*session, "PSET(310,180)");
      run(*session, 10);
      auto* ram = session->core().service<emu::MemoryDomains>()->find("VRAM");
      constexpr int kRed = cores::fm7::Video::kPlane;
      CHECK((ram->peek(kRed + 190 * 80 + 1) & 0x20) != 0);
      CHECK((ram->peek(180 * 80 + 38) & 2) != 0);
    }
  }
}

TEST_CASE("FM-7 cassette SAVE survives CSW export (local)", "[fm7][fm7record]") {
  for (const std::string model : kModels) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      ready(*session);
      auto* tape = session->core().service<emu::TapeDeckStatus>();
      const auto blank = tape->blank_tape();
      REQUIRE(blank);
      session->insert_media(0, blank->image, "blank.csw");
      command(*session, "10 PRINT 6*7");
      press(*session, "Record Tape");
      command(*session, "SAVE \"CAS0:X\"");
      run(*session, 720);
      INFO(screen(*session));
      REQUIRE_FALSE(tape->tape_recording());
      const auto written = session->written_media();
      REQUIRE(written.size() == 1);
      session->insert_media(0, written.front().image, "saved.csw");
      session->core().service<emu::MediaBay>()->select(0, 1);
      command(*session, "NEW");
      command(*session, "LOAD \"CAS0:X\"");
      run(*session, 850);
      command(*session, "RUN");
      INFO(screen(*session));
      CHECK(screen(*session).find("\n 42 ") != std::string::npos);
    }
  }
}

TEST_CASE("FM-7 runs Space Warp from T77 through the motor relay (local)", "[fm7][fm7tape]") {
  const std::string name = "Space Warp (1984)(Star Pack)(JP).t77";
  const auto image = local_file(name);
  for (const std::string model : kModels) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      session->insert_media(0, image, name);
      ready(*session);
      command(*session, "RUN \"CAS0:\"");
      run(*session, 2800);
      INFO(screen(*session));
      CHECK(screen(*session).find("By STAR PACK") != std::string::npos);
    }
  }
}

TEST_CASE("FM-7 loads Xevious with the DOS boot ROM and plays the PSG (local)", "[fm7][fm7game]") {
  const std::string name = "Xevious (1984)(Dempa)(JP).d77";
  auto session = boot("fm7", true);
  session->insert_media(1, local_file(name), name);
  run(*session, 130);
  replay(*session);
  bool audible = false;
  for (int frame = 135; frame < 1600; ++frame) {
    run(*session, 1);
    audible |= std::ranges::any_of(session->core().audio().samples, [](int sample) { return sample != 0; });
  }
  CHECK(audible);
  const auto video = session->core().video();
  int green = 0;
  for (int y = 0; y < video.height; ++y) {
    for (int x = 0; x < video.width; ++x) {
      green += video.row(y)[x] == 0xFF00FF00;
    }
  }
  CHECK(green > 10000);
}

TEST_CASE("F-BASIC saves on drive 1 and loads on a fresh FM-7 (local)", "[fm7][fm7disk]") {
  const std::string name = "F-BASIC V3.0L10 System Disk (1982)(Fujitsu)(JP).d77";
  const auto system = local_file(name);
  const auto start = [&](const auto& second) {
    auto session = boot("fm7");
    session->insert_media(1, system, name);
    session->insert_media(2, second, "work.d88");
    run(*session, 700);
    press(*session, "CAPS");
    command(*session, "2");
    run(*session, 65);
    command(*session, "");
    run(*session, 400);
    REQUIRE(screen(*session).find("DISK VERSION") != std::string::npos);
    return session;
  };
  auto session = start(system);
  REQUIRE(session->core().service<emu::MediaBay>()->set_write_protected(2, false));
  command(*session, "10 PRINT 6*7");
  command(*session, "SAVE \"1:TEST42\"");
  run(*session, 600);
  INFO(screen(*session));
  const auto written = session->written_media();
  REQUIRE(written.size() == 1);
  auto fresh = start(written.front().image);
  command(*fresh, "LOAD \"1:TEST42\"");
  run(*fresh, 400);
  command(*fresh, "RUN");
  INFO(screen(*fresh));
  CHECK(screen(*fresh).find("\n 42 ") != std::string::npos);
}

TEST_CASE("AV initiate ROM boots V3.3L11 from drive 0 (local)", "[fm7][fm7dos]") {
  const std::string name = "F-BASIC V3.3L11 System Disk (1985)(Fujitsu)(JP).d77";
  auto session = boot("fm77av", true);
  session->insert_media(1, local_file(name), name);
  run(*session, 900);
  press(*session, "CAPS");
  command(*session, "2");
  run(*session, 60);
  command(*session, "");
  run(*session, 400);
  command(*session, "PRINT 6*7");
  INFO(screen(*session));
  CHECK(screen(*session).find("Version 3.3 Level 11") != std::string::npos);
  CHECK(screen(*session).find("\n 42 ") != std::string::npos);
  replay(*session);
}

TEST_CASE("AV line drawing, plane masks and analogue colour weights", "[fm7][fm7video]") {
  using Video = cores::fm7::Video;
  Video video;
  video.enabled_ = true;
  video.flags_ = 0x20;      // CPU page 1, CRT page 0
  video.alu_write(0, 0x80); // PSET
  video.alu_write(1, 2);    // red
  video.alu_write(18, 255);
  video.alu_write(19, 255);
  video.alu_write(25, 9); // inclusive X endpoint
  video.alu_write(27, 0); // Y endpoint triggers the line
  CHECK(video.ram_[Video::kPlane] == 0);
  CHECK(video.ram_[Video::kPage + Video::kPlane] == 255);
  CHECK(video.ram_[Video::kPage + Video::kPlane + 1] == 0xC0);
  video.alu_write(0, 0x84); // XOR just the high nibble
  video.alu_write(2, 15);
  video.write(0, 0);
  CHECK(video.ram_[Video::kPage + Video::kPlane] == 15);
  video.mask_ = 1;
  CHECK(video.read(0, false) == 255);
  video.mask_ = 0;
  video.alu_write(0, 0);
  video.analogue_ = true;
  // Page 1's upper blue half supplies the least significant bit.
  std::fill_n(video.ram_.begin() + Video::kPage + Video::kPlane / 2, Video::kPlane / 2, std::uint8_t{255});
  video.palette(1, 1);
  video.palette(2, 5);
  video.palette(3, 10);
  video.palette(4, 15);
  for (int frame = 0; frame < 2; ++frame) {
    for (int line = 0; line < Video::kLines; ++line) {
      video.raster(line, true);
    }
  }
  const auto picture = video.view();
  CHECK(picture.row(picture.height / 2)[picture.width / 2] == 0xFFAAFF55);
}

TEST_CASE("FM-77AV reads pads and plays YM2203 operators (local)", "[fm7][fm7sound]") {
  auto session = boot("fm77av");
  ready(*session);
  auto input = session->make_input();
  input.set_pressed(session->controller().find_button("P1 Up").value(), true);
  input.set_pressed(session->controller().find_button("P2 Fire 2").value(), true);
  session->run_frame(input);
  auto* bus = session->core().service<emu::MemoryDomains>()->find("System Bus");
  constexpr int kSelect = 0xFD15, kData = 0xFD16;
  const auto select = [&](std::uint8_t reg) {
    bus->poke(kData, reg);
    bus->poke(kSelect, 3);
  };
  const auto write = [&](std::uint8_t reg, std::uint8_t value) {
    select(reg);
    bus->poke(kData, value);
    bus->poke(kSelect, 2);
  };
  write(7, 0x3F); // silence the SSG, both ports input
  select(14);
  bus->poke(kSelect, 1);
  CHECK(bus->peek(kData) == 0xFE);
  select(15);
  bus->poke(kSelect, 1);
  CHECK(bus->peek(kData) == 0xDF);
  for (int slot = 0; slot < 4; ++slot) {
    write(static_cast<std::uint8_t>(0x30 + 4 * slot), 1);    // multiplier
    write(static_cast<std::uint8_t>(0x40 + 4 * slot), 0);    // total level
    write(static_cast<std::uint8_t>(0x50 + 4 * slot), 0x1F); // attack
  }
  write(0xB0, 7); // four carriers
  write(0xA4, 0x22);
  write(0xA0, 0x69);
  write(0x28, 0xF0);
  run(*session, 4);
  const auto samples = session->core().audio().samples;
  CHECK(std::ranges::any_of(samples, [](int sample) { return sample > 500; }));
  replay(*session);
}

TEST_CASE("FM-7 main CPU starts a timed beep (local)", "[fm7][fm7beep]") {
  auto session = boot("fm7");
  ready(*session);
  auto* bus = session->core().service<emu::MemoryDomains>()->find("System Bus");
  bus->poke(0xFD03, 0x41);
  run(*session, 4);
  const auto audible = [&] {
    return std::ranges::any_of(session->core().audio().samples, [](int value) { return value > 100; });
  };
  CHECK(audible());
  run(*session, 20);
  CHECK_FALSE(audible());
}

TEST_CASE("FM-7 shares the command area only while halted", "[fm7][fm7bus]") {
  const auto& factory = cores::fm7_factory();
  host::SessionOptions options;
  options.firmware = [](std::string_view id) -> std::optional<std::vector<std::uint8_t>> {
    if (id == "fm7.kanji") {
      return std::nullopt;
    }
    const int size = id == "fm7.basic300" ? 31744 : id == "fm7.subsys_c" ? 10240 : 512;
    return std::vector<std::uint8_t>(size, 0x12); // 6809 NOP
  };
  host::Session session(factory, emu::SettingsValues(factory.sync_schema()),
                        emu::SettingsValues(factory.settings_schema()), options);
  auto* memory = session.core().service<emu::MemoryDomains>();
  auto* main = memory->find("System Bus");
  auto* sub = memory->find("Sub Bus");
  constexpr int kShared = 0xFC80, kSubShared = 0xD380, kInterface = 0xFD05;
  sub->poke(kSubShared, 0x55);
  main->poke(kShared, 0x22);
  CHECK(main->peek(kShared) == 255);
  main->poke(kInterface, 0x80);
  CHECK(main->peek(kShared) == 0x55);
  main->poke(kShared, 0x33);
  CHECK(sub->peek(kSubShared) == 0x33);
  main->poke(kInterface, 0);
  CHECK(main->peek(kShared) == 255);
  constexpr int kBasic = 0x8000, kBankSwitch = 0xFD0F;
  main->poke(kBasic, 0xAB);
  CHECK(main->peek(kBasic) == 0x12);
  main->poke(kBankSwitch, 0);
  CHECK(main->peek(kBasic) == 0xAB);
  auto* debugger = session.core().service<emu::Debuggable>();
  REQUIRE(debugger->set_register("Sub PC", 0xD800));
  auto* disassembler = session.core().service<emu::Disassembler>();
  CHECK(disassembler->disassemble(0x1D800).text.find("NOP") != std::string::npos);
  auto* keyboard = session.core().service<emu::OnScreenKeyboard>();
  for (const auto& row : keyboard->keyboard_layout()) {
    for (const auto& key : row.keys) {
      if (!key.control.empty()) {
        CHECK(session.controller().find_button(key.control).has_value());
      }
    }
  }
}
} // namespace
