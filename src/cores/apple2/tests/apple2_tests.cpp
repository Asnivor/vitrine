// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/apple2/firmware.h"
#include "cores/apple2/video.h"
#include "cores/registry.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"
#include "host/typing/typist.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

using namespace vitrine;

namespace {

const auto kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

std::unique_ptr<host::Session> machine(std::string_view model, std::string_view revision = "255",
                                       bool disk_card = false, bool mouse_card = false, bool videoterm = false) {
  const auto* factory = cores::find_core("apple2");
  REQUIRE(factory != nullptr);
  static host::FirmwareManager firmware(kLocal / "firmware", {});
  const auto provider = firmware.provider(factory->firmware());
  host::SessionOptions options;
  options.firmware = provider;
  if (disk_card && !provider("apple2.disk2") && model != "IIc")
    SKIP("No local Disk II boot PROM");
  emu::SettingsValues sync(factory->sync_schema()), settings(factory->settings_schema());
  sync.set_from_string("model", model);
  sync.set_from_string("iic_rom", revision);
  sync.set("disk_card", disk_card);
  sync.set("mouse_card", mouse_card);
  sync.set("videoterm", videoterm);
  settings.set_from_string("colour", "White");
  try {
    return std::make_unique<host::Session>(*factory, sync, settings, options);
  } catch (const std::runtime_error& ex) {
    if (std::string_view(ex.what()).starts_with("Apple II requires ")) {
      SKIP(ex.what());
    }
    throw;
  }
}

void run(host::Session& s, unsigned frames, emu::RunFlags flags = {}) {
  const auto idle = s.make_input();
  for (unsigned i = 0; i < frames; ++i)
    s.run_frame(idle, flags);
}

void press(host::Session& s, std::string_view name) {
  auto input = s.make_input();
  const auto key = s.core().controller().find_button(name);
  REQUIRE(key);
  input.set_pressed(*key, true);
  s.run_frame(input);
  run(s, 1);
}

void type(host::Session& s, std::string_view text) {
  for (const char c : text) {
    if (c == '\n')
      press(s, "Key Return");
    else if (c == ' ')
      press(s, "Key Space");
    else if (c == '.')
      press(s, "Key Period");
    else
      press(s, std::string("Key ") + c);
  }
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::string screen(host::Session& s) {
  const auto* ram = s.core().service<emu::MemoryDomains>()->main_memory();
  std::string text;
  for (unsigned row = 0; row < 24; ++row) {
    for (unsigned col = 0; col < 40; ++col) {
      const auto address = 0x400 + 128 * (row % 8) + 40 * (row / 8) + col;
      const auto raw = ram->peek(address) & 127;
      text.push_back(static_cast<char>(raw < 0x20 ? raw + 0x40 : raw));
    }
    text.push_back('\n');
  }
  return text;
}

} // namespace

TEST_CASE("Apple II scanner addresses and NTSC frame length", "[apple2]") {
  using namespace cores::apple2;
  CHECK(scanner_address(0, 25, false, false, true) == 0x0400);
  CHECK(scanner_address(8, 25, false, false, true) == 0x0480);
  CHECK(scanner_address(64, 25, false, true, false) == 0x0828);
  CHECK(scanner_address(191, 64, true, true, false) == 0x5ff7);
  CHECK(scanner_address(0, 24, false, false, true) == 0x147f);
  CHECK(kClocksPerLine * kLines == 238944);
}

TEST_CASE("Apple II models run their ROM and answer BASIC (local)", "[apple2]") {
  for (const auto& [model, revision] : {std::pair{"II", "255"},
                                        {"II+", "255"},
                                        {"IIe", "255"},
                                        {"Enhanced IIe", "255"},
                                        {"IIc", "255"},
                                        {"IIc", "0"},
                                        {"IIc", "3"},
                                        {"IIc", "4"}}) {
    DYNAMIC_SECTION(model << " ROM " << revision) {
      auto s = machine(model, revision);
      run(*s, std::string_view(model) == "IIc" ? 130 : 90);
      const auto* ram = s->core().service<emu::MemoryDomains>()->main_memory();
      INFO("Reset vector: " << static_cast<unsigned>(ram->peek(0x3f3)) << ":" << static_cast<unsigned>(ram->peek(0x3f2))
                            << " check: " << static_cast<unsigned>(ram->peek(0x3f4)));
      const bool integer = std::string_view(model) == "II";
      if (integer) {
        INFO(screen(*s));
        CHECK(screen(*s).find('*') != std::string::npos);
        type(*s, "E000G\n");
      } else if (std::string_view(model) == "IIc") {
        press(*s, "Reset");
      }
      run(*s, std::string_view(model) == "IIc" ? 150 : 30);
      INFO("PC after reset: " << s->core().service<emu::Debuggable>()->registers().back().value);
      INFO(screen(*s));
      REQUIRE(screen(*s).find(integer ? '>' : ']') != std::string::npos);
      type(*s, "PRINT 42\n");
      run(*s, 10);
      INFO(screen(*s));
      REQUIRE((screen(*s).find("\n42") != std::string::npos || screen(*s).find("\n 42") != std::string::npos ||
               screen(*s).find("\n   42") != std::string::npos));
    }
  }
}

TEST_CASE("Apple II disk firmware executes a boot sector from the bitstream (local firmware)", "[apple2]") {
  for (const auto& [model, revision] : {std::pair{"II+", "255"}, {"IIc", "255"}, {"IIc", "4"}}) {
    DYNAMIC_SECTION(model << " ROM " << revision) {
      auto s = machine(model, revision, true);
      auto* bay = s->core().service<emu::MediaBay>();
      std::vector<std::uint8_t> image(35 * 16 * 256);
      const std::array<std::uint8_t, 9> program{1, 0xa9, 0x42, 0x8d, 0x00, 0x09, 0x4c, 0x06, 0x08};
      std::copy(program.begin(), program.end(), image.begin());
      s->insert_media(0, std::move(image), "boot.do");
      run(*s, 260);
      const auto* ram = s->core().service<emu::MemoryDomains>()->main_memory();
      const auto pc = s->core().service<emu::Debuggable>()->registers().back().value;
      INFO("PC " << pc << " first sector byte " << static_cast<unsigned>(ram->peek(0x800)));
      CHECK(ram->peek(0x900) == 0x42);
      CHECK(bay->write_protected(0) == false);
    }
  }
}

TEST_CASE("Apple II boots, catalogs and writes DOS 3.3 and ProDOS media (local)", "[apple2]") {
  for (const char* name : {"Choplifter (1982)(Broderbund).do", "Choplifter (1982)(Broderbund).po"}) {
    DYNAMIC_SECTION(name) {
      auto bytes = read_file(kLocal / "apple2/tosec" / name);
      if (bytes.empty())
        SKIP("No local TOSEC Choplifter disk");
      const bool prodos = std::string_view(name).ends_with(".po");
      // Rename the startup program reference so each OS drops to the BASIC prompt.
      if (prodos) {
        REQUIRE(bytes.at(0x4a1) == 'S');
        bytes[0x4a1] = 'X';
      } else {
        REQUIRE((bytes.at(0x1975) & 127) == 'H');
        bytes[0x1975] = (bytes[0x1975] & 128) | 'X';
      }
      auto s = machine("Enhanced IIe", "255", true);
      s->insert_media(0, std::move(bytes), name);
      run(*s, prodos ? 1250 : 600, {false, false});
      const auto* ram = s->core().service<emu::MemoryDomains>()->main_memory();
      const auto pc = s->core().service<emu::Debuggable>()->registers().back().value;
      INFO("After boot PC: " << pc << " MLI: " << static_cast<unsigned>(ram->peek(0xbf00)) << "\n" << screen(*s));
      if (prodos) {
        REQUIRE(ram->peek(0xbf00) == 0x4c);
        REQUIRE(screen(*s).find(']') != std::string::npos);
        constexpr int kStart = 6 << 5 | 15; // the clock card's 15 June, where ProDOS keeps the date
        CHECK(((ram->peek(0xbf91) & 1) << 8 | ram->peek(0xbf90)) == kStart);
        CHECK(ram->peek(0xbf93) == 10);
      } else {
        REQUIRE(screen(*s).find("ERROR #6") != std::string::npos);
      }
      type(*s, "CATALOG\n");
      run(*s, 120);
      INFO(screen(*s));
      CHECK(screen(*s).find(prodos ? "BASIC.SYSTEM" : "DISK VOLUME") != std::string::npos);
      CHECK(screen(*s).find("CHOPLIFTER") != std::string::npos);
      type(*s, "10 PRINT 42\n");
      run(*s, 20);
      type(*s, "SAVE VITRINE\n");
      run(*s, 360, {false, false});
      INFO(screen(*s));
      const auto saved = s->core().service<emu::MediaBay>()->written(0, 0);
      REQUIRE(saved);
      CHECK(saved->extension == (prodos ? "po" : "do"));
      constexpr std::string_view filename = "VITRINE";
      const auto file = std::ranges::search(saved->image, filename, {}, [](std::uint8_t b) { return b & 127; });
      CHECK(!file.empty());
    }
  }
}

TEST_CASE("The protected WOZ originals boot through the sequencer PROM (local)", "[apple2]") {
  if (!std::filesystem::exists(kLocal / "firmware/apple2/a2diskii_341-0028-a.rom"))
    SKIP("No local Disk II sequencer PROM");
  for (const char* name : {"Aztec.woz", "Championship_Lode_Runner.woz", "Choplifter.woz", "Karateka.woz",
                           "Serpentine.woz"}) {
    DYNAMIC_SECTION(name) {
      auto bytes = read_file(kLocal / "apple2/woz" / name);
      if (bytes.empty())
        SKIP("No local protected WOZ original");
      auto s = machine("IIe", "255", true);
      s->insert_media(0, std::move(bytes), name);
      auto* disk = s->core().service<emu::DiskInfo>();
      const auto idle = s->make_input();
      unsigned off = 0;
      bool turned = false;
      for (unsigned frame = 0; frame < 1800; ++frame) {
        s->run_frame(idle, {false, false});
        const bool motor = disk->disk_live(0).motor;
        turned |= motor;
        off = motor ? 0 : off + 1;
      }
      const auto text = screen(*s);
      INFO(text);
      INFO("drive turned: " << turned << ", motor off for the last " << off << " frames");
      // The game is running when the drive has finished: either it has been off for the last two
      // seconds, or the screen has left the blank text page the boot PROM leaves while it searches.
      // A boot loop keeps the motor on and the screen blank.
      CHECK(turned);
      CHECK((off >= 120 || text.find_first_not_of(" \n") != std::string::npos));
    }
  }
}

TEST_CASE("A TOSEC Choplifter disk executes the game entry point (local)", "[apple2]") {
  const std::string name = "Choplifter (1982)(Broderbund).do";
  auto bytes = read_file(kLocal / "apple2/tosec" / name);
  if (bytes.empty())
    SKIP("No local TOSEC Choplifter disk");
  auto s = machine("II+", "255", true);
  s->insert_media(0, std::move(bytes), name);
  bool entered = false;
  s->core().service<emu::ExecHooks>()->set_exec_hook([&](std::uint64_t pc) { entered |= pc == 0x2490; });
  run(*s, 250, {false, false});
  const auto halfway = s->save_state();
  run(*s, 650, {false, false});
  const auto end = s->save_state();
  const bool first_run_entered = entered;
  s->load_state(halfway);
  entered = false;
  run(*s, 650, {false, false});
  s->core().service<emu::ExecHooks>()->set_exec_hook({});
  CHECK(s->save_state() == end);
  CHECK(first_run_entered);
  const auto* ram = s->core().service<emu::MemoryDomains>()->main_memory();
  CHECK(ram->peek(0x7fd) == 0x4c);
  CHECK(ram->peek(0x7fe) == 0x90);
  CHECK(ram->peek(0x7ff) == 0x24);
  CHECK(entered);
}

TEST_CASE("Apple II Monitor W and R round-trip a cassette through MediaBay (local firmware)", "[apple2]") {
  auto s = machine("II");
  run(*s, 40);
  auto* tape = s->core().service<emu::TapeDeckStatus>();
  auto* bay = s->core().service<emu::MediaBay>();
  const auto slot = tape->media_slot();
  auto blank = tape->blank_tape();
  REQUIRE(blank);
  s->insert_media(slot, std::move(blank->image), "recording.csw");
  constexpr std::array<std::uint8_t, 4> payload{0x42, 0xb7, 0x19, 0x88};
  auto* source = s->core().service<emu::MemoryDomains>()->main_memory();
  for (unsigned i = 0; i < payload.size(); ++i)
    source->poke(0x800 + i, payload[i]);
  press(*s, "Record Tape");
  REQUIRE(tape->tape_recording());
  type(*s, "800.803W\n");
  run(*s, 750, {false, false});
  press(*s, "Stop Tape");
  CHECK_FALSE(tape->tape_recording());
  const auto result = bay->written(slot, 0);
  REQUIRE(result);
  CHECK(result->extension == "csw");
  const auto readback = devices::read_csw(result->image);
  REQUIRE(readback.size() == 1);
  CHECK(readback[0].periods.size() > 10'000);
  auto reader = machine("II");
  run(*reader, 40);
  type(*reader, "800.803R\n");
  reader->insert_media(slot, result->image, "readback.csw");
  press(*reader, "Play Tape");
  run(*reader, 800, {false, false});
  const auto* ram = reader->core().service<emu::MemoryDomains>()->main_memory();
  INFO("PC after playback " << reader->core().service<emu::Debuggable>()->registers().back().value);
  INFO(screen(*reader));
  for (unsigned i = 0; i < payload.size(); ++i)
    CHECK(ram->peek(0x800 + i) == payload[i]);
}

TEST_CASE("Applesoft SAVE and LOAD round-trip a program as CSW (local firmware)", "[apple2]") {
  auto source = machine("II+");
  run(*source, 45);
  type(*source, "10 PRINT 42\n");
  const auto slot = source->core().service<emu::TapeDeckStatus>()->media_slot();
  auto* bay = source->core().service<emu::MediaBay>();
  auto blank = source->core().service<emu::TapeDeckStatus>()->blank_tape();
  REQUIRE(blank);
  source->insert_media(slot, std::move(blank->image), "program.csw");
  press(*source, "Record Tape");
  type(*source, "SAVE\n");
  run(*source, 1500, {false, false});
  press(*source, "Stop Tape");
  const auto recorded = bay->written(slot, 0);
  REQUIRE(recorded);

  auto target = machine("II+");
  run(*target, 45);
  type(*target, "LOAD\n");
  target->insert_media(slot, recorded->image, "program.csw");
  press(*target, "Play Tape");
  run(*target, 1550, {false, false});
  type(*target, "RUN\n");
  run(*target, 25);
  INFO(screen(*target));
  CHECK((screen(*target).find("\n42") != std::string::npos || screen(*target).find("\n 42") != std::string::npos));
}

TEST_CASE("Apple II displays delayed hi-res and interleaved 80-column dots", "[apple2]") {
  using cores::apple2::Video;
  auto video = std::make_unique<Video>();
  std::array<std::uint8_t, 4096> font{};
  font[0xc1 * 8] = 0x7e;
  font[0xc2 * 8] = 0x7d;
  video->settings("White");
  video->cell(0, 0, 0x81, 0, false, true, false, false, true, false, font);
  video->cell(0, 1, 0xc2, 0xc1, true, false, true, false, true, false, font);
  video->cell(0, 2, 0x01, 0x01, false, true, true, false, true, false, font);
  video->render();
  const auto row = video->view().row(Video::kTop).subspan(Video::kLeft);
  CHECK(row[0] == 0xff000000);
  CHECK(row[1] == 0xffffffff);
  CHECK(row[2] == 0xffffffff);
  CHECK(row[3] == 0xff000000);
  CHECK(row[14] == 0xffffffff);
  CHECK(row[14 + 7] == 0xff000000);
  CHECK(row[14 + 8] == 0xffffffff);
  CHECK(row[28] == 0xffffffff);
  CHECK(row[35] == 0xffffffff);

  video->settings("NTSC");
  for (unsigned column = 0; column < 40; ++column)
    video->cell(1, column, 0x55, 0, false, true, false, false, true, false, font);
  video->render();
  const auto artifact = video->view().row(Video::kTop + 1)[Video::kLeft + 100];
  CHECK(((artifact >> 16) & 255) != ((artifact >> 8) & 255));
}

TEST_CASE("Apple IIe auxiliary RAM, language card and floating bus use the CPU bus (local)", "[apple2]") {
  auto s = machine("IIe");
  auto* domains = s->core().service<emu::MemoryDomains>();
  auto* main = domains->main_memory();
  const auto find = [&](std::string_view name) {
    const auto all = domains->domains();
    const auto found = std::ranges::find(all, name, &emu::MemoryDomain::name);
    REQUIRE(found != all.end());
    return *found;
  };
  const auto* aux = find("Aux RAM");
  run(*s, 50);
  for (unsigned a = 0x400; a < 0x800; ++a)
    main->poke(a, 0x37);
  const std::uint8_t program[] = {
      0xad, 0x40, 0xc0,                   // LDA C040, an unmapped switch
      0x8d, 0x00, 0x09,                   // STA 0900
      0xa9, 0x4c,                         // LDA #4C
      0x8d, 0x05, 0xc0,                   // RAMWRT auxiliary
      0x8d, 0x00, 0x10,                   // STA 1000
      0x8d, 0x04, 0xc0,                   // RAMWRT main
      0xad, 0x80, 0xc0,                   // language bank 2, read RAM and disallow writes
      0xa9, 0x19, 0x8d, 0x00, 0xd0,       // blocked write
      0xad, 0x00, 0xd0, 0x8d, 0x01, 0x09, // record bank contents
      0xad, 0x83, 0xc0, 0xad, 0x83, 0xc0, // double-read to enable RAM writes
      0xa9, 0x23, 0x8d, 0x00, 0xd0, 0xad, 0x00, 0xd0, 0x8d, 0x02, 0x09, 0x4c, 0x31, 0x08,
  };
  for (unsigned i = 0; i < std::size(program); ++i)
    main->poke(0x800 + i, program[i]);
  // The last JMP loops at itself.
  main->poke(0x800 + std::size(program) - 2, static_cast<std::uint8_t>(std::size(program) - 3));
  REQUIRE(s->core().service<emu::Debuggable>()->set_register("PC", 0x800));
  run(*s, 1);
  CHECK(main->peek(0x900) == 0x37);
  CHECK(aux->peek(0x1000) == 0x4c);
  CHECK(main->peek(0x1000) == 0);
  CHECK(main->peek(0x901) == 0);
  CHECK(main->peek(0x902) == 0x23);
}

TEST_CASE("Apple II speaker bus accesses produce band-limited audio (local firmware)", "[apple2]") {
  auto s = machine("II+");
  run(*s, 45);
  const std::uint8_t tone[] = {0xad, 0x30, 0xc0, 0xa2, 0x40, 0xca, 0xd0, 0xfd, 0x4c, 0x00, 0x08};
  auto* ram = s->core().service<emu::MemoryDomains>()->main_memory();
  for (unsigned i = 0; i < std::size(tone); ++i)
    ram->poke(0x800 + i, tone[i]);
  REQUIRE(s->core().service<emu::Debuggable>()->set_register("PC", 0x800));
  run(*s, 3);
  const auto audio = s->core().audio();
  CHECK(audio.frames() >= 800);
  CHECK(std::ranges::any_of(audio.samples, [](int sample) { return sample > 500; }));
  CHECK(std::ranges::any_of(audio.samples, [](int sample) { return sample < -500; }));
}

TEST_CASE("Apple II state replays keyboard, video and audio (local)", "[apple2]") {
  auto s = machine("Enhanced IIe");
  run(*s, 35);
  const auto halfway = s->save_state();
  type(*s, "PRINT 42\n");
  run(*s, 3);
  const auto end = s->save_state();
  const auto digest = s->digest();
  s->load_state(halfway);
  type(*s, "PRINT 42\n");
  run(*s, 3);
  CHECK(s->save_state() == end);
  CHECK(s->digest() == digest);
}

// Apple's colours by name (the Apple II Reference Manual): which four dots of a colour cycle are lit.
TEST_CASE("Apple II hi-res and lo-res colours have their documented hues", "[apple2]") {
  struct Rgb {
    int r, g, b;
  };
  const auto shown = [](std::uint8_t even, std::uint8_t odd, bool hires) {
    auto video = std::make_unique<cores::apple2::Video>();
    video->settings("NTSC");
    for (unsigned line = 0; line < 192; ++line) {
      video->start_line();
      for (unsigned column = 0; column < 40; ++column) {
        video->cell(line, column, (column & 1) != 0 ? odd : even, 0, false, hires, false, false, false, false, {});
      }
    }
    video->render();
    const auto view = video->view();
    int r = 0, g = 0, b = 0;
    const auto start = static_cast<std::size_t>(100 * cores::apple2::Video::kWidth + cores::apple2::Video::kLeft + 280);
    for (std::size_t i = 0; i < 16; ++i) {
      const auto p = view.pixels[start + i];
      r += (p >> 16) & 255;
      g += (p >> 8) & 255;
      b += p & 255;
    }
    return Rgb{r / 16, g / 16, b / 16};
  };
  const auto check = [&](const char* what, Rgb c, bool right) {
    INFO(what << ": " << c.r << ' ' << c.g << ' ' << c.b);
    CHECK(right);
  };
  auto c = shown(0x2A, 0x55, true);
  check("HCOLOR 1, green", c, c.g > c.r + 40 && c.g > c.b + 40);
  c = shown(0x55, 0x2A, true);
  check("HCOLOR 2, violet", c, c.b > c.g + 40 && c.r > c.g + 40);
  c = shown(0xAA, 0xD5, true);
  check("HCOLOR 5, orange", c, c.r > c.g + 40 && c.g > c.b + 40);
  c = shown(0xD5, 0xAA, true);
  check("HCOLOR 6, blue", c, c.b > c.g + 40 && c.g > c.r + 40);
  c = shown(0x11, 0x11, false);
  check("COLOR 1, magenta", c, c.r > c.g + 40 && c.b > c.g);
  c = shown(0x22, 0x22, false);
  check("COLOR 2, dark blue", c, c.b > c.r + 40 && c.b > c.g + 40);
  c = shown(0x44, 0x44, false);
  check("COLOR 4, dark green", c, c.g > c.r + 40 && c.g > c.b);
  c = shown(0x88, 0x88, false);
  check("COLOR 8, brown", c, c.r > c.b + 40 && c.g > c.b);
}

namespace {

void type_in(host::Session& s, const char* text) {
  host::Typist typist(s.core(), "apple2");
  typist.type(text);
  while (typist.busy()) {
    auto input = s.make_input();
    typist.fill(input);
    s.run_frame(input);
  }
}

} // namespace

TEST_CASE("Apple II: PR#1 prints on the parallel card (local)", "[apple2]") {
  for (const std::string_view model : {"II+", "Enhanced IIe"}) {
    INFO(model);
    auto s = machine(model, "255");
    auto* printer = s->core().service<emu::Printer>();
    if (printer == nullptr) {
      SKIP("no local parallel card ROM");
    }
    run(*s, 90);
    host::Typist typist(s->core(), "apple2");
    typist.type("PR#1\nPRINT \"HELLO \";6*7\nPR#0\n");
    std::string paper;
    while (typist.busy()) {
      auto input = s->make_input();
      typist.fill(input);
      s->run_frame(input);
      for (const auto byte : printer->printed()) {
        paper.push_back(static_cast<char>(byte));
      }
    }
    INFO(paper);
    INFO(screen(*s));
    CHECK(paper.find("HELLO 42\r") != std::string::npos);
  }
}

TEST_CASE("Apple II: the mouse card gives BASIC the mouse's place and button (local)", "[apple2]") {
  auto s = machine("Enhanced IIe", "255", false, true);
  const auto x = s->core().controller().find_axis("P1 Mouse X"), y = s->core().controller().find_axis("P1 Mouse Y");
  const auto button = s->core().controller().find_button("P1 Mouse Left");
  if (!x) {
    SKIP("no local mouse card ROMs");
  }
  REQUIRE((y && button));
  run(*s, 90);
  type_in(*s,
          "10 PR#5:PRINT CHR$(1):PR#0:IN#5\n20 INPUT \"\";X,Y,B:VTAB 20:PRINT X;\" \";Y;\" \";B;\"  \":GOTO 20\nRUN\n");
  run(*s, 60);
  for (int frame = 0; frame < 20; ++frame) {
    auto input = s->make_input();
    input.set_axis(*x, 10);
    input.set_axis(*y, 5);
    s->run_frame(input);
  }
  run(*s, 30);
  const auto up = screen(*s);
  INFO(up);
  CHECK(up.find("200 100 4") != std::string::npos);
  auto input = s->make_input();
  input.set_pressed(*button, true);
  for (int frame = 0; frame < 30; ++frame) {
    s->run_frame(input);
  }
  const auto down = screen(*s);
  INFO(down);
  CHECK(down.find("200 100 1") != std::string::npos);
}

TEST_CASE("Apple II: MousePaint's pointer follows the mouse card's interrupts (local)", "[apple2]") {
  const auto disk = read_file(kLocal / "apple2/cards/mousepaint.dsk");
  if (disk.empty()) {
    SKIP("no local MousePaint");
  }
  auto s = machine("Enhanced IIe", "255", true, true);
  const auto x = s->core().controller().find_axis("P1 Mouse X"), y = s->core().controller().find_axis("P1 Mouse Y");
  const auto button = s->core().controller().find_button("P1 Mouse Left");
  if (!x) {
    SKIP("no local mouse card ROMs");
  }
  REQUIRE((y && button));
  auto* media = s->core().service<emu::MediaBay>();
  media->add(0, disk, "mousepaint.dsk");
  const auto drag = [&](int frames, int dx, int dy, bool down) {
    auto input = s->make_input();
    input.set_axis(*x, dx);
    input.set_axis(*y, dy);
    input.set_pressed(*button, down);
    for (int i = 0; i < frames; ++i) {
      s->run_frame(input);
    }
  };
  const auto picture = [&] {
    const auto* ram = s->core().service<emu::MemoryDomains>()->main_memory();
    std::vector<int> bytes;
    for (std::uint64_t a = 0x2000; a < 0x4000; ++a) {
      bytes.push_back(ram->peek(a));
    }
    return bytes;
  };
  run(*s, 1500);
  drag(10, 0, 0, true); // to the drawing
  run(*s, 900);
  const auto before = picture();
  run(*s, 30);
  CHECK(picture() == before);
  drag(30, 5, 3, false);
  run(*s, 30);
  const auto after = picture();
  int changed = 0; // an arrow gone from one place and drawn in another
  for (std::size_t i = 0; i < before.size(); ++i) {
    changed += before[i] != after[i] ? 1 : 0;
  }
  INFO(changed);
  CHECK(changed > 15);
  CHECK(changed < 80);
}

TEST_CASE("Apple II: a hard disk starts before the floppy, and is written back (local)", "[apple2][block_card]") {
  constexpr std::size_t kSlot = 3; // after the floppy drives and the cassette
  constexpr std::size_t kBlock = 512;
  std::vector<std::uint8_t> image(40 * kBlock);
  constexpr std::uint8_t kProgram[] = {
      0x01, 0xa2, 0x00,             // (a mark); LDX #0
      0xfe, 0x00, 0x04,             // loop: INC $400,X
      0xe8, 0xd0, 0xfa,             // INX; BNE loop
      0xa9, 0x02, 0x85, 0x42,       // LDA #2; STA $42: write what is at $400
      0xa9, 0x04, 0x85, 0x45,       // LDA #4; STA $45
      0xa9, 0x07, 0x85, 0x46,       // LDA #7; STA $46: block 7
      0x20, 0x2c, 0xc7,             // JSR the driver
      0xa9, 0xc1, 0x8d, 0x00, 0x04, // LDA #"A"; STA $400
      0x4c, 0x1e, 0x08,             // JMP itself
  };
  std::ranges::copy(kProgram, image.begin());
  for (const char* model : {"II+", "IIe"}) {
    DYNAMIC_SECTION(model) {
      auto s = machine(model, "255", true);
      auto* media = s->core().service<emu::MediaBay>();
      REQUIRE(media->slots()[kSlot].id == "hard1");
      s->insert_media(kSlot, image, "disk.hdv");
      CHECK_FALSE(media->written(kSlot, 0));
      run(*s, 120);
      const auto text = screen(*s);
      INFO(text);
      CHECK(text.front() == 'A');
      const auto written = media->written(kSlot, 0);
      REQUIRE(written);
      CHECK(written->extension == "hdv");
      CHECK(written->image.size() == image.size());
      CHECK(written->image[7 * kBlock] != 0);
      std::vector<std::byte> state;
      auto writer = emu::StateArchive::writer(state);
      s->core().sync_state(writer);
      auto other = machine(model, "255", true);
      other->insert_media(kSlot, image, "disk.hdv");
      auto reader = emu::StateArchive::reader(state);
      other->core().sync_state(reader);
      const auto again = other->core().service<emu::MediaBay>()->written(kSlot, 0);
      REQUIRE(again);
      CHECK(again->image == written->image);
    }
  }
}

TEST_CASE("Apple II: the SoftCard starts CP/M and BASIC-80 (local)", "[apple2][softcard]") {
  auto disk = read_file(kLocal / "apple2/cpm/softcard1980.dsk");
  if (disk.empty()) {
    SKIP("no local CP/M disk");
  }
  auto s = machine("II+", "255", true);
  s->insert_media(0, std::move(disk), "softcard1980.dsk");
  run(*s, 400);
  type(*s, "DIR\n");
  run(*s, 200);
  const auto files = screen(*s);
  INFO(files);
  CHECK(files.find("44K VER. 2.20") != std::string::npos);
  CHECK(files.find("MBASIC") != std::string::npos);
  type(*s, "MBASIC\n");
  run(*s, 700);
  type(*s, "PRINT 4.250\n");
  run(*s, 60);
  const auto answer = screen(*s);
  INFO(answer);
  CHECK(answer.find("BASIC-80") != std::string::npos);
  CHECK(answer.find(" 4.25 ") != std::string::npos);
}

TEST_CASE("Apple II: the 80-column card takes over the monitor (local)", "[apple2][videoterm]") {
  auto s = machine("II+", "255", true, false, true);
  auto* memory = s->core().service<emu::MemoryDomains>();
  const auto domains = memory->domains();
  const auto card = std::ranges::find(domains, "80-column card RAM", [](const auto* domain) { return domain->name(); });
  if (card == domains.end()) {
    SKIP("no local Videoterm ROM");
  }
  const auto text = [&] {
    std::string result;
    for (std::uint64_t i = 0; i < 0x800; ++i) {
      result.push_back(static_cast<char>((*card)->peek(i) & 0x7F));
    }
    return result;
  };
  const int own_width = s->core().video().width;
  SECTION("from BASIC") {
    run(*s, 90);
    press(*s, "Reset");
    run(*s, 60);
    type(*s, "PR");
    auto input = s->make_input();
    input.set_pressed(*s->core().controller().find_button("Key Shift"), true);
    input.set_pressed(*s->core().controller().find_button("Key 3"), true);
    s->run_frame(input);
    run(*s, 2);
    type(*s, "3\n");
    run(*s, 60);
    CHECK(s->core().video().width != own_width);
    type(*s, "PRINT 40000\n");
    run(*s, 60);
    CHECK(text().rfind("40000") > text().find("PRINT 40000") + 6);
    press(*s, "Reset");
    run(*s, 30);
    CHECK(s->core().video().width == own_width);
  }
  SECTION("CP/M finds it") {
    auto disk = read_file(kLocal / "apple2/cpm/softcard1980.dsk");
    if (disk.empty()) {
      SKIP("no local CP/M disk");
    }
    s->insert_media(0, std::move(disk), "softcard1980.dsk");
    run(*s, 400);
    type(*s, "DIR\n");
    run(*s, 200);
    CHECK(s->core().video().width != own_width);
    CHECK(text().find("CONFIGIO BAS") != std::string::npos);
    const auto state = s->save_state();
    run(*s, 40);
    const auto after = s->digest();
    s->load_state(state);
    run(*s, 40);
    CHECK(s->digest() == after);
  }
}

TEST_CASE("Apple II: a Mockingboard's timers and its two sides, from BASIC (local)", "[apple2]") {
  auto s = machine("II+", "255");
  run(*s, 90);
  // the 6522s' ports as outputs, and a tone on the second one's chip
  type_in(*s, "10 V=50304:POKE V+3,255:POKE V+2,7:POKE V,0:POKE V,4\n"
              "20 FOR I=1 TO 3:READ R,D:POKE V+1,R:POKE V,7:POKE V,4:POKE V+1,D:POKE V,6:POKE V,4:NEXT\n"
              "30 DATA 0,100,7,62,8,15\n"
              "RUN\n");
  long long level[2] = {0, 0};
  for (int i = 0; i < 120; ++i) {
    s->run_frame(s->make_input());
    const auto samples = s->core().audio().samples;
    for (std::size_t k = 0; i >= 60 && k < samples.size(); ++k) {
      level[k & 1] += std::abs(samples[k]);
    }
  }
  INFO(screen(*s));
  INFO(level[0] << " " << level[1]);
  CHECK(level[1] > 50 * (level[0] + 1000));
  // a program looks for the card by its timer: 8 cycles between two reads of its low byte
  type_in(*s, "CALL-151\n300:AD 04 C4 8D 40 03 AD 04 C4 8D 41 03 60\n300G\n");
  run(*s, 30);
  const auto* ram = s->core().service<emu::MemoryDomains>()->main_memory();
  CHECK(static_cast<std::uint8_t>(ram->peek(0x340) - ram->peek(0x341)) == 8);
}
