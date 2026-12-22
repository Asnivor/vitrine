// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/mz/mz.h"
#include "host/firmware/firmware_manager.h"
#include "host/media/media_files.h"
#include "host/session.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <filesystem>
#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace vitrine;
const auto kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";

constexpr std::uint8_t kFontRow = 0xf0; // the right half of each cell, as bit 0 is the leftmost dot

// An MZ-1500 whose monitor is `program` and whose characters are all half a block.
std::unique_ptr<host::Session> bare_machine(const std::vector<std::uint8_t>& program, bool ram_file = false) {
  const auto& factory = cores::mz_factory();
  host::SessionOptions options;
  options.firmware = [&](std::string_view id) {
    std::vector<std::uint8_t> rom(id == "mz.1500" ? 10240 : 4096, id == "mz.1500" ? 0 : kFontRow);
    if (id == "mz.1500") {
      std::copy(program.begin(), program.end(), rom.begin());
    }
    return rom;
  };
  emu::SettingsValues sync(factory.sync_schema());
  sync.set("model", std::string("MZ-1500"));
  sync.set("ram_file", ram_file);
  return std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
}

std::unique_ptr<host::Session> machine() {
  const auto& factory = cores::mz_factory();
  static host::FirmwareManager manager(kLocal / "firmware", {});
  host::SessionOptions options;
  options.firmware = manager.provider(factory.firmware());
  if (!options.firmware("mz.1500") || !options.firmware("mz.700jcg")) {
    SKIP("Missing local MZ-1500 firmware");
  }
  emu::SettingsValues sync(factory.sync_schema());
  sync.set("model", std::string("MZ-1500"));
  return std::make_unique<host::Session>(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
}

void run(host::Session& session, int frames) {
  const auto input = session.make_input();
  for (int frame = 0; frame < frames; ++frame) {
    session.run_frame(input, {frame == frames - 1, true});
  }
}

// The first eight dots of the picture as palette numbers: the only cell that isn't black is the first.
std::string first_cell(host::Session& session) {
  const auto view = session.core().video();
  for (int y = 0; y < view.height; ++y) {
    for (int x = 0; x + 8 <= view.width; ++x) {
      if ((view.pixels[y * view.pitch + x] & 0xffffff) != 0) {
        std::string cell;
        for (int dot = 0; dot < 8; ++dot) {
          const auto pixel = view.pixels[y * view.pitch + x + dot];
          cell += static_cast<char>('0' + ((pixel & 0x8000) != 0 ? 4 : 0) + ((pixel & 0x800000) != 0 ? 2 : 0) +
                                    ((pixel & 0x80) != 0 ? 1 : 0));
        }
        return cell;
      }
    }
  }
  return {};
}

void insert_quick_disks(host::Session& session, std::initializer_list<const char*> names) {
  auto* bay = session.core().service<emu::MediaBay>();
  for (const char* name : names) {
    const auto path = kLocal / "mz/unicard/unicard_mz-1500_sd-sample_v2/MZQ" / name;
    if (!std::filesystem::exists(path)) {
      SKIP("Missing local Quick Disk " << name);
    }
    for (auto& file : host::read_media_files(path, *bay, 1)) {
      bay->add(1, std::move(file.data), file.name);
    }
  }
  bay->select(1, 0);
}

void press(host::Session& session, std::initializer_list<const char*> names) {
  auto input = session.make_input();
  for (const char* name : names) {
    input.set_pressed(session.controller().find_button(name).value(), true);
  }
  for (int frame = 0; frame < 6; ++frame) {
    session.run_frame(input);
  }
  run(session, 6);
}

void type(host::Session& session, std::string_view text) {
  for (const char c : text) {
    const auto name = c == ' ' ? std::string("Key SPACE") : std::string("Key ") + c;
    press(session, {name.c_str()});
  }
}

// The text page: display codes for A-Z at 1, a-z at &81 and 0-9 at &20.
std::string screen(host::Session& session) {
  const auto* video = session.core().service<emu::MemoryDomains>()->find("VRAM");
  std::string text;
  for (int cell = 0; cell < 1000; ++cell) {
    const int code = video->peek(static_cast<std::size_t>(cell)) & 0x7f;
    text += code == 0 ? ' '
            : code <= 26 ? static_cast<char>('A' + code - 1)
            : code >= 0x20 && code <= 0x29 ? static_cast<char>('0' + code - 0x20)
                                           : '.';
    if (cell % 40 == 39) {
      text += '\n';
    }
  }
  return text;
}

} // namespace

TEST_CASE("MZ-1500 runs at the NTSC rate its clock routine counts", "[mz][mz1500]") {
  auto session = bare_machine({0x76});
  CHECK(session->core().refresh_rate().to_double() == Catch::Approx(59.923).margin(0.001));
  const auto result = session->run_frame(session->make_input());
  CHECK(result.cycles == 228 * 262);
}

