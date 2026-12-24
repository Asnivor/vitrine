// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Aleste 520EX: its mapper, its addresses' two orders, its colours, its finer modes' clocks, and its firmware. Its
// ROMs and disks are local.

#include "cores/amstradcpc/tests/cpc_test_support.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace cpc_test;
using cores::cpc::AlesteBoard;

namespace {

std::filesystem::path aleste_firmware(const char* name) { return local_dir() / "firmware" / "amstradcpc" / name; }

bool have_aleste_firmware() {
  return std::filesystem::exists(aleste_firmware("al512.bin")) &&
         std::filesystem::exists(aleste_firmware("rfcoldat.bin"));
}

// An Aleste that runs `code` from the bottom of its own ROM, with every upper ROM empty.
cores::cpc::Config synthetic(const std::vector<std::uint8_t>& code) {
  cores::cpc::Config config;
  config.model = cores::cpc::Model::Aleste520;
  config.crtc_type = 0;
  config.ram_banks = 7;
  config.power_on_zeroed = true;
  config.os_rom = code;
  config.os_rom.resize(0x4000, 0);
  config.basic_rom.assign(0x4000, 0xFF);
  // the listing's two tables, as far as the tests use them: ink &4B (bright white) and the 64 colours in order
  config.colour_rom.assign(AlesteBoard::kColourRomSize, 0);
  config.colour_rom[0x14B] = 0x3F;
  for (int colour = 0; colour < 64; ++colour) {
    const int swapped = (colour & 0x0C) | ((colour & 3) << 4) | (colour >> 4);
    config.colour_rom[static_cast<std::size_t>(0x540 + colour)] = static_cast<std::uint8_t>(swapped);
  }
  return config;
}

// OUT (BC),value for each pair, by LD BC,nn : LD A,n : OUT (C),A.
std::vector<std::uint8_t> outs(std::initializer_list<std::pair<int, int>> writes) {
  std::vector<std::uint8_t> code = {0xF3};
  for (const auto& [port, value] : writes) {
    for (const int byte : {0x01, port & 0xFF, port >> 8, 0x3E, value, 0xED, 0x79}) {
      code.push_back(static_cast<std::uint8_t>(byte));
    }
  }
  return code;
}

void stop(std::vector<std::uint8_t>& code) {
  code.push_back(0x18);
  code.push_back(0xFE);  // JR $
}

// The CRTC as the makers' manual sets it for modes 2 and 3 (a 312-line field), and the port, mapper and pens.
std::vector<std::uint8_t> high_resolution_program(int mode) {
  constexpr int kRegisters[] = {0x6B, 0x50, 0x52, 0x8E, 0x26, 0x00, 0x19, 0x1E, 0x00, 0x07, 0x00, 0x00, 0x00, 0x00};
  std::vector<std::uint8_t> code = {0xF3};
  const auto out = [&](int port, int value) {
    for (const int byte : {0x01, port & 0xFF, port >> 8, 0x3E, value, 0xED, 0x79}) {
      code.push_back(static_cast<std::uint8_t>(byte));
    }
  };
  int number = 0;
  for (const int value : kRegisters) {
    out(0xBCFF, number++);
    out(0xBDFF, value);
  }
  out(0xFABF, 0x0F);  // both high-resolution lines, the mapper, the picture on
  out(0x7FFF, 0x80 | 0x08 | mode);
  for (int pen = 0; pen < 16; ++pen) {
    out(0x7FFF, pen);
    out(0x7FFF, 0x40 | (pen * 4 + (pen == 0 ? 0 : 3)));
  }
  out(0x7FFF, 0x10);
  out(0x7FFF, 0x40);
  // pages 0 and 1 at &4000 and &8000, filled with bytes that hold every pen: &1B, the low byte of their address
  out(0x7DFF, 0xC0);
  out(0x7EFF, 0xC1);
  for (const int byte : {0x21, 0x00, 0x40, 0x7D, 0x77, 0x23, 0x7C, 0xFE, 0xC0, 0x20, 0xF8}) {
    code.push_back(static_cast<std::uint8_t>(byte));  // LD HL,&4000 : loop: LD A,L : LD (HL),A : INC HL : ...
  }
  stop(code);
  return code;
}

std::set<std::uint32_t> colours_of(const cores::cpc::Machine& m) {
  std::set<std::uint32_t> colours;
  for (const auto c : m.monitor.picture()) {
    colours.insert(c & 0xFFFFFF);
  }
  return colours;
}

} // namespace

