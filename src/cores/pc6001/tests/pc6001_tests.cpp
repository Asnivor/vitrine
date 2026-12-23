// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/pc6001/pc6001.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>

namespace {
using namespace vitrine;
constexpr const char* kModels[] = {"pc6001", "pc6001a", "pc6001mk2", "pc6001mk2sr", "pc6601", "pc6601sr"};

// The number of the newest BASIC on the model's menu, for those that have one.
std::string newest_basic(const std::string& model) {
  if (model.ends_with("sr")) {
    return "6";
  }
  return model == "pc6001mk2" || model == "pc6601" ? "5" : "";
}

const auto kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

std::unique_ptr<host::Session> boot(const std::string& model) {
  const auto& factory = cores::pc6001_factory();
  static host::FirmwareManager manager(kLocal / "firmware", {});
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  if (!options.firmware("pc6001.pc6601sr_d8049hc-016.bin") ||
      !options.firmware("pc6001." + model +
                        (model == "pc6601"        ? "_basicrom.66"
                         : model == "pc6601sr"    ? "_systemrom1.68"
                         : model == "pc6001mk2sr" ? "_systemrom1.64"
                         : model == "pc6001mk2" ? "_basicrom.62"
                         : model == "pc6001a"   ? "_basicrom.60a"
                                                : "_basicrom.60"))) {
    SKIP("Missing local NEC firmware");
  }
  emu::SettingsValues sync(factory.sync_schema());
  sync.set("model", model);
  return std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
}

void run(host::Session& session, int frames) {
  const auto input = session.make_input();
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(input, {frame == frames - 1, true});
  }
}

std::string screen(host::Session& session) {
  auto* domains = session.core().service<emu::MemoryDomains>();
  auto* video = domains->find("RAM");
  const auto& model = session.sync_settings().get_string("model");
  auto* ports = domains->find("I/O latches");
  const bool sr = model.ends_with("sr") && (ports->peek(0xC8) & 1) == 0;
  const bool enhanced = sr || (!newest_basic(model).empty() && (ports->peek(0xC1) & 2) == 0);
  const int base = sr ? (domains->find("I/O latches")->peek(0xC9) & 15) * 4096 : enhanced ? 0xC400 : 0xC200;
  std::string text;
  for (int index = 0; index < (enhanced ? 800 : 512); ++index) {
    const auto code = video->peek(base + index * (sr ? 2 : 1));
    text += code >= 32 && code < 127 ? static_cast<char>(code) : ' ';
  }
  return text;
}

void press(host::Session& session, std::string key, bool shift = false) {
  auto input = session.make_input();
  if (shift) {
    input.set_pressed(session.controller().find_button("Key SHIFT").value(), true);
    for (int frame = 0; frame < 3; ++frame) {
      session.run_frame(input, {false, true});
    }
  }
  const bool control =
      key == "Play Tape" || key == "Stop Tape" || key == "Record Tape" || key == "Reset" || key == "Power";
  input.set_pressed(session.controller().find_button(control ? key : "Key " + key).value(), true);
  for (int frame = 0; frame < 6; ++frame) {
    session.run_frame(input, {false, true});
  }
  run(session, 6);
}

void type(host::Session& session, std::string_view line) {
  for (char key : line) {
    if (key == '"') {
      press(session, "2", true);
    } else if (key == '$' || key == '(' || key == ')') {
      press(session, key == '$' ? "4" : key == '(' ? "8" : "9", true);
    } else if (key == '*') {
      press(session, ":", true);
    } else {
      press(session, key == ' ' ? "SPACE" : std::string(1, key));
    }
  }
}

void command(host::Session& session, std::string_view line) {
  type(session, line);
  press(session, "RETURN");
  run(session, 15);
}

// From power on to BASIC's prompt: the machine's newest BASIC, or N60 BASIC for `legacy`.
void start_basic(host::Session& session, const std::string& model, bool legacy) {
  const std::string number = legacy ? "1" : newest_basic(model);
  if (model == "pc6601sr") {
    // Its menu is of function keys: F5 is N66SR BASIC, and F4 leads to the PC-6601's menu.
    run(session, 600);
    press(session, legacy ? "F4" : "F5");
    run(session, 250);
    if (legacy) {
      press(session, number);
      run(session, 250);
    }
  } else {
    run(session, 180);
    if (!number.empty() && !newest_basic(model).empty()) {
      command(session, number);
      run(session, model == "pc6601" ? 200 : 90);
    }
  }
  // How many files, where there is a drive, and how many pages.
  command(session, "");
  run(session, 80);
  if (model == "pc6601" && !legacy) {
    command(session, "");
    run(session, 80);
  }
}

