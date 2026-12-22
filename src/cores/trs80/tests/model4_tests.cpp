// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The TRS-80 Model 4 and Model 4P: BASIC, the memory maps and banks, the 80 x 24 screen, the clock and its RTC, the
// sound bit, and TRSDOS 6 and its programs from disk (local firmware and media).

#include "cores/registry.h"
#include "cores/trs80/keyboard.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;

namespace {

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
const std::filesystem::path kVarious =
    kLocal / "trs80/model4/Tandy Radio Shack TRS-80 Model 4 - Various (TOSEC-v2014-06-27)";
const std::filesystem::path kGames =
    kLocal / "trs80/model4/Tandy Radio Shack TRS-80 Model 4 - Games (TOSEC-v2023-06-14)";
const std::filesystem::path kLodeRunner =
    kGames / "Lode Runner (2010-02-11)(tcdev)(AU)(preview)[RC2]/Lode Runner (2010-02-11)(tcdev)(AU)(preview)[RC2].dsk";
const std::filesystem::path kTrsdos6 =
    kVarious / "BASICG v1.01.00 (1984)(Microsoft)[DSK]/bascg101.dmk"; // a TRSDOS 6 system disk

std::unique_ptr<host::Session> boot(const std::string& model,
                                    std::initializer_list<std::pair<const char*, const char*>> settings = {}) {
  const auto* factory = cores::find_core("trs80");
  REQUIRE(factory != nullptr);
  static host::FirmwareManager firmware(kLocal / "firmware", {});
  host::SessionOptions options;
  options.firmware = firmware.provider(factory->firmware());
  const char* needed = model == "Model4P" ? "trs80.m4pboot" : "trs80.m4";
  if (!options.firmware(needed)) {
    SKIP("the local TRS-80 firmware is absent (" << needed << ")");
  }
  emu::SettingsValues sync(factory->sync_schema());
  sync.set("model", model);
  for (const auto& [key, value] : settings) {
    sync.set_from_string(key, value);
  }
  return std::make_unique<host::Session>(*factory, sync, emu::SettingsValues(factory->settings_schema()), options);
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void insert_disk(host::Session& session, const std::filesystem::path& path) {
  if (!std::filesystem::exists(path)) {
    SKIP("missing local disk: " << path.string());
  }
  const auto slots = session.core().service<emu::MediaBay>()->slots();
  for (std::size_t i = 0; i < slots.size(); ++i) {
    if (slots[i].id == "disk1" || slots[i].id == "disk" || slots[i].id == "disk0") {
      session.insert_media(i, read_file(path), path.filename().string());
      return;
    }
  }
  FAIL("no disk slot");
}

void run(host::Session& session, int frames) {
  const auto idle = session.make_input();
  for (int i = 0; i < frames; ++i) {
    session.run_frame(idle);
  }
}

emu::MemoryDomain& domain(host::Session& session, std::string_view name) {
  auto* found = session.core().service<emu::MemoryDomains>()->find(name);
  REQUIRE(found != nullptr);
  return *found;
}

// The screen's characters, as text of `columns` to a line.
std::string screen(host::Session& session, int columns) {
  auto& memory = domain(session, "Video RAM");
  const int rows = columns == 80 ? 24 : 16;
  std::string text;
  for (int row = 0; row < rows; ++row) {
    for (int column = 0; column < columns; ++column) {
      const int code = memory.peek(static_cast<std::uint64_t>(row * columns + column)) & 0x7F;
      text += code >= 0x20 && code < 0x7F ? static_cast<char>(code) : ' ';
    }
    text += '\n';
  }
  return text;
}

bool wait_for(host::Session& session, int columns, std::string_view wanted, int frames) {
  for (int i = 0; i < frames; ++i) {
    run(session, 1);
    if (screen(session, columns).find(wanted) != std::string::npos) {
      return true;
    }
  }
  return false;
}

void press(host::Session& session, std::initializer_list<std::string> names, int frames = 6) {
  auto input = session.make_input();
  for (const auto& name : names) {
    const auto button = session.controller().find_button(name);
    REQUIRE(button.has_value());
    input.set_pressed(*button, true);
  }
  for (int i = 0; i < frames; ++i) {
    session.run_frame(input);
  }
  run(session, 4);
}

void type(host::Session& session, std::string_view text) {
  for (const char c : text) {
    switch (c) {
    case '\n':
      press(session, {"Key Enter"});
      break;
    case ' ':
      press(session, {"Key Space"});
      break;
    case '*':
      press(session, {"Key Shift", "Key Colon"});
      break;
    case ':':
      press(session, {"Key Colon"});
      break;
    case '/':
      press(session, {"Key Slash"});
      break;
    default:
      press(session, {std::string("Key ") + c});
      break;
    }
  }
}

// The Model III ROM's prompts: Cass ? and Memory Size?, each answered with ENTER.
void to_basic(host::Session& session) {
  auto input = session.make_input();
  input.set_pressed(*session.controller().find_button("Key Break"), true);
  for (int i = 0; i < 30; ++i) {
    session.run_frame(input);
  }
  REQUIRE(wait_for(session, 64, "Cass ?", 600));
  press(session, {"Key Enter"});
  REQUIRE(wait_for(session, 64, "Memory Size?", 600));
  press(session, {"Key Enter"});
  REQUIRE(wait_for(session, 64, "READY", 600));
}

// Puts a machine-code program in RAM and runs it, from a machine at BASIC's prompt.
void execute(host::Session& session, std::initializer_list<int> code, int frames = 2) {
  auto& bus = domain(session, "System Bus");
  std::uint64_t address = 0x6FF0;
  while (address < 0x7000) {
    bus.poke(address++, 0x00); // NOPs, for an instruction the frame's end left half done, which moves PC as it finishes
  }
  for (const int byte : code) {
    bus.poke(address++, static_cast<std::uint8_t>(byte));
  }
  REQUIRE(session.core().service<emu::Debuggable>()->set_register("PC", 0x6FF8));
  run(session, frames);
}

} // namespace

TEST_CASE("TRS-80 Model 4: BASIC boots and answers a typed line (local)", "[trs80][model4][local]") {
  auto session = boot("Model4", {{"disk_drives", "None"}});
  to_basic(*session);
  type(*session, "PRINT 6*7\n");
  run(*session, 30);
  INFO(screen(*session, 64));
  CHECK(screen(*session, 64).find(" 42 ") != std::string::npos);
  const auto rate = session->core().refresh_rate();
  CHECK(std::abs(static_cast<double>(rate.num) / static_cast<double>(rate.den) - 60.0) < 0.001);
}

TEST_CASE("TRS-80 Model 4: the four memory maps (local)", "[trs80][model4][local]") {
  auto session = boot("Model4", {{"disk_drives", "None"}});
  to_basic(*session);
  // For each map: OUT (&84),map; LD A,&A0+map; LD (0),A; LD (&3C10),A; LD (&F810),A; then back to map 0.
  // (interrupts off: the ROM's handlers go with the ROM)
  execute(*session, {0xF3, 0x3E, 0x01, 0xD3, 0x84, 0x3E, 0xA1, 0x32, 0x00, 0x00, 0x32, 0x10, 0x3C, // map II
                     0x3E, 0x03, 0xD3, 0x84, 0x3E, 0xA3, 0x32, 0x00, 0x3C, 0x32, 0x00, 0xF8,       // map IV
                     0x3E, 0x02, 0xD3, 0x84, 0x3E, 0xA2, 0x32, 0x00, 0xF8,                         // map III
                     0x3A, 0x00, 0x00, 0x32, 0x00, 0x71,                                           // RAM at 0
                     0x3A, 0x00, 0x3C, 0x32, 0x01, 0x71,                                           // RAM at &3C00
                     0x3E, 0x03, 0xD3, 0x84, 0x3A, 0x00, 0xF8, 0x32, 0x02, 0x71, // RAM under the video
                     0xAF, 0xD3, 0x84, 0x3A, 0x00, 0x00, 0x32, 0x03, 0x71,       // the ROM again
                     0x18, 0xFE});
  auto& bus = domain(*session, "System Bus");
  auto& video = domain(*session, "Video RAM");
  CHECK(bus.peek(0x7100) == 0xA1);
  CHECK(bus.peek(0x7101) == 0xA3);
  CHECK(bus.peek(0x7102) == 0xA3);
  CHECK(bus.peek(0x7103) == 0xF3); // DI, the ROM's first byte
  CHECK(video.peek(0x10) == 0xA1);
  CHECK(video.peek(0x00) == 0xA2);
}

TEST_CASE("TRS-80 Model 4: 128K is reached through either half of the map (local)", "[trs80][model4][local]") {
  auto session = boot("Model4", {{"disk_drives", "None"}, {"model4_memory", "128"}});
  to_basic(*session);
  // The upper half (&8000) as banks 2 and 3, then as itself.
  execute(*session, {0xF3, 0x3E, 0x11, 0x32, 0x00, 0x90,       // own RAM
                     0x3E, 0x20, 0xD3, 0x84, 0x32, 0x00, 0x90, // bank 2
                     0x3E, 0x30, 0xD3, 0x84, 0x32, 0x00, 0x90, // bank 3
                     0x3E, 0x20, 0xD3, 0x84, 0x3A, 0x00, 0x90, 0x32, 0x00, 0x71, 0x3E, 0x30, 0xD3, 0x84, 0x3A, 0x00,
                     0x90, 0x32, 0x01, 0x71, 0xAF, 0xD3, 0x84, 0x3A, 0x00, 0x90, 0x32, 0x02, 0x71, 0x18, 0xFE});
  auto& bus = domain(*session, "System Bus");
  CHECK(bus.peek(0x7100) == 0x20);
  CHECK(bus.peek(0x7101) == 0x30);
  CHECK(bus.peek(0x7102) == 0x11);
}

TEST_CASE("TRS-80 Model 4: 80 x 24 text and reverse video (local)", "[trs80][model4][local]") {
  auto session = boot("Model4", {{"disk_drives", "None"}});
  to_basic(*session);
  CHECK(session->core().video().width == 640);
  const auto lit = [&] {
    const auto video = session->core().video();
    int total = 0;
    for (int y = 0; y < video.height; ++y) {
      for (const auto pixel : video.row(y)) {
        total += (pixel & 0x00FFFFFF) != 0 ? 1 : 0;
      }
    }
    return total;
  };
  // Map III and 80 columns; the whole 2K filled with a character; then reverse video.
  const auto fill = [&](int options, int character) {
    execute(*session, {0xF3, 0x3E, options, 0xD3, 0x84, 0x21,      0x00, 0xF8, 0x11, 0x01,
                       0xF8, 0x01, 0xFF,    0x07, 0x36, character, 0xED, 0xB0, 0x18, 0xFE},
            3);
    return lit();
  };
  const int plain = fill(0x06, 'A');
  const auto video = session->core().video();
  CHECK(video.width == 800);
  CHECK(video.height == 288);
  const int inverse = fill(0x0E, 'A' | 0x80);
  CAPTURE(plain, inverse);
  CHECK(plain > 80 * 24 * 10);
  CHECK(plain + inverse == 640 * 240); // each dot is lit in one or the other
  CHECK(fill(0x0E, 'A') == plain);
}

TEST_CASE("TRS-80 Model 4: the graphics board draws and counts (local)", "[trs80][model4][local]") {
  auto session = boot("Model4", {{"disk_drives", "None"}, {"graphics_board", "true"}});
  to_basic(*session);
  // 80 columns; X 1, Y 2, shown, X down after a write: &FF, &0F; then Y up after a read, twice, the second byte kept
  execute(*session, {0xF3, 0x3E, 0x04, 0xD3, 0x84, 0x3E, 0x01, 0xD3, 0x80, 0x3C, 0xD3, 0x81, 0x3E, 0xBF, 0xD3,
                     0x83, 0x3E, 0xFF, 0xD3, 0x82, 0x3E, 0x0F, 0xD3, 0x82, 0xAF, 0xD3, 0x80, 0x3E, 0xD3, 0xD3,
                     0x83, 0xDB, 0x82, 0x32, 0x00, 0x71, 0xDB, 0x82, 0x32, 0x01, 0x71, 0x18, 0xFE},
          3);
  auto& bus = domain(*session, "System Bus");
  CHECK(bus.peek(0x7100) == 0x0F);
  CHECK(bus.peek(0x7101) == 0x00);
  const auto video = session->core().video();
  REQUIRE(video.width == 800);
  const auto line = video.row(2 + (video.height - 240) / 2);
  for (int x = 0; x < 640; ++x) {
    CAPTURE(x);
    REQUIRE(((line[static_cast<std::size_t>(80 + x)] & 0x00FFFFFF) != 0) == (x >= 4 && x < 16));
  }
  const auto state = session->save_state();
  domain(*session, "Graphics RAM").poke(2 * 128, 0x00);
  session->load_state(state);
  CHECK(domain(*session, "Graphics RAM").peek(2 * 128) == 0x0F);
}

TEST_CASE("TRS-80 Model 4: the graphics board scrolls and mixes with the text (local)", "[trs80][model4][local]") {
  auto session = boot("Model4", {{"disk_drives", "None"}, {"graphics_board", "true"}});
  to_basic(*session);
  domain(*session, "Graphics RAM").poke(2 * 128 + 1, 0xFF);
  // 64 columns; shown; the picture from byte 1 of line 2
  execute(*session,
          {0xF3, 0xAF, 0xD3, 0x84, 0x3E, 0x03, 0xD3, 0x83, 0x3E, 0x01, 0xD3, 0x8C, 0x3E, 0x02, 0xD3, 0x8D, 0x18, 0xFE},
          1);
  const auto lit = [&](int left) {
    const auto video = session->core().video();
    const auto line = video.row((video.height - (left == 80 ? 240 : 192)) / 2);
    std::string dots;
    for (int x = 0; x < 24; ++x) {
      dots += (line[static_cast<std::size_t>(left + x)] & 0x00FFFFFF) != 0 ? '#' : '.';
    }
    return dots;
  };
  auto& text = domain(*session, "Video RAM");
  text.poke(0, 0xBF);
  text.poke(1, 0xBF);
  text.poke(2, 0x20);
  run(*session, 1);
  CHECK(session->core().video().width == 800); // 640 dots, though the text has 64 columns
  CHECK(lit(80) == "########................");
  execute(*session, {0xF3, 0x3E, 0x01, 0xD3, 0x8E, 0x18, 0xFE}, 1);
  text.poke(0, 0xBF);
  text.poke(1, 0xBF);
  text.poke(2, 0x20);
  run(*session, 1);
  CHECK(session->core().video().width == 640);
  CHECK(lit(64) == "........########........"); // the graphics reverse the first block of the text
}

TEST_CASE("TRS-80 Model 4: Lode Runner draws on the graphics board (local)", "[trs80][model4][local]") {
  auto session = boot("Model4", {{"model4_memory", "128"}, {"graphics_board", "true"}});
  insert_disk(*session, kLodeRunner);
  REQUIRE(wait_for(*session, 80, "Date", 1500));
  run(*session, 60);
  type(*session, "12/22/86\n");
  REQUIRE(wait_for(*session, 80, "Time", 600));
  run(*session, 60);
  type(*session, "\n");
  REQUIRE(wait_for(*session, 80, "LS-DOS Ready", 1500));
  type(*session, "LR\n");
  // Its title, which ends a little to the right of the game's own screen, in the board's 640 dots. The program leaves the
  // text at 64 columns.
  int left = 0;
  int right = 0;
  int count = 0;
  for (int wait = 0; wait < 300 && (right < 80 + 550 || count <= 10000); ++wait) {
    run(*session, 10);
    const auto video = session->core().video();
    left = video.width;
    right = 0;
    count = 0;
    for (int y = 0; y < video.height; ++y) {
      const auto line = video.row(y);
      for (int x = 0; x < video.width; ++x) {
        if ((line[static_cast<std::size_t>(x)] & 0x00FFFFFF) != 0) {
          left = std::min(left, x);
          right = std::max(right, x);
          ++count;
        }
      }
    }
    if (left < 80 + 64) {
      right = 0; // the text's screen
    }
  }
  CAPTURE(left, right, count);
  CHECK(session->core().video().width == 800);
  CHECK(count > 10000);
  CHECK(right >= 80 + 550);
  CHECK(right < 80 + 640);
}

TEST_CASE("TRS-80 Model 4: the fast clock doubles the speed and the RTC (local)", "[trs80][model4][local]") {
  const auto count = [](int port_ec) {
    auto session = boot("Model4", {{"disk_drives", "None"}});
    to_basic(*session);
    // OUT (&EC),n; LD HL,0; loop: INC HL; LD (&7100),HL; JR loop
    execute(*session, {0xF3, 0x3E, port_ec, 0xD3, 0xEC, 0x21, 0x00, 0x00, 0x23, 0x22, 0x00, 0x71, 0x18, 0xFA}, 20);
    auto& bus = domain(*session, "System Bus");
    return bus.peek(0x7100) | (bus.peek(0x7101) << 8);
  };
  const int slow = count(0x00);
  const int fast = count(0x40);
  CAPTURE(slow, fast);
  // 34 T-states a loop, three of them opcode fetches (the fast clock stretches each by two of its own).
  CHECK(std::abs(slow - 20 * 67'584 / (2 * 34)) < 200);
  CHECK(std::abs(fast - 20 * 67'584 / (34 + 3 * 2)) < 400);
}

TEST_CASE("TRS-80 Model 4: the sound port makes a tone (local)", "[trs80][model4][local]") {
  auto session = boot("Model4", {{"disk_drives", "None"}});
  to_basic(*session);
  // XOR 1; OUT (&90),A; LD B,0; DJNZ $; JR loop
  execute(*session, {0xF3, 0xAF, 0xEE, 0x01, 0xD3, 0x90, 0x06, 0x00, 0x10, 0xFE, 0x18, 0xF6}, 3);
  int crossings = 0;
  int last = 0;
  std::size_t samples = 0;
  const auto idle = session->make_input();
  for (int i = 0; i < 60; ++i) {
    session->run_frame(idle);
    const auto audio = session->core().audio().samples;
    samples += audio.size() / 2;
    for (std::size_t n = 0; n < audio.size(); n += 2) {
      if (std::abs(static_cast<int>(audio[n])) > 200) {
        const int sign = audio[n] > 0 ? 1 : -1;
        crossings += sign != last ? 1 : 0;
        last = sign;
      }
    }
  }
  CHECK(samples >= 47'999);
  CHECK(samples <= 48'001);
  // 2.02752 MHz over 3,366 T-states a change.
  CHECK(std::abs(crossings - 602) < 10);
}

TEST_CASE("TRS-80 Model 4: state and determinism (local)", "[trs80][model4][local]") {
  for (const char* model : {"Model4", "Model4P"}) {
    CAPTURE(model);
    auto first = boot(model);
    insert_disk(*first, kTrsdos6);
    run(*first, 200);
    const auto state = first->save_state();
    run(*first, 200);
    auto second = boot(model);
    insert_disk(*second, kTrsdos6);
    run(*second, 400);
    CHECK(first->digest() == second->digest());
    auto third = boot(model);
    insert_disk(*third, kTrsdos6);
    third->load_state(state);
    CHECK(third->save_state() == state);
    run(*third, 200);
    CHECK(third->digest() == first->digest());
  }
}

TEST_CASE("TRS-80 Model 4 and 4P: TRSDOS 6 boots and lists its disk (local)", "[trs80][model4][local]") {
  for (const char* model : {"Model4", "Model4P"}) {
    CAPTURE(model);
    auto session = boot(model);
    insert_disk(*session, kTrsdos6);
    const bool date = wait_for(*session, 80, "Date", 1500);
    run(*session, 60); // until it takes keys
    INFO(screen(*session, 80));
    REQUIRE(date);
    type(*session, "12/22/86\n");
    const bool ready = wait_for(*session, 80, "TRSDOS Ready", 1500);
    INFO(screen(*session, 80));
    REQUIRE(ready);
    type(*session, "DIR\n");
    const bool listed = wait_for(*session, 80, "Drive :0", 1500);
    INFO(screen(*session, 80));
    CHECK(listed);
  }
}

TEST_CASE("TRS-80 Model 4: the on-screen keyboard has every key (local)", "[trs80][model4][local]") {
  auto session = boot("Model4");
  std::vector<std::string> shown;
  for (const auto& row : session->core().service<emu::OnScreenKeyboard>()->keyboard_layout()) {
    for (const auto& key : row.keys) {
      if (!key.control.empty()) {
        CAPTURE(key.control);
        CHECK(session->controller().find_button(key.control).has_value());
        shown.push_back(key.control);
      }
    }
  }
  for (const char* wanted : {"Key Control", "Key Caps", "Key F1", "Key F2", "Key F3", "Key Break", "Key Clear"}) {
    CAPTURE(wanted);
    CHECK(std::ranges::find(shown, wanted) != shown.end());
  }
}

// A survey (hidden): each local Model 4 disk's screen after a while, for looking at the machine.
TEST_CASE("TRS-80 Model 4: survey the disks", "[.trs80m4survey]") {
  std::vector<std::filesystem::path> disks;
  for (const auto& root : {kVarious, kGames}) {
    for (const auto& entry : std::filesystem::recursive_directory_iterator(root)) {
      const auto extension = entry.path().extension().string();
      if (extension == ".dmk" || extension == ".DSK" || extension == ".dsk" || extension == ".DMK") {
        disks.push_back(entry.path());
      }
    }
  }
  for (const auto& disk : disks) {
    std::fprintf(stderr, "==== %s ====\n", disk.filename().string().c_str());
    try {
      auto session = boot("Model4");
      insert_disk(*session, disk);
      run(*session, 900);
      const bool wide = session->core().video().width == 800;
      std::fprintf(stderr, "(%s)\n%s\n", wide ? "80" : "64", screen(*session, wide ? 80 : 64).c_str());
    } catch (const std::exception& error) {
      std::fprintf(stderr, "%s\n", error.what());
    }
  }
}