TEST_CASE("Aleste: the mapper's PROM and its registers", "[amstradcpc][aleste]") {
  AlesteBoard board({});
  const auto pages = [&] { return std::array<int, 4>{board.page(0), board.page(1), board.page(2), board.page(3)}; };
  const auto configuration = [&](int value) { board.write_page(0x7FFF, static_cast<std::uint8_t>(value)); };
  // the rows of the makers' listing of the MAPPER PROM
  configuration(0xC0);
  CHECK(pages() == std::array{0, 1, 2, 3});
  configuration(0xC1);
  CHECK(pages() == std::array{0, 1, 2, 7});
  configuration(0xC2);
  CHECK(pages() == std::array{4, 5, 6, 7});
  configuration(0xC3);
  CHECK(pages() == std::array{0, 3, 2, 7});
  configuration(0xC6);
  CHECK(pages() == std::array{0, 6, 2, 3});
  configuration(0xCD);
  CHECK(pages() == std::array{0, 9, 2, 3});
  configuration(0xD7);
  CHECK(pages() == std::array{0, 15, 2, 3});

  board.write_extend(0x04);
  for (int section = 0; section < 4; ++section) {
    board.write_page(static_cast<std::uint16_t>(0x7C00 + section * 0x100), static_cast<std::uint8_t>(0xDF - section));
  }
  CHECK(pages() == std::array{31, 30, 29, 28});
  CHECK((board.read_page(0x7DFF) & 0x1F) == 30);
}

TEST_CASE("Aleste: the high resolution's order of addresses", "[amstradcpc][aleste]") {
  // the makers' table: line 1 is 16384 on for the processor, 2048 on for the CPC's order of the same RAM
  CHECK(AlesteBoard::swap_address(0x4000) == 0x0800);
  CHECK(AlesteBoard::swap_address(0x0800) == 0x4000);
  CHECK(AlesteBoard::swap_address(0x7FFF) == 0x7FFF);
  CHECK(AlesteBoard::swap_address(0xB123) == 0xB123);

  AlesteBoard board({});
  board.write_extend(0x05);
  board.write_page(0x7C00, 0xC3);
  board.write_page(0x7D00, 0xC4);
  CHECK(board.section_swapped(0));
  CHECK_FALSE(board.section_swapped(1));  // only the video pages
  board.write_extend(0x04);
  CHECK_FALSE(board.section_swapped(0));
}

TEST_CASE("Aleste: the port and the timer's band", "[amstradcpc][aleste]") {
  CHECK(AlesteBoard::decodes_extend(0xFABF));
  CHECK_FALSE(AlesteBoard::decodes_extend(0xFA7E));  // the drives' motor
  CHECK_FALSE(AlesteBoard::decodes_extend(0xFB7F));  // the disk controller
  AlesteBoard board({});
  CHECK_FALSE(board.second_colours());
  board.write_timer(0xFABF, 0x92);  // channel 2, low byte, a one-shot
  CHECK_FALSE(board.second_colours());
  board.write_timer(0xFABE, 5);
  board.cursor(true);
  board.cursor(false);
  int lines = 0;
  for (int line = 0; line < 20; ++line) {
    board.hsync_falls();
    lines += board.second_colours() ? 1 : 0;
  }
  CHECK(lines == 5);
}