TEST_CASE("NEC BASIC reads the keyboard and replays a state (local)", "[pc6001][pc6001basic]") {
  for (const std::string model : kModels) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      start_basic(*session, model, false);
      type(*session, "PRINT 6*7");
      press(*session, "RETURN");
      run(*session, 20);
      INFO(screen(*session));
      REQUIRE(screen(*session).find("42") != std::string::npos);
      press(*session, "CAPS");
      press(*session, "KANA");
      const auto lamps = session->core().service<emu::OnScreenKeyboard>()->lit_keys();
      CHECK(lamps.size() == 2);
      const auto state = session->save_state();
      run(*session, 5);
      const auto expected = session->digest();
      session->load_state(state);
      run(*session, 5);
      CHECK(session->digest() == expected);
    }
  }
}

std::unique_ptr<host::Session> basic(const std::string& model, bool legacy = false) {
  auto session = boot(model);
  start_basic(*session, model, legacy);
  return session;
}

// BASIC asks the sub-CPU for the joystick as it waits for a line. A key that came then was once overwritten by the
// answer before the Z80 had read it, and the routine waited for it for ever.
TEST_CASE("A PC-6601 takes keys while it asks for the joystick (local)", "[pc6001][pc6001basic]") {
  auto session = boot("pc6601");
  run(*session, 200);
  press(*session, "5");
  run(*session, 60);
  press(*session, "RETURN"); // too early: BASIC is still looking at the drives
  run(*session, 60);
  press(*session, "2");
  press(*session, "RETURN");
  run(*session, 400);
  press(*session, "RETURN");
  run(*session, 80);
  command(*session, "PRINT 6*7");
  INFO(screen(*session));
  CHECK(screen(*session).find("42") != std::string::npos);
}

TEST_CASE("N60 CSAVE loads on a fresh machine", "[pc6001][pc6001record]") {
  for (const std::string model : kModels) {
    DYNAMIC_SECTION(model) {
      auto session = basic(model);
      auto* tape = session->core().service<emu::TapeDeckStatus>();
      auto blank = tape->blank_tape();
      REQUIRE(blank);
      session->insert_media(1, blank->image, "blank.csw");
      command(*session, "10 PRINT 6*7");
      press(*session, "Record Tape");
      command(*session, "CSAVE \"X\"");
      // The mkII spends a larger fraction of each line waiting for video.
      for (int frame = 0; frame < 1500 && tape->tape_recording(); ++frame) {
        session->run_frame(session->make_input(), {false, true});
      }
      REQUIRE_FALSE(tape->tape_recording());
      press(*session, "Stop Tape");
      INFO(screen(*session));
      const auto written = session->written_media();
      REQUIRE(written.size() == 1);
      REQUIRE(written.front().image.size() > 500);

      auto reader = basic(model);
      reader->insert_media(1, written.front().image, "readback.csw");
      command(*reader, "CLOAD");
      auto* playback = reader->core().service<emu::TapeDeckStatus>();
      run(*reader, 90);
      for (int frame = 0; frame < 1700 && playback->playing(); ++frame) {
        reader->run_frame(reader->make_input(), {false, true});
      }
      run(*reader, 60);
      command(*reader, "RUN");
      INFO(screen(*reader));
      CHECK(screen(*reader).find("42") != std::string::npos);
    }
  }
}
// A 2D D88 with distinct sector contents. The first sector contains
// ASCII V, the next W, so a read then write can be checked in the export.
std::vector<std::uint8_t> disk_image() {
  constexpr int kHeader = 0x2B0, kRecord = 16 + 256, kSectors = 16, kTracks = 80;
  std::vector<std::uint8_t> disk(kHeader + kTracks * kRecord * kSectors);
  const auto put = [&](int offset, int value) {
    for (int index = 0; index < 4; ++index) {
      disk[offset + index] = static_cast<std::uint8_t>(value >> (index * 8));
    }
  };
  put(0x1C, static_cast<int>(disk.size()));
  int offset = kHeader;
  for (int track = 0; track < kTracks; ++track) {
    put(0x20 + track * 4, offset);
    for (int sector = 0; sector < kSectors; ++sector) {
      disk[offset] = static_cast<std::uint8_t>(track / 2);
      disk[offset + 1] = track & 1;
      disk[offset + 2] = static_cast<std::uint8_t>(sector + 1);
      disk[offset + 3] = 1;
      disk[offset + 4] = kSectors;
      disk[offset + 15] = 1;
      std::fill_n(disk.begin() + offset + 16, 256, sector == 0 ? 'V' : 'W');
      offset += kRecord;
    }
  }
  return disk;
}

