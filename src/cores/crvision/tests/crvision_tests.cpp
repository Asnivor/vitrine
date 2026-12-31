// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "cores/crvision/cartridge.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/media/media_files.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>
#include <array>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;

namespace {

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
const std::filesystem::path kCarts = kLocal / "crvision/mame-sl/crvision/crvision";

std::unique_ptr<host::Session> boot(const std::string& model = "crvision",
                                    std::initializer_list<std::pair<const char*, const char*>> settings = {}) {
  const auto* f = cores::find_core("crvision");
  REQUIRE(f != nullptr);
  if (!std::filesystem::exists(kLocal / "firmware/crvision/crvision_crvision.u20")) {
    SKIP("Install local CreatiVision firmware to run this test.");
  }
  static host::FirmwareManager fw(kLocal / "firmware", {});
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", model);
  for (const auto& [k, v] : settings) {
    sync.set_from_string(k, v);
  }
  return std::make_unique<host::Session>(*f, sync, emu::SettingsValues(f->settings_schema()), o);
}

void insert(host::Session& session, std::size_t slot, const std::filesystem::path& path) {
  if (!std::filesystem::exists(path)) {
    SKIP("Missing local software " << path.string());
  }
  const auto files = host::read_media_files(path, *session.core().service<emu::MediaBay>(), slot);
  REQUIRE(files.size() == 1);
  session.insert_media(slot, files.front().data, files.front().name);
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

// The screen's text as the VDP shows it: its name table (register 2), 24 rows of 40 in the text mode or of 32
// in the others, each row padded to 40.
std::string screen_text(host::Session& s) {
  auto* vram = domain(s, "VRAM");
  auto* regs = domain(s, "VDP Registers");
  REQUIRE(vram != nullptr);
  REQUIRE(regs != nullptr);
  const bool text_mode = (regs->peek(1) & 0x10) != 0;
  const std::uint64_t base = static_cast<std::uint64_t>(regs->peek(2) & 0x0F) << 10;
  const std::uint64_t width = text_mode ? 40 : 32;
  std::string out;
  for (std::uint64_t row = 0; row < 24; ++row) {
    for (std::uint64_t col = 0; col < 40; ++col) {
      const auto c = col < width ? vram->peek((base + row * width + col) & 0x3FFF) : ' ';
      // CreatiVision BASIC 1983 uses patterns $C0 onwards for ASCII space onwards (name table $1000).
      const int ascii = c >= 0xC0 ? c - 0xA0 : c;
      out += ascii >= 0x20 && ascii < 0x7F ? static_cast<char>(ascii) : '.';
    }
  }
  return out;
}

void press(host::Session& s, std::initializer_list<std::string> names, int frames = 3) {
  auto in = s.make_input();
  for (const auto& n : names) {
    if (n == "Key Shift" || n == "Key Ctrl" || n == "Key Graph" || n == "Key Func") {
      in.set_pressed(*s.controller().find_button(n), true);
    }
  }
  s.run_frame(in);
  for (const auto& n : names) {
    in.set_pressed(*s.controller().find_button(n), true);
  }
  for (int i = 0; i < frames; ++i) {
    s.run_frame(in);
  }
  run(s, 3);
}

void type(host::Session& s, const std::string& text) {
  for (const char c : text) {
    switch (c) {
    case '\n':
      press(s, {"Key Return"});
      break;
    case ' ':
      press(s, {"Key Space"});
      break;
    case '*':
      press(s, {"Key Shift", "Key Colon"});
      break;
    case '\'':
      press(s, {"Key Shift", "Key 7"});
      break;
    case '"':
      press(s, {"Key Shift", "Key 2"});
      break;
    case ':':
      press(s, {"Key Colon"});
      break;
    case ',':
      press(s, {"Key Comma"});
      break;
    case '.':
      press(s, {"Key Period"});
      break;
    case '-':
      press(s, {"Key Minus"});
      break;
    case '/':
      press(s, {"Key Slash"});
      break;
    default:
      press(s, {std::string("Key ") + c});
      break;
    }
  }
}

void basic(host::Session& session) {
  insert(session, 0, kCarts / "basico1.zip");
}

} // namespace

TEST_CASE("CreatiVision and Laser printer port sends bytes (local)", "[crvision][local]") {
  // The console has the printer's port at E800 and E801; the Laser prints through its PIA, with CB2 as the strobe while
  // CA2 is an output.
  const std::vector<std::uint8_t> console = {
      0xA9, 0x10, 0x8D, 0x01, 0xE8, // LDA #$10; STA $E801: the strobe rests high
      0xA9, 0x42, 0x8D, 0x00, 0xE8, // LDA #'B'; STA $E800
      0xA9, 0x00, 0x8D, 0x01, 0xE8, // LDA #$00; STA $E801
      0xA9, 0x10, 0x8D, 0x01, 0xE8, // LDA #$10; STA $E801
      0x4C, 0x14, 0x02,             // JMP $0214
  };
  const std::vector<std::uint8_t> laser = {
      0x78,                         // SEI
      0xA9, 0x3C, 0x8D, 0x01, 0x10, // LDA #$3C; STA $1001: CA2 an output
      0xA9, 0x3C, 0x8D, 0x03, 0x10, // LDA #$3C; STA $1003: CB2 high, port B chosen
      0xA9, 0x42, 0x8D, 0x02, 0x10, // LDA #'B'; STA $1002
      0xA9, 0x34, 0x8D, 0x03, 0x10, // LDA #$34; STA $1003: CB2 low
      0xA9, 0x3C, 0x8D, 0x03, 0x10, // LDA #$3C; STA $1003
      0x4C, 0x1A, 0x02,             // JMP $021A
  };
  for (const char* model : {"crvision", "laser2001"}) {
    DYNAMIC_SECTION(model) {
      const auto& program = std::string_view(model) == "crvision" ? console : laser;
      auto session = boot(model);
      run(*session, 60);
      auto* memory = session->core().service<emu::MemoryDomains>()->main_memory();
      constexpr std::uint16_t kProgram = 0x0200;
      for (std::size_t index = 0; index < program.size(); ++index) {
        memory->poke(kProgram + index, program[index]);
      }
      REQUIRE(session->core().service<emu::Debuggable>()->set_register("PC", kProgram));
      auto* printer = session->core().service<emu::Printer>();
      REQUIRE(printer != nullptr);
      run(*session, 1);
      CHECK(std::string(printer->printed().begin(), printer->printed().end()) == "B");
    }
  }
}

TEST_CASE("CreatiVision models replay a frame sequence", "[crvision]") {
  for (const auto* model : {"crvision", "japan", "funvision", "wizzard", "vz2000", "rameses", "mk2", "laser2001",
                            "manager"}) {
    CAPTURE(model);
    auto session = boot(model);
    const bool computer = std::string_view(model) == "laser2001" || std::string_view(model) == "manager";
    if (!computer) {
      basic(*session);
    }
    run(*session, 125);
    const auto screen = screen_text(*session);
    CHECK(screen.find(computer ? "BASIC VERSION" : "CREATIVISION BASIC") != std::string::npos);
    const auto video = session->core().video();
    CHECK(video.height == (std::string_view(model) == "japan" ? 486 : 588));
    CHECK(std::abs(static_cast<double>(video.virtual_width) / video.virtual_height - 4.0 / 3.0) < 0.01);
    const auto state = session->save_state();
    run(*session, 12);
    const auto expected = session->digest();
    session->load_state(state);
    CHECK(session->save_state() == state);
    run(*session, 12);
    CHECK(session->digest() == expected);
  }
}

TEST_CASE("CreatiVision and Laser BASIC evaluate a typed expression", "[crvision]") {
  for (const auto* model : {"crvision", "laser2001", "manager"}) {
    CAPTURE(model);
    auto session = boot(model);
    if (std::string_view(model) == "crvision") {
      basic(*session);
    }
    run(*session, 180);
    type(*session, "PRINT 6*7\n");
    run(*session, 30);
    const auto text = screen_text(*session);
    CAPTURE(text);
    CHECK(text.find("42") != std::string::npos);
  }
}

TEST_CASE("CreatiVision and Laser CSAVE recordings load on a fresh machine", "[crvision][cvtape]") {
  for (const auto* model : {"crvision", "laser2001"}) {
    CAPTURE(model);
    const auto start = [&](bool fast) {
      auto session = boot(model, {{"accelerate_loaders", fast ? "true" : "false"}});
      if (std::string_view(model) == "crvision") {
        basic(*session);
      }
      run(*session, 130);
      return session;
    };
    auto source = start(false);
    auto* deck = source->core().service<emu::TapeDeckStatus>();
    auto* bay = source->core().service<emu::MediaBay>();
    source->insert_media(1, deck->blank_tape()->image, "blank.csw");
    type(*source, "10 PRINT 6*7\n");
    type(*source, "CSAVE");
    press(*source, {"Record Tape"});
    REQUIRE(deck->tape_recording());
    press(*source, {"Key Return"});
    run(*source, std::string_view(model) == "crvision" ? 550 : 230);
    press(*source, {"Stop Tape"});
    CHECK_FALSE(deck->tape_recording());
    const auto saved = bay->written(1, 0);
    REQUIRE(saved.has_value());
    REQUIRE(saved->extension == "csw");
    REQUIRE(devices::is_csw(saved->image));
    // After entering line 10 the 1983 cartridge stores ASCII at VRAM $1C00. Laser BASIC
    // stores the linked, tokenised line at $5001, including the line number at $5003.
    const auto program = [&](host::Session& session) {
      const bool console = std::string_view(model) == "crvision";
      auto* memory = domain(session, console ? "VRAM" : "System Bus");
      REQUIRE(memory != nullptr);
      std::vector<std::uint8_t> bytes;
      for (int i = 0; i < (console ? 15 : 9); ++i) {
        bytes.push_back(memory->peek((console ? 0x1C00 : 0x5001) + i));
      }
      return bytes;
    };
    const auto original = program(*source);
    for (bool fast : {false, true}) {
      CAPTURE(fast);
      auto target = start(fast);
      target->insert_media(1, saved->image, "program.csw");
      type(*target, "CLOAD");
      press(*target, {"Play Tape"});
      REQUIRE(target->core().service<emu::TapeDeckStatus>()->playing());
      press(*target, {"Key Return"});
      run(*target, std::string_view(model) == "crvision" ? 600 : 300);
      CHECK(program(*target) == original);
      type(*target, "LIST\n");
      run(*target, 20);
      type(*target, "RUN\n");
      run(*target, 30);
      const auto text = screen_text(*target);
      INFO(text);
      CHECK(text.find("PRINT") != std::string::npos);
      CHECK(text.find("42") != std::string::npos);
    }
  }
}

TEST_CASE("Laser DOS formats a disk, saves on it and loads it again (local)", "[crvision][laserdos][local]") {
  const auto dos = kLocal / "crvision/mame-sl/laser2001_cart/laser2001_cart/disk.zip";
  constexpr std::size_t kCartridge = 0, kDisk = 2, kDiskBytes = 40 * 14 * 256;
  constexpr int kSecond = 50;
  const auto wait = [](host::Session& session, std::string_view words, int seconds) {
    for (int i = 0; i < seconds && screen_text(session).find(words) == std::string::npos; ++i) {
      run(session, kSecond);
    }
    return screen_text(session).find(words) != std::string::npos;
  };

  auto writer = boot("laser2001");
  insert(*writer, kCartridge, dos);
  auto* bay = writer->core().service<emu::MediaBay>();
  const std::vector<std::uint8_t> blank(kDiskBytes);
  bay->insert(kDisk, blank, "blank.img");
  REQUIRE(wait(*writer, "DISK I/O ERROR", 60)); // it looks for a program to start, and a new disk has no sectors
  type(*writer, "NEW\n");
  type(*writer, "10 PRINT \"HELLO\"\nFORMAT\n");
  run(*writer, 60 * kSecond);
  type(*writer, "SAVE \"TEST\"\n");
  run(*writer, 20 * kSecond);
  INFO(screen_text(*writer));
  CHECK(screen_text(*writer).find("ERROR") == screen_text(*writer).rfind("ERROR")); // the first one only
  CHECK(screen_text(*writer).find("FULL") == std::string::npos);
  const auto written = bay->written(kDisk, 0);
  REQUIRE(written.has_value());
  const auto& file = written->image;
  REQUIRE(file.size() == kDiskBytes);

  auto reader = boot("laser2001");
  insert(*reader, kCartridge, dos);
  reader->core().service<emu::MediaBay>()->insert(kDisk, file, "saved.img");
  run(*reader, 10 * kSecond);
  type(*reader, "DIR\n");
  CHECK(wait(*reader, "TEST", 20));
  run(*reader, 10 * kSecond);
  type(*reader, "LOAD \"TEST\"\n");
  run(*reader, 20 * kSecond);
  type(*reader, "LIST\n");
  CHECK(wait(*reader, "HELLO", 5));
}

TEST_CASE("TOSEC Sonic Invader plays sound and replays with joystick input", "[crvision]") {
  auto session = boot();
  insert(*session, 0, kLocal / "crvision/tosec-2025/VTech/Laser 2001 & CreatiVision/Games/"
                              "Sonic Invader (1981)(VTL)/Sonic Invader (1981)(VTL).bin");
  auto input = session->make_input();
  std::size_t samples = 0;
  bool audible = false;
  for (int frame = 0; frame < 120; ++frame) {
    session->run_frame(input);
    const auto audio = session->core().audio();
    samples += audio.frames();
    audible |= std::ranges::any_of(audio.samples, [](auto sample) { return sample != 0; });
  }
  CHECK(audible);
  // 342 dots, 313 lines, two crystal periods per dot. Permit one fractional audio sample.
  const double expected = 120.0 * 342 * 313 * 2 * emu::kAudioSampleRate / 10'738'635;
  CHECK(std::abs(static_cast<double>(samples) - expected) < 1.0);
  const auto state = session->save_state();
  input.set_pressed(*session->controller().find_button("P1 Right"), true);
  input.set_pressed(*session->controller().find_button("P1 B1"), true);
  const auto play = [&] {
    for (int i = 0; i < 30; ++i) {
      session->run_frame(input);
    }
    return session->digest();
  };
  const auto digest = play();
  session->load_state(state);
  CHECK(play() == digest);
}

TEST_CASE("CreatiVision cartridge chip selects and mirrors", "[crvision]") {
  std::array<std::uint8_t, 32768> window{};
  for (int size : {4, 6, 8, 10, 12, 16, 18}) {
    CAPTURE(size);
    std::vector<std::uint8_t> image(size * 1024);
    for (std::size_t i = 0; i < image.size(); ++i) {
      image[i] = static_cast<std::uint8_t>(i / 2048);
    }
    cores::crvision::map_cartridge(image, window);
    CHECK(window[0x7FFF] == (size < 8 ? 1 : 3));
    CHECK(window[0x4000] == (size == 4 ? 255 : size == 6 ? 2 : size >= 16 ? 4 : 0));
    CHECK(window[0x3FFF] == (size == 10 ? 4 : size == 12 ? 5 : size == 18 ? 8 : 255));
  }
}
