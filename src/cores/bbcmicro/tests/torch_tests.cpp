// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Torch's Z80 Communicator: the card's two chips pass bytes each way (a program of our own in its ROM); on the BBC, *CPN
// brings CPN to its prompt, and it reads its discs and runs programs from them (local ROMs and discs).

#include "cores/bbcmicro/torch_card.h"
#include "cores/registry.h"
#include "cores/shared/tests/local_session.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace vitrine;

namespace {

const std::filesystem::path kLocal = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local";
const std::filesystem::path kDiscs = kLocal / "einstein2/torch";

using Settings = std::vector<std::pair<std::string, std::string>>;

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::unique_ptr<host::Session> boot(const Settings& settings = {}) {
  const auto* f = cores::find_core("bbcmicro");
  REQUIRE(f != nullptr);
  static host::FirmwareManager firmware(kLocal / "firmware/bbc", std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions options;
  options.firmware = firmware.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set_from_string("second_processor", "TorchZ80");
  for (const auto& [key, value] : settings) {
    sync.set_from_string(key, value);
  }
  return cores::start_or_skip(*f, sync, options);
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

void type(host::Session& s, const std::string& text) {
  for (const char c : text) {
    auto in = s.make_input();
    const auto press = [&](const std::string& control) {
      const auto button = s.controller().find_button(control);
      REQUIRE(button.has_value());
      in.set_pressed(*button, true);
    };
    if (c == '*') {
      press("Key SHIFT");
      press("Key Colon");
    } else if (c == '\n') {
      press("Key RETURN");
    } else if (c == ' ') {
      press("Key SPACE");
    } else {
      press(std::string("Key ") + c);
    }
    for (int i = 0; i < 4; ++i) {
      s.run_frame(in);
    }
    run(s, 4);
  }
}

// The text on the screen in mode 7, or in modes 0 and 3 by the shapes of OS 1.20's characters.
std::string screen(host::Session& s) {
  constexpr std::uint64_t kMode = 0x355, kTopLeft = 0x350;
  static const auto font = read_file(kLocal / "firmware/bbc/OS12.ROM");
  auto& ram = *s.core().service<emu::MemoryDomains>()->main_memory();
  const int mode = ram.peek(kMode) & 7;
  const bool teletext = mode == 7;
  const int start = teletext ? 0x7C00 : mode == 3 ? 0x4000 : 0x3000;
  const int length = teletext ? 0x400 : 0x8000 - start;
  const int columns = teletext ? 40 : 80, rows = mode == 0 ? 32 : 25, cell = teletext ? 1 : 8;
  const int top = ram.peek(kTopLeft) | ram.peek(kTopLeft + 1) << 8;
  const auto byte = [&](int offset) {
    return ram.peek(static_cast<std::uint64_t>(start + (top - start + offset + length) % length));
  };
  std::string text;
  for (int row = 0; row < rows; ++row) {
    for (int column = 0; column < columns; ++column) {
      const int at = (row * columns + column) * cell;
      if (teletext) {
        const int c = byte(at) & 0x7F;
        text += c >= ' ' && c < 0x7F ? static_cast<char>(c) : ' ';
        continue;
      }
      char found = '?';
      for (int c = ' '; c < 0x7F && found == '?'; ++c) {
        bool same = true;
        for (int line = 0; line < 8 && same; ++line) {
          same = byte(at + line) == font[static_cast<std::size_t>((c - ' ') * 8 + line)];
        }
        if (same) {
          found = static_cast<char>(c);
        }
      }
      text += found;
    }
    text += '\n';
  }
  return text;
}

void insert(host::Session& s, const char* name) {
  const auto path = kDiscs / name;
  if (!std::filesystem::exists(path)) {
    SKIP(name << " is not in tests/data/local/einstein2/torch");
  }
  s.core().service<emu::MediaBay>()->insert(0, read_file(path), name);
}

} // namespace

TEST_CASE("Torch Z80 Communicator: a byte each way through the VIA and the 8255", "[bbcmicro][torch]") {
  std::vector<std::uint8_t> rom(0x2000, 0);
  // each byte that comes goes back, one higher
  const std::uint8_t program[] = {0x3E, 0xAE, 0xD3, 0x03,             // LD A,&AE: OUT (3),A   mode 1, A out, B in
                                  0xDB, 0x02, 0xE6, 0x02, 0x28, 0xFA, // IN A,(2): AND 2: JR Z   until a byte is there
                                  0xDB, 0x01, 0x3C, 0xD3, 0x00,       // IN A,(1): INC A: OUT (0),A
                                  0x18, 0xF3};                        // JR to the wait
  std::copy(std::begin(program), std::end(program), rom.begin());
  cores::bbc::TorchCard card(rom);
  const auto wait = [&](int ticks) {
    for (int i = 0; i < ticks; ++i) {
      card.tick();
    }
  };
  constexpr int kPortB = 0, kPortA = 1, kDirectionB = 2, kControl = 12, kFlags = 13;
  constexpr int kByteThere = 0x02, kByteTaken = 0x10; // CA1 and CB1
  wait(5); // the VIA's lines go high after its reset, long before a program sets them
  card.host_write(kDirectionB, 0xFF);
  card.host_write(kControl, 0xAA); // pulses on CA2 and CB2, as MCP has them
  wait(50);
  for (const int value : {0x41, 0x00, 0xFE}) {
    INFO(value);
    card.host_read(kPortB); // (clears CB1's flag)
    card.host_write(kPortB, static_cast<std::uint8_t>(value));
    CHECK((card.host_read(kFlags) & kByteThere) == 0);
    wait(100);
    CHECK((card.host_read(kFlags) & kByteTaken) != 0);
    CHECK((card.host_read(kFlags) & kByteThere) != 0);
    CHECK(card.host_read(kPortA) == value + 1);
    wait(5);
    CHECK((card.host_read(kFlags) & kByteThere) == 0);
  }
  // &FEF0 resets the Z80, which comes back to its wait
  card.host_read(0x10);
  wait(50);
  card.host_write(kPortB, 7);
  wait(100);
  CHECK(card.host_read(kPortA) == 8);
}

TEST_CASE("Torch Z80 Communicator: *CPN reaches its prompt on each machine it is made for (local)",
          "[bbcmicro][torch][local]") {
  const std::vector<Settings> machines{
      Settings{}, Settings{{"disc_interface", "Acorn8271"}}, Settings{{"machine", "BPlus"}}, Settings{{"machine", "Master128"}}};
  for (const auto& settings : machines) {
    auto s = boot(settings);
    INFO((settings.empty() ? std::string("Model B") : settings.front().second));
    insert(*s, "standard_utilities_2.0.dsd");
    run(*s, 150);
    const auto start = screen(*s);
    INFO(start);
    CHECK(start.find("BASIC") != std::string::npos);
    type(*s, "*CPN\n");
    // the disc's AUTOBOOT.SUB sets the colours and the function keys, then asks for the date
    run(*s, 900);
    const auto cpn = screen(*s);
    INFO(cpn);
    CHECK(cpn.find("SoftKeys") != std::string::npos);
    CHECK(cpn.find("Do you wish to change this?") != std::string::npos);
  }
}

TEST_CASE("Torch Z80 Communicator: a program runs from its disc, and a savestate replays it (local)",
          "[bbcmicro][torch][local]") {
  auto s = boot();
  insert(*s, "bbcbasic.dsd");
  run(*s, 150);
  type(*s, "*CPN\n");
  run(*s, 400);
  type(*s, "BBCBASIC\n");
  run(*s, 600);
  const auto basic = screen(*s);
  INFO(basic);
  CHECK(basic.find("Russell") != std::string::npos);
  const auto state = s->save_state();
  type(*s, "PRINT 6*7\n");
  run(*s, 50);
  const auto answer = screen(*s);
  INFO(answer);
  CHECK(answer.find("42") != std::string::npos);
  const auto expected = s->digest();

  auto again = boot();
  insert(*again, "bbcbasic.dsd");
  again->load_state(state);
  type(*again, "PRINT 6*7\n");
  run(*again, 50);
  CHECK(again->digest() == expected);
}

TEST_CASE("Torch Z80 Communicator: a two-sided .ssd, its sides one after the other, starts (local)",
          "[bbcmicro][torch][local]") {
  auto s = boot();
  insert(*s, "torch_system_1.7.ssd");
  run(*s, 150);
  type(*s, "*CPN\n");
  run(*s, 400);
  type(*s, "DIR\n");
  run(*s, 200);
  const auto text = screen(*s);
  INFO(text);
  CHECK(text.find("POKEDISC") != std::string::npos);
}