TEST_CASE("SR disk BASIC transfers a sector through the PC-80S31K", "[pc6001][pc6001disk]") {
  auto session = boot("pc6001mk2sr");
  if (session->core().service<emu::MediaBay>()->slots().size() < 4) {
    SKIP("Missing PC-80S31K firmware");
  }
  session->insert_media(2, disk_image(), "test.d88");
  run(*session, 180);
  command(*session, "6");
  run(*session, 210);
  command(*session, "PRINT DSKI$(1,0,1)");
  run(*session, 90);
  INFO(screen(*session));
  REQUIRE(screen(*session).find("VVVVVVVV") != std::string::npos);
  // N66 DSKO$ writes the sector buffer left by DSKI$.
  command(*session, "DSKO$1,0,2");
  run(*session, 120);
  INFO(screen(*session));
  const auto written = session->written_media();
  REQUIRE(written.size() == 1);
  const auto& disk = written.front().image;
  constexpr int kSecondSector = 0x2B0 + 272 + 16;
  REQUIRE(disk.size() >= kSecondSector + 256);
  CHECK(std::all_of(disk.begin() + kSecondSector, disk.begin() + kSecondSector + 256,
                    [](std::uint8_t byte) { return byte == 'V'; }));
}

TEST_CASE("SR executes the IPL sector at C003", "[pc6001][pc6001disk]") {
  auto session = boot("pc6001mk2sr");
  if (session->core().service<emu::MediaBay>()->slots().size() < 4) {
    SKIP("Missing PC-80S31K firmware");
  }
  auto image = disk_image();
  // System ROM 1 at DB23 checks IPL then calls C003. Leave a marker and halt.
  constexpr std::uint8_t kBoot[]{'I',  'P',  'L',  0xF3,             // DI
                                 0x3E, 42,   0x32, 0x00, 0xD0,       // LD A,42 / LD (D000h),A
                                 0xAF, 0xD3, 0x68, 0xD3, 0xC1,       // write bank zero, 640 pixels
                                 0xD3, 0xC8, 0xD3, 0xCE, 0xD3, 0xCF, // bitmap, row zero
                                 0x21, 0x00, 0x00, 0x06, 80,         // HL = first group, B = 80 groups
                                 0x36, 0x05, 0x23, 0x36, 0x0A, 0x23, // alternating halves of the first plane
                                 0x36, 0x00, 0x23, 0x36, 0x00, 0x23, // second plane clear
                                 0x10, 0xF2, 0x76};                  // DJNZ / HALT
  std::copy(std::begin(kBoot), std::end(kBoot), image.begin() + 0x2B0 + 16);
  session->insert_media(2, std::move(image), "boot.d88");
  run(*session, 180);
  command(*session, "6");
  run(*session, 210);
  auto* memory = session->core().service<emu::MemoryDomains>();
  CHECK(memory->find("System Bus")->peek(0xD000) == 42);
  const auto view = session->core().video();
  const auto row = view.row(40);
  REQUIRE(row.size() == 768);
  REQUIRE(row[64] != row[65]);
  for (int x = 0; x < 640; ++x) {
    const int bit = (x & 1) ^ ((x >> 2) & 1);
    REQUIRE(row[64 + x] == row[64 + bit]);
  }
}

