// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/mz2500/mz2500.h"
#include "host/firmware/firmware_manager.h"
#include "host/media/media_files.h"
#include "host/session.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iterator>
#include <span>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace vitrine;

const auto kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
const auto kSoftwareList = kLocal / "mz2500/mame-sl/mz2500/mz2500";
const auto kTosec = kLocal / "mz2500/tosec/Sharp/MZ-2500";

std::unique_ptr<host::Session> boot(const std::string& model = "mz2500") {
  const auto& factory = cores::mz2500_factory();
  static host::FirmwareManager manager(kLocal / "firmware", {});
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  if (!options.firmware(model == "mz2520" ? "mz2520.ipl" : "mz2500.ipl")) {
    SKIP("Missing local MZ-2500 firmware");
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

void press(host::Session& session, std::string_view button, bool shift = false) {
  auto input = session.make_input();
  if (shift) {
    input.set_pressed(session.controller().find_button("Key SHIFT").value(), true);
  }
  input.set_pressed(session.controller().find_button(button).value(), true);
  for (int frame = 0; frame < 8; ++frame) {
    session.run_frame(input, {false, true});
  }
  run(session, 5);
}

void type(host::Session& session, std::string_view line) {
  for (char c : line) {
    if (c == ' ') {
      press(session, "Key SPACE");
    } else if (c == '"') {
      press(session, "Key 2", true);
    } else if (c == '*') {
      press(session, "Key :", true);
    } else if (c == '(') {
      press(session, "Key 8", true);
    } else if (c == ')') {
      press(session, "Key 9", true);
    } else if (c >= 'a' && c <= 'z') {
      press(session, std::string("Key ") + static_cast<char>(c - 'a' + 'A'));
    } else {
      press(session, std::string("Key ") + c);
    }
  }
}

void command(host::Session& session, std::string_view line) {
  type(session, line);
  press(session, "Key RETURN");
  run(session, 20);
}

// Decodes the kanji-ROM system font tiles BASIC-M25 writes to TVRAM into the characters of each 16-line
// text line (the top-half tile of each cell carries the glyph; the bottom half is the next tile).
std::string screen(host::Session& session) {
  auto* tvram = session.core().service<emu::MemoryDomains>()->find("TVRAM");
  std::string out;
  for (int row = 0; row < 25; ++row) {
    for (int column = 0; column < 80; ++column) {
      const int index = row * 80 + column;
      const int tile = tvram->peek(static_cast<std::uint64_t>(index));
      const int attr = tvram->peek(static_cast<std::uint64_t>(0x800 + index));
      const int bank = tvram->peek(static_cast<std::uint64_t>(0x1000 + index));
      const int gfx = (attr & 0x38) | (bank & 0xC0);
      char character = ' ';
      if ((gfx == 0x80 || gfx == 0xc0) && ((tile & 3) == 0)) {
        const int glyph = ((bank & 0x3f) << 8) | tile;
        if (glyph >= 0xD04 && glyph < 0xD04 + 26 * 4 && ((glyph - 0xD04) & 3) == 0) {
          character = static_cast<char>('A' + (glyph - 0xD04) / 4);
        } else if (glyph >= 0xD84 && glyph < 0xD84 + 26 * 4 && ((glyph - 0xD84) & 3) == 0) {
          character = static_cast<char>('a' + (glyph - 0xD84) / 4);
        } else if (glyph >= 0xCC0 && glyph < 0xCC0 + 10 * 4 && ((glyph - 0xCC0) & 3) == 0) {
          character = static_cast<char>('0' + (glyph - 0xCC0) / 4);
        } else if (glyph == 0xCB4) {
          character = '-';
        } else if (glyph == 0xCB8) {
          character = '.';
        } else if (glyph == 0xCA8) {
          character = '*';
        }
      }
      out += character;
    }
    out += '\n';
  }
  return out;
}

void insert_software(host::Session& session, std::size_t slot, const std::string& zip) {
  const auto path = kSoftwareList / zip;
  if (!std::filesystem::exists(path)) {
    SKIP("Missing local software " << zip);
  }
  auto* bay = session.core().service<emu::MediaBay>();
  for (auto& file : host::read_media_files(path, *bay, slot)) {
    session.insert_media(slot, std::move(file.data), file.name, file.path);
  }
}

std::unique_ptr<host::Session> basic(const std::string& zip = "basicv2.zip", const std::string& model = "mz2500") {
  auto session = boot(model);
  insert_software(*session, 0, zip);
  run(*session, 2000);
  return session;
}

TEST_CASE("MZ-2500 BASIC-M25 boots from disk and answers PRINT 6*7 (local)", "[mz2500][mz2500basic]") {
  for (const std::string zip : {"basicv1.zip", "basicv2.zip"}) {
    DYNAMIC_SECTION(zip) {
      auto session = basic(zip);
      INFO(screen(*session));
      REQUIRE(screen(*session).find("Ok") != std::string::npos);
      command(*session, "PRINT 6*7");
      INFO(screen(*session));
      CHECK(screen(*session).find("42") != std::string::npos);
      const auto state = session->save_state();
      run(*session, 5);
      const auto expected = session->digest();
      session->load_state(state);
      run(*session, 5);
      CHECK(session->digest() == expected);
    }
  }
}

TEST_CASE("MZ-2520 boots BASIC-M25 and answers PRINT 6*7 (local)", "[mz2500][mz2520]") {
  auto session = basic("basicv2.zip", "mz2520");
  INFO(screen(*session));
  REQUIRE(screen(*session).find("Ok") != std::string::npos);
  command(*session, "PRINT 6*7");
  INFO(screen(*session));
  CHECK(screen(*session).find("42") != std::string::npos);
}

TEST_CASE("MZ-2500 BASIC graphics draw lines, points and circles with the palette (local)", "[mz2500][mz2500video]") {
  auto session = basic();
  command(*session, "CLS");
  command(*session, "PSET (100,100),7");
  command(*session, "LINE (0,0)-(319,199),4");
  command(*session, "CIRCLE (160,100),50,7");
  run(*session, 30);
  INFO(screen(*session));
  REQUIRE(screen(*session).find("Ok") != std::string::npos);
  const auto view = session->core().video();
  REQUIRE(view.width == 640);
  REQUIRE(view.height == 200);
  int green = 0, non_black = 0;
  std::set<std::uint32_t> colours;
  std::set<std::uint32_t> colours_without_text;
  for (int y = 100; y < view.height; ++y) { // below the text rows
    const auto row = view.row(y);
    for (int x = 0; x < view.width; ++x) {
      const auto pixel = row[x];
      if (pixel != 0xFF000000u) {
        ++non_black;
        colours.insert(pixel);
        if (pixel == 0xFF007700u) {
          ++green;
        }
      }
    }
  }
  INFO("non-black " << non_black << " green " << green << " colours " << colours.size());
  CHECK(non_black > 200);
  CHECK(green > 50); // BASIC's palette entry 4 for the green line
  CHECK(colours.size() >= 2);
  const auto state = session->save_state();
  run(*session, 5);
  const auto expected = session->digest();
  session->load_state(state);
  run(*session, 5);
  CHECK(session->digest() == expected);
}

TEST_CASE("MZ-2500 BASIC-M25 saves to disk and loads on a fresh machine (local)", "[mz2500][mz2500save]") {
  auto session = basic();
  command(*session, "10 PRINT 6*7");
  command(*session, "SAVE \"TEST42\"");
  run(*session, 600);
  INFO(screen(*session));
  REQUIRE(screen(*session).find("Ok") != std::string::npos);
  const auto written = session->written_media();
  REQUIRE(written.size() == 1);
  REQUIRE(written[0].image.size() > 600000);

  auto restored = boot();
  restored->insert_media(0, written[0].image, written[0].name);
  run(*restored, 2000);
  command(*restored, "LOAD \"TEST42\"");
  run(*restored, 500);
  command(*restored, "RUN");
  run(*restored, 40);
  INFO(screen(*restored));
  CHECK(screen(*restored).find("42") != std::string::npos);
}

std::unique_ptr<host::Session> boot_rom(std::vector<std::uint8_t> rom) {
  const auto& factory = cores::mz2500_factory();
  host::SessionOptions options;
  options.firmware = [rom = std::move(rom)](std::string_view id) -> std::optional<std::vector<std::uint8_t>> {
    if (id == "mz2500.ipl") {
      return rom;
    }
    return std::nullopt;
  };
  emu::SettingsValues sync(factory.sync_schema());
  return std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
}

void collect_audio(host::Session& session, int frames, std::size_t& sample_frames, int& nonzero, int& peak) {
  const auto input = session.make_input();
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(input, {false, true});
    const auto samples = session.core().audio().samples;
    sample_frames += samples.size() / 2;
    for (const auto sample : samples) {
      if (sample != 0) {
        ++nonzero;
      }
      peak = std::max(peak, std::abs(static_cast<int>(sample)));
    }
  }
}

void load_rom(std::vector<std::uint8_t>& rom, std::size_t offset, std::initializer_list<int> bytes) {
  for (const int byte : bytes) {
    rom[offset++] = static_cast<std::uint8_t>(byte);
  }
}

TEST_CASE("MZ-2500 the graphics RAM's own banks go past the window for all planes", "[mz2500][mz2500video]") {
  const auto& factory = cores::mz2500_factory();
  std::vector<std::uint8_t> ipl(0x8000, 0xFF);
  constexpr std::uint8_t kProgram[] = {
      0x3E, 0x07, 0xD3, 0xB4,       // the last of the eight windows
      0x3E, 0x22, 0xD3, 0xB5,       // is the red plane's first bank
      0x3E, 0x3C, 0x32, 0x05, 0xE0, // LD (E005),3C, with every register of the drawing hardware nought
      0x3A, 0x05, 0xE0,             // LD A,(E005)
      0x32, 0x00, 0x80,             // LD (8000),A
      0x18, 0xFE,
  };
  std::copy(std::begin(kProgram), std::end(kProgram), ipl.begin());
  host::SessionOptions options;
  options.firmware = [&](std::string_view id) -> std::optional<std::vector<std::uint8_t>> {
    return id == "mz2500.ipl" ? std::optional(ipl) : std::nullopt;
  };
  host::Session session(factory, emu::SettingsValues(factory.sync_schema()),
                        emu::SettingsValues(factory.settings_schema()), options);
  run(session, 1);
  auto* memory = session.core().service<emu::MemoryDomains>();
  CHECK(memory->find("CGRAM")->peek(0x4005) == 0x3C);
  CHECK(memory->find("CGRAM")->peek(0x0005) == 0x00);
  CHECK(memory->find("RAM")->peek(0x8000) == 0x3C);
}

TEST_CASE("MZ-2500 beeper (PPI PC2) and YM2203 SSG reach the audio output", "[mz2500][mz2500sound]") {
  SECTION("beeper") {
    std::vector<std::uint8_t> rom(0x8000, 0x00);
    // PPI all outputs, then toggle PC2 with a delay loop forever.
    load_rom(rom, 0, {0x3E, 0x80, 0xD3, 0xE3, 0x3E, 0x04, 0xD3, 0xE2, 0x01, 0x64, 0x00, 0x0B, 0x78, 0xB1, 0x20,
                      0xFB, 0x3E, 0x00, 0xD3, 0xE2, 0x01, 0x64, 0x00, 0x0B, 0x78, 0xB1, 0x20, 0xFB, 0x18, 0xE6});
    auto session = boot_rom(std::move(rom));
    std::size_t sample_frames = 0;
    int nonzero = 0, peak = 0;
    collect_audio(*session, 30, sample_frames, nonzero, peak);
    CAPTURE(sample_frames, nonzero, peak);
    CHECK(sample_frames > 20000);
    CHECK(nonzero > 100);
    CHECK(peak > 0);
  }
  SECTION("YM2203 SSG tone") {
    std::vector<std::uint8_t> rom(0x8000, 0x00);
    // SSG channel A: period 255, volume 15, tone A enabled (reg 7 = 3Eh), then spin.
    load_rom(rom, 0,
             {0x3E, 0x00, 0xD3, 0xC8, 0x3E, 0xFF, 0xD3, 0xC9, 0x3E, 0x01, 0xD3, 0xC8, 0x3E, 0x00, 0xD3, 0xC9, 0x3E,
              0x08, 0xD3, 0xC8, 0x3E, 0x0F, 0xD3, 0xC9, 0x3E, 0x07, 0xD3, 0xC8, 0x3E, 0x3E, 0xD3, 0xC9, 0x18, 0xFE});
    auto session = boot_rom(std::move(rom));
    std::size_t sample_frames = 0;
    int nonzero = 0, peak = 0;
    collect_audio(*session, 60, sample_frames, nonzero, peak);
    CAPTURE(sample_frames, nonzero, peak);
    CHECK(nonzero > 1000);
    CHECK(peak > 100);
  }
}

TEST_CASE("MZ-2500 600 frames give ten seconds of 48 kHz stereo audio", "[mz2500][mz2500sound]") {
  std::vector<std::uint8_t> rom(0x8000, 0x00);
  load_rom(rom, 0, {0x18, 0xFE});
  auto session = boot_rom(std::move(rom));
  std::size_t sample_frames = 0;
  int nonzero = 0, peak = 0;
  collect_audio(*session, 600, sample_frames, nonzero, peak);
  CAPTURE(sample_frames);
  CHECK(sample_frames >= 480000);
  CHECK(sample_frames <= 483000);
}

TEST_CASE("MZ-2500 runs Arion from the software list to its title (local)", "[mz2500][mz2500game]") {
  if (!std::filesystem::exists(kSoftwareList / "arion.zip")) {
    SKIP("Missing local Arion disk");
  }
  auto session = boot();
  int opn_writes = 0;
  auto* hooks = session->core().service<emu::ExecHooks>();
  hooks->set_port_write_hook([&](std::uint64_t port, std::uint8_t) {
    if ((port & 0xFF) == 0xC8 || (port & 0xFF) == 0xC9) {
      ++opn_writes;
    }
  });
  insert_software(*session, 0, "arion.zip");
  const auto input = session->make_input();
  std::size_t sample_frames = 0;
  int nonzero = 0, peak = 0;
  for (int frame = 0; frame < 1800; ++frame) {
    session->run_frame(input, {true, true});
  }
  const auto state = session->save_state();
  for (int frame = 0; frame < 1800; ++frame) {
    session->run_frame(input, {true, true});
    const auto samples = session->core().audio().samples;
    sample_frames += samples.size() / 2;
    for (const auto sample : samples) {
      if (sample != 0) {
        ++nonzero;
      }
      peak = std::max(peak, std::abs(static_cast<int>(sample)));
    }
  }
  const auto view = session->core().video();
  std::set<std::uint32_t> colours;
  int non_black = 0;
  for (int y = 0; y < view.height; ++y) {
    const auto row = view.row(y);
    for (int x = 0; x < view.width; ++x) {
      colours.insert(row[x]);
      if (row[x] != 0xFF000000u) {
        ++non_black;
      }
    }
  }
  CAPTURE(opn_writes, sample_frames, nonzero, peak, colours.size(), non_black, view.width, view.height);
  CHECK(screen(*session).size() > 0);
  CHECK(colours.size() >= 4);
  CHECK(non_black > view.width * view.height / 4);
  CHECK(opn_writes > 0);
  CHECK(nonzero > 0);
  session->load_state(state);
  run(*session, 2);
  const auto digest_a = session->digest();
  session->load_state(state);
  run(*session, 2);
  CHECK(session->digest() == digest_a);
}

TEST_CASE("MZ-2500 opens the Excite Bike D88 software-list image (local)", "[mz2500][mz2500game]") {
  if (!std::filesystem::exists(kSoftwareList / "excitbik.zip")) {
    SKIP("Missing local Excite Bike disk");
  }
  auto session = boot();
  insert_software(*session, 0, "excitbik.zip");
  run(*session, 2000);

  const auto view = session->core().video();
  std::set<std::uint32_t> colours;
  int non_black = 0;
  for (int y = 0; y < view.height; ++y) {
    const auto row = view.row(y);
    for (int x = 0; x < view.width; ++x) {
      colours.insert(row[x]);
      if (row[x] != 0xFF000000u) {
        ++non_black;
      }
    }
  }
  CAPTURE(colours.size(), non_black, view.width, view.height);
  CHECK(screen(*session).size() > 0);
  CHECK(colours.size() >= 4);
  CHECK(non_black > view.width * view.height / 20);
}

TEST_CASE("MZ-2500 boots the TOSEC Cross Chase disk to its title (local)", "[mz2500][mz2500game]") {
  std::filesystem::path image;
  if (std::filesystem::exists(kTosec)) {
    for (const auto& entry : std::filesystem::recursive_directory_iterator(kTosec)) {
      if (entry.path().filename() == "Cross Chase (2021-05-13)(Caruso, Fabrizio).dsk") {
        image = entry.path();
      }
    }
  }
  if (image.empty()) {
    SKIP("Missing local Cross Chase disk");
  }
  auto session = boot();
  auto* bay = session->core().service<emu::MediaBay>();
  for (auto& file : host::read_media_files(image, *bay, 0)) {
    session->insert_media(0, std::move(file.data), file.name, file.path);
  }
  run(*session, 2000);
  const auto view = session->core().video();
  int non_black = 0;
  for (int y = 0; y < view.height; ++y) {
    const auto row = view.row(y);
    for (int x = 0; x < view.width; ++x) {
      if (row[x] != 0xFF000000u) {
        ++non_black;
      }
    }
  }
  CAPTURE(non_black, view.width, view.height);
  CHECK(non_black > 500);
  const auto state = session->save_state();
  run(*session, 5);
  const auto expected = session->digest();
  session->load_state(state);
  run(*session, 5);
  CHECK(session->digest() == expected);
}

TEST_CASE("MZ-2500: what a program writes to the tape is recorded", "[mz2500][mz2500tape]") {
  std::vector<std::uint8_t> rom(0x8000, 0);
  load_rom(rom, 0, {0x3E, 0x82, 0xD3, 0xE3,                         // the 8255: A and C out
                    0x3E, 0x00, 0xD3, 0xE0, 0x3E, 0x04, 0xD3, 0xE0, // PLAY
                    0x3E, 0x00, 0xD3, 0xE2, 0x01, 0xE8, 0x03, 0x0B, 0x78, 0xB1, 0x20, 0xFB, 0x3E,
                    0x80, 0xD3, 0xE2, 0x01, 0xE8, 0x03, 0x0B, 0x78, 0xB1, 0x20, 0xFB, 0x18, 0xDE});
  auto session = boot_rom(std::move(rom));
  auto* deck = session->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  const auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  session->insert_media(2, blank->image, "blank.csw");
  press(*session, "Record Tape");
  REQUIRE(deck->tape_recording());
  run(*session, 300);
  press(*session, "Stop Tape");
  const auto bay = session->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  const auto recorded = bay->written(2, 0);
  REQUIRE(recorded.has_value());
  const auto blocks = devices::read_csw(recorded->image);
  REQUIRE(blocks.size() == 1);
  const auto& periods = blocks[0].periods;
  REQUIRE(periods.size() >= 8);
  const auto regular = std::ranges::count_if(std::span(periods).subspan(2, periods.size() - 4), [&](auto period) {
    return std::abs(static_cast<int>(period) - static_cast<int>(periods[2])) < 200;
  });
  CHECK(regular + 4 > static_cast<std::ptrdiff_t>(periods.size() - 4)); // the program's loop, as it was written
}

TEST_CASE("MZ-2500 IPL cassette loader reads an MZT tape into RAM", "[mz2500][mz2500tape]") {
  // An MZT file: 128-byte header (type 1, name, 16-bit little-endian size at 18, load/exec address)
  // and a 16-byte payload.
  std::vector<std::uint8_t> mzt(128 + 16, 0);
  mzt[0] = 1;
  const std::string name = "TEST";
  std::copy(name.begin(), name.end(), mzt.begin() + 1);
  for (int i = 13; i < 18; ++i) {
    mzt[static_cast<std::size_t>(i)] = 0x0d;
  }
  mzt[18] = 16;
  mzt[21] = 0x16;
  mzt[23] = 0x16;
  mzt[24] = 1;
  mzt[25] = 1;
  const std::vector<std::uint8_t> payload = {0xC3, 0x00, 0x00, 0xDE, 0xAD, 0xBE, 0xEF, 0x11,
                                             0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99};
  std::copy(payload.begin(), payload.end(), mzt.begin() + 128);
  auto session = boot();
  session->insert_media(2, mzt, "test.mzt");
  const auto* tape = session->core().service<emu::TapeDeckStatus>();
  REQUIRE(tape != nullptr);
  REQUIRE(tape->loaded());
  CHECK(tape->block_details().size() == 2);
  run(*session, 2000);
  auto input = session->make_input();
  input.set_pressed(session->controller().find_button("Key C").value(), true);
  for (int frame = 0; frame < 20; ++frame) {
    session->run_frame(input, {false, true});
  }
  run(*session, 2000);
  auto* ram = session->core().service<emu::MemoryDomains>()->find("RAM");
  REQUIRE(ram != nullptr);
  for (std::size_t i = 0; i < payload.size(); ++i) {
    INFO("byte " << i);
    CHECK(ram->peek(0x4000 + i) == payload[i]);
  }
}

} // namespace