TEST_CASE("Aleste: its own modes run on the slower crystal and show their colours", "[amstradcpc][aleste]") {
  for (const int mode : {1, 3}) {
    CAPTURE(mode);
    cores::cpc::Machine m(synthetic(high_resolution_program(mode)));
    frames(m, 12);
    REQUIRE(m.ga.high_resolution());
    // 312 lines of 108 characters, two CPU cycles each
    CHECK(m.last_frame_cycles() == 312 * 108 * 2);
    // 20.2 ms of sound at 48 kHz
    m.execute_frame(true);
    const auto samples = m.end_audio_frame().size() / 2;
    CHECK(samples >= 969);
    CHECK(samples <= 972);
    const auto seen = colours_of(m);
    const auto count_pens = [&](int pens) {
      int found = 0;
      for (int pen = 1; pen < pens; ++pen) {
        const int code = pen * 4 + 3;
        const auto level = [&](int shift) { return static_cast<std::uint32_t>(((code >> shift) & 3) * 85); };
        found += seen.count((level(4) << 16) | (level(2) << 8) | level(0)) != 0 ? 1 : 0;
      }
      return found;
    };
    CHECK(count_pens(mode == 1 ? 4 : 16) == (mode == 1 ? 3 : 15));
    // 640 pixels are 48 us, 768 of the monitor's 16 to a microsecond (less a black pixel or two of the pattern's), and
    // both ends of them are within its window
    const int width = m.monitor.width();
    const auto* row = m.monitor.picture().data() + static_cast<std::ptrdiff_t>(m.monitor.height() / 2) * width;
    int left = width;
    int right = 0;
    for (int x = 0; x < width; ++x) {
      if ((row[x] & 0xFFFFFF) != 0) {
        left = std::min(left, x);
        right = std::max(right, x);
      }
    }
    CHECK(right - left > 750);
    CHECK(right - left < 772);
    CHECK(left > 8);
    CHECK(right < width - 1);
  }
}

TEST_CASE("Aleste: the picture is black until the port lets it through", "[amstradcpc][aleste]") {
  for (const bool shown : {false, true}) {
    auto code = outs({{0xFABF, shown ? 0x08 : 0x00}, {0x7FFF, 0x10}, {0x7FFF, 0x4B}});
    // a 312-line field with nothing but border
    constexpr std::array<std::pair<int, int>, 8> kField = {
        {{0, 63}, {1, 0}, {2, 46}, {3, 0x8E}, {4, 38}, {6, 25}, {7, 30}, {9, 7}}};
    for (const auto& [number, value] : kField) {
      const auto part = outs({{0xBCFF, number}, {0xBDFF, value}});
      code.insert(code.end(), part.begin(), part.end());
    }
    stop(code);
    cores::cpc::Machine m(synthetic(code));
    frames(m, 8);
    CHECK((white_box(m).w > 0) == shown);
    CHECK(m.last_frame_cycles() == 79872);
  }
}

TEST_CASE("Aleste: SHIFT at the start gives Amstrad's BASIC (local)", "[amstradcpc][aleste][local]") {
  if (!have_aleste_firmware()) {
    SKIP("the Aleste 520EX's ROMs are not here (tests/data/local/firmware/amstradcpc)");
  }
  auto s = boot("Aleste520EX");
  const auto shift = input_of(*s, {"Key SHIFT"});
  for (int i = 0; i < 150; ++i) {
    s->run_frame(shift);
  }
  run(*s, 100);
  const auto os = read_file(aleste_firmware("al512.bin"));
  INFO(screen_dump(ram_of(*s), os));
  CHECK(screen_contains(ram_of(*s), os, "Aleste 520EX"));
  CHECK(screen_contains(ram_of(*s), os, "Ready"));
  type(*s, "print 6*7");
  run(*s, 20);
  CHECK(screen_contains(ram_of(*s), os, "42"));
}

TEST_CASE("Aleste: MSX-DOS starts from its disk, and a state replays (local)", "[amstradcpc][aleste][local]") {
  const auto disk = local_dir() / "clones" / "aleste" / "alestedos-dev.dsk";
  if (!have_aleste_firmware() || !std::filesystem::exists(disk)) {
    SKIP("the Aleste 520EX's ROMs or disks are not here (tests/data/local)");
  }
  auto s = boot("Aleste520EX");
  s->insert_media(0, read_file(disk), "alestedos-dev.dsk");
  run(*s, 700);
  // MSX-DOS has loaded: its error message is in the system's pages
  const auto ram = ram_of(*s);
  const std::string text(ram.begin(), ram.end());
  CHECK(text.find("MSX-DOS") != std::string::npos);
  CHECK(text.find("COMMAND") != std::string::npos);
  const auto state = s->save_state();
  run(*s, 60);
  const auto after = ram_of(*s);
  s->load_state(state);
  run(*s, 60);
  CHECK(ram_of(*s) == after);
}