TEST_CASE("The PC-6601's own drive reads and writes a sector", "[pc6001][pc6601disk]") {
  for (const std::string model : {"pc6601", "pc6601sr"}) {
    DYNAMIC_SECTION(model) {
      auto session = boot(model);
      session->insert_media(2, disk_image(), "test.d88");
      start_basic(*session, model, false);
      command(*session, "PRINT DSKI$(1,0,1)");
      run(*session, 90);
      INFO(screen(*session));
      REQUIRE(screen(*session).find("VVVVVVVV") != std::string::npos);
      command(*session, "DSKO$1,0,2");
      run(*session, 120);
      INFO(screen(*session));
      const auto written = session->written_media();
      REQUIRE(written.size() == 1);
      const auto& disk = written.front().image;
      constexpr int kSecondSector = 0x2B0 + 272 + 16;
      REQUIRE(disk.size() >= kSecondSector + 256);
      CHECK(std::all_of(disk.begin() + kSecondSector, disk.begin() + kSecondSector + 256,
                        [](std::uint8_t byte) { return byte == 'V'; }));
    }
  }
}

std::vector<std::uint8_t> local_file(std::string_view name) {
  const auto root = kLocal / "pc6001/tosec";
  if (std::filesystem::exists(root)) {
    for (const auto& entry : std::filesystem::recursive_directory_iterator(root)) {
      if (entry.path().filename() == name) {
        std::ifstream file(entry.path(), std::ios::binary);
        return {std::istreambuf_iterator<char>(file), {}};
      }
    }
  }
  SKIP("Missing local " << name);
}

TEST_CASE("N60 loads the TOSEC Ascend bootstrap from P6", "[pc6001][pc6001media]") {
  const std::string name = "Ascend (2022-03-21)(Inufuto)(JP).p6";
  for (const std::string model : kModels) {
    DYNAMIC_SECTION(model) {
      // Ascend uses N60 tokens. N66SR interprets its PEEK token as NOT.
      auto session = basic(model, true);
      session->insert_media(1, local_file(name), name);
      command(*session, "CLOAD");
      run(*session, 380);
      INFO(screen(*session));
      REQUIRE(screen(*session).find("Found:LOADER") != std::string::npos);
      command(*session, "LIST");
      run(*session, 60);
      INFO(screen(*session));
      CHECK(screen(*session).find("PEEK") != std::string::npos);
    }
  }
}

TEST_CASE("TOSEC Tutankham transfers control to the cartridge", "[pc6001][pc6001media]") {
  const std::string name = "Tutankham (1982)(Konami)(JP).rom";
  auto session = boot("pc6001");
  session->insert_media(0, local_file(name), name);
  run(*session, 200);
  auto* memory = session->core().service<emu::MemoryDomains>();
  // The cartridge's first instructions at 4004 initialise the video page.
  CHECK((memory->find("RAM")->peek(0xE000) & 0x80) != 0);
}

TEST_CASE("TALK speaks (local)", "[pc6001][pc6001sound]") {
  for (const std::string model : {"pc6001mk2", "pc6001mk2sr", "pc6601", "pc6601sr"}) {
    DYNAMIC_SECTION(model) {
      auto session = basic(model);
      command(*session, "TALK \"M2,AKASATANA.\"");
      run(*session, 5);
      // the keys' click is over: what is heard is the voice
      int loud = 0;
      for (int frame = 0; frame < 90; ++frame) {
        session->run_frame(session->make_input(), {false, true});
        const auto samples = session->core().audio().samples;
        constexpr int kHeard = 300;
        loud += std::ranges::any_of(samples, [](auto sample) { return std::abs(sample) > kHeard; }) ? 1 : 0;
      }
      INFO(screen(*session));
      CHECK(loud > 20);
    }
  }
}

TEST_CASE("N60 bell drives the sound chip", "[pc6001][pc6001sound]") {
  auto session = basic("pc6001");
  auto* hooks = session->core().service<emu::ExecHooks>();
  int writes = 0;
  REQUIRE(hooks->set_port_write_hook([&](std::uint64_t port, std::uint8_t) {
    if ((port & 0xFF) == 0xA1) {
      ++writes;
    }
  }));
  type(*session, "PRINT CHR$(7)");
  auto input = session->make_input();
  input.set_pressed(session->controller().find_button("Key RETURN").value(), true);
  bool audible = false;
  for (int frame = 0; frame < 60; ++frame) {
    session->run_frame(frame < 6 ? input : session->make_input(), {false, true});
    const auto samples = session->core().audio().samples;
    audible |= std::ranges::any_of(samples, [](auto sample) { return sample != 0; });
  }
  hooks->set_port_write_hook({});
  INFO(screen(*session));
  CHECK(writes > 0);
  CHECK(audible);
}
} // namespace