TEST_CASE("MZ-1500 tiles take their block, enable and priority from the second screen", "[mz][mz1500]") {
  // Owner's Manual pp.73-78. Tile 5 of block III in plane 2 has its middle four dots set.
  const auto picture = [](std::uint8_t tile_attribute, std::uint8_t priority) {
    auto session = bare_machine({
        0x3e, 0x02, 0xd3, 0xe5,                               // LD A,2; OUT (E5),A: plane P1
        0x21, 0x28, 0xe0, 0x06, 0x08,                         // LD HL,E028; LD B,8
        0x36, 0x3c, 0x23, 0x10, 0xfb,                         // the tile's eight rows
        0xd3, 0xe6,                                           // back to the video memory
        0x3e, 0x71, 0x32, 0x00, 0xd8,                         // white on blue
        0x3e, 0x05, 0x32, 0x00, 0xd4,                         // tile 5 in the first cell
        0x3e, tile_attribute, 0x32, 0x00, 0xdc,               //
        0x3e, priority, 0xd3, 0xf0, 0x76,                     //
    });
    run(*session, 3);
    return first_cell(*session);
  };
  CHECK(picture(0x88, 0x01) == "11227777"); // the first screen's dots in front
  CHECK(picture(0x88, 0x03) == "11222277"); // the tile in front
  CHECK(picture(0x88, 0x02) == "11117777"); // the second screen off
  CHECK(picture(0x80, 0x03) == "11117777"); // the cell's tile off
  CHECK(picture(0x48, 0x03) == "11117777"); // block II is empty
}

TEST_CASE("MZ-1500 opens its character ROM and its RAM file", "[mz][mz1500]") {
  const std::vector<std::uint8_t> program{
      0xaf, 0xd3, 0xe5, 0x3a, 0x00, 0xd0, 0xd3, 0xe6, 0x32, 0x00, 0x14, // the character ROM at D000
      0x01, 0xeb, 0x12, 0x3e, 0xff, 0xed, 0x79,                         // LD BC,12EB; OUT (C),FF: address 12FF
      0x3e, 0x55, 0xd3, 0xea, 0x3e, 0x66, 0xd3, 0xea,                   // two bytes across a page
      0x3e, 0xff, 0xed, 0x79,                                           //
      0xdb, 0xea, 0x32, 0x01, 0x14, 0xdb, 0xea, 0x32, 0x02, 0x14, 0x76, // and back
  };
  for (const bool fitted : {true, false}) {
    auto session = bare_machine(program, fitted);
    run(*session, 1);
    const auto* memory = session->core().service<emu::MemoryDomains>()->main_memory();
    CHECK(memory->peek(0x1400) == kFontRow);
    CHECK(memory->peek(0x1401) == (fitted ? 0x55 : 0xff));
    CHECK(memory->peek(0x1402) == (fitted ? 0x66 : 0xff));
    const auto state = session->save_state();
    run(*session, 2);
    const auto digest = session->digest();
    session->load_state(state);
    run(*session, 2);
    CHECK(session->digest() == digest);
  }
}

TEST_CASE("MZ-1500 boots Quick Disk BASIC and answers a typed line (local)", "[mz][mz1500][local]") {
  auto session = machine();
  insert_quick_disks(*session, {"QDisk-5Z001_74.mzq"});
  run(*session, 500);
  INFO(screen(*session));
  REQUIRE(screen(*session).find("READY") != std::string::npos);
  type(*session, "PRINT 6");
  press(*session, {"Key \\"}); // the asterisk's key
  type(*session, "7");
  const auto state = session->save_state();
  press(*session, {"Key CR"});
  run(*session, 30);
  INFO(screen(*session));
  CHECK(screen(*session).find("\n 42") != std::string::npos);
  const auto digest = session->digest();
  session->load_state(state);
  press(*session, {"Key CR"});
  run(*session, 30);
  CHECK(session->digest() == digest);
}

TEST_CASE("MZ-1500 starts Flappy from both sides of its Quick Disk (local)", "[mz][mz1500][local]") {
  auto session = machine();
  insert_quick_disks(*session, {"Flappy_A.mzq", "Flappy_B.mzq"});
  run(*session, 300); // side A asks for side B and a key
  session->core().service<emu::MediaBay>()->select(1, 1);
  run(*session, 60);
  press(*session, {"Key SPACE"});
  run(*session, 900);
  const auto view = session->core().video();
  std::array<int, 8> colours{};
  for (int y = 0; y < view.height; ++y) {
    for (int x = 0; x < view.width; ++x) {
      const auto pixel = view.pixels[y * view.pitch + x];
      ++colours[((pixel & 0x8000) != 0 ? 4 : 0) + ((pixel & 0x800000) != 0 ? 2 : 0) + ((pixel & 0x80) != 0 ? 1 : 0)];
    }
  }
  CHECK(std::count_if(colours.begin(), colours.end(), [](int count) { return count > 100; }) >= 5);
}
