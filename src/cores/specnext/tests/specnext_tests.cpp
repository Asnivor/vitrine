// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/tests/test_machine.h"
#include "cores/specnext/copper.h"
#include "cores/specnext/divmmc.h"
#include "cores/specnext/memory.h"
#include "cores/specnext/multiface.h"
#include "cores/specnext/sprites.h"
#include "cores/specnext/video.h"
#include "devices/storage/sd_card/fat32_card.h"
#include "devices/storage/snapshot/nex/nex.h"
#include "host/media/media_files.h"
#include "support/temp_path.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace vitrine {
namespace {

using cores::specnext::Copper;
using cores::specnext::DivMmc;
using cores::specnext::Memory;
using cores::specnext::Multiface;
using cores::specnext::Palette;
using cores::specnext::Sprites;
using cores::specnext::Video;
using cores::testing::TestMachine;

constexpr std::size_t kHeader = 512;
constexpr std::size_t kBank = 0x4000;

// A .nex program of one bank, number 2, which is at &8000 and starts there.
std::vector<std::uint8_t> program(std::initializer_list<std::uint8_t> code) {
  std::vector<std::uint8_t> image(kHeader + kBank);
  const std::string mark = "NextV1.2";
  std::copy(mark.begin(), mark.end(), image.begin());
  image[9] = 1;     // bank
  image[11] = 4;    // border
  image[12] = 0xFE; // SP = &BFFE
  image[13] = 0xBF;
  image[15] = 0x80; // PC = &8000
  image[18 + 2] = 1;
  image[139] = 3; // at &C000
  std::copy(code.begin(), code.end(), image.begin() + kHeader);
  return image;
}

// Runs a program that ends by going round for ever.
TestMachine start(std::initializer_list<std::uint8_t> code) {
  TestMachine machine("specnext", "next");
  machine.insert("program", program(code), "test.nex");
  machine.run(60);
  return machine;
}

// A card with ROMs of our own in the places of NextZXOS's. The first ROM waits for divMMC, which comes in with the
// first instruction, starts the card with one command, keeps its answer at &8000 and goes out again. The button's NMI
// counts at &8003.
std::vector<std::uint8_t> card_with_roms() {
  std::vector<std::uint8_t> system(0x10000);
  const auto put = [](std::vector<std::uint8_t>& rom, std::size_t at, std::initializer_list<std::uint8_t> code) {
    std::ranges::copy(code, rom.begin() + static_cast<std::ptrdiff_t>(at));
  };
  put(system, 0x0000, {0xF3, 0x76});       // DI, and a HALT that only shows without divMMC
  put(system, 0x0100, {0x3E, 0x77,         // LD A,&77
                       0x32, 0x02, 0x80,   // LD (&8002),A
                       0x31, 0x00, 0x90,   // LD SP,&9000
                       0x18, 0xFE});       // JR $
  std::vector<std::uint8_t> divmmc(0x2000);
  put(divmmc, 0x0001, {0xC3, 0x00, 0x02}); // JP &0200
  put(divmmc, 0x0067, {0x21, 0x03, 0x80,   // LD HL,&8003
                       0x34,               // INC (HL)
                       0xED, 0x45});       // RETN
  put(divmmc, 0x0200, {0x3E, 0xFE,         // LD A,&FE
                       0xD3, 0xE7,         // OUT (&E7),A
                       0x21, 0x40, 0x02,   // LD HL,&0240
                       0x01, 0xEB, 0x06,   // LD BC,&06EB
                       0xED, 0xB3,         // OTIR
                       0xDB, 0xEB,         // IN A,(&EB): what came with the last byte
                       0x32, 0x00, 0x80,   // LD (&8000),A
                       0xDB, 0xEB,         // IN A,(&EB)
                       0x32, 0x01, 0x80,   // LD (&8001),A
                       0x21, 0x00, 0x01,   // LD HL,&0100
                       0xE5,               // PUSH HL
                       0xC3, 0xFA, 0x1F}); // JP &1FFA
  put(divmmc, 0x0240, {0x40, 0, 0, 0, 0, 0x95});
  put(divmmc, 0x1FFA, {0xC9});             // RET, after which divMMC is out
  const std::vector<devices::CardFile> files{{"machines/next/enNextZX.rom", system},
                                             {"machines/next/enNxtmmc.rom", divmmc}};
  return devices::make_fat32_card(files);
}

} // namespace

TEST_CASE("The Next's memory: pages, the paging ports and Layer 2's windows", "[specnext]") {
  Memory memory;
  memory.power_on();
  memory.write(0xC000, 0x11);
  CHECK(memory.ram()[0] == 0x11);
  CHECK(memory.page(2) == 0x0A);

  memory.set_page(6, 0x0A); // the screen's page a second time
  memory.write(0xC123, 0x22);
  CHECK(memory.read(0x4123) == 0x22);
  CHECK(memory.shows(0xC123));

  memory.write_7ffd(7);
  CHECK(memory.page(6) == 14);
  memory.write_dffd(2); // bank 16 more than the port's
  CHECK(memory.page(6) == 46);
  memory.write_7ffd(0x20);
  CHECK(memory.locked());
  memory.write_7ffd(3);
  CHECK(memory.page(6) == 32);
  memory.unlock();
  CHECK_FALSE(memory.locked());

  memory.set_page(7, 0xFE); // no page: nothing there
  memory.write(0xE000, 0x33);
  CHECK(memory.read(0xE000) == 0xFF);

  memory.write_123b(0x01); // writes to the lowest 16K go to bank 8
  memory.write(0x0000, 0x44);
  CHECK(memory.ram()[8 * kBank] == 0x44);
}

TEST_CASE("The Next's lowest 16K: divMMC, the Multiface and the setting up", "[specnext]") {
  Memory memory;
  memory.power_on();
  memory.load_rom(0, std::vector<std::uint8_t>(Memory::kRomSize, 0x10));
  memory.load_rom(3, std::vector<std::uint8_t>(Memory::kRomSize, 0x13));
  memory.load_rom(4, std::vector<std::uint8_t>(Memory::kPageSize, 0x14));
  memory.load_rom(5, std::vector<std::uint8_t>(Memory::kPageSize, 0x15));
  memory.load_boot_rom(std::vector<std::uint8_t>(Memory::kPageSize, 0x0B));
  CHECK(memory.read(0x0000) == 0x10);
  CHECK_FALSE(memory.rom3(0x0000));
  memory.write_1ffd(0x04);
  memory.write_7ffd(0x10);
  CHECK(memory.read(0x3000) == 0x13);
  CHECK(memory.rom3(0x3000));

  memory.set_divmmc(true, false, 5);
  CHECK(memory.read(0x0000) == 0x14);
  CHECK(memory.rom3(0x0000));
  memory.write(0x2000, 0x55);
  memory.set_divmmc(true, false, 3);
  memory.write(0x2000, 0x33);
  memory.set_divmmc(true, true, 3);
  memory.write(0x2000, 0x99);
  memory.write(0x0000, 0x99);
  CHECK(memory.read(0x0000) == 0x33);
  CHECK(memory.read(0x2000) == 0x33);
  memory.set_divmmc(true, true, 5);
  CHECK(memory.read(0x2000) == 0x55);

  memory.set_multiface(true);
  CHECK(memory.read(0x0000) == 0x15);
  memory.write(0x2001, 0x66);
  CHECK(memory.read(0x2001) == 0x66);
  memory.set_multiface(false);
  memory.set_divmmc(false, false, 0);

  memory.set_boot_rom(true);
  CHECK(memory.read(0x3FFF) == 0x0B);
  memory.set_boot_rom(false);
  memory.set_config(true, 3); // the last ROM's place, to be written
  memory.write(0x0000, 0x44);
  memory.set_config(false, 0);
  CHECK(memory.read(0x0000) == 0x44);
}

TEST_CASE("The Next's divMMC comes in by itself, and goes out", "[specnext]") {
  constexpr DivMmc::EntryPoints kUsual{0x83, 0x01, 0x00, 0xCD};
  DivMmc divmmc;
  divmmc.reset();
  const auto fetch = [&](std::uint16_t address, bool rom3, const DivMmc::EntryPoints& entries) {
    divmmc.begin_fetch(address, entries, rom3);
    const bool during = divmmc.in();
    divmmc.end_fetch();
    return during;
  };
  CHECK_FALSE(fetch(0x0000, false, kUsual)); // after the fetch
  CHECK(divmmc.in());
  CHECK(fetch(0x1FFA, false, kUsual)); // likewise
  CHECK_FALSE(divmmc.in());

  fetch(0x0008, false, kUsual); // only over the 48K's ROM
  CHECK_FALSE(divmmc.in());
  fetch(0x0008, true, kUsual);
  CHECK(divmmc.in());
  divmmc.leave();
  fetch(0x0010, true, kUsual);
  CHECK_FALSE(divmmc.in());
  CHECK(fetch(0x3D00, true, kUsual)); // with the fetch
  divmmc.leave();
  CHECK(fetch(0x0010, false, {0x04, 0x04, 0x04, 0x00}));
  divmmc.leave();

  fetch(0x0066, true, kUsual);
  CHECK_FALSE(divmmc.in());
  divmmc.press_button();
  fetch(0x0066, false, kUsual);
  CHECK(divmmc.in());
  divmmc.leave();

  divmmc.write(0xF5);
  CHECK(divmmc.read() == 0xC5);
  divmmc.write(0x02);
  CHECK(divmmc.ram_for_rom());
  CHECK_FALSE(divmmc.in());
  divmmc.release_ram();
  CHECK(divmmc.read() == 0x02);
}

TEST_CASE("The Next's Multiface: its button and its ports", "[specnext]") {
  Multiface multiface;
  multiface.reset();
  multiface.read_port(multiface.port_in());
  CHECK_FALSE(multiface.in()); // hidden
  multiface.press();
  multiface.fetch_nmi();
  CHECK(multiface.in());
  multiface.read_port(multiface.port_out());
  CHECK_FALSE(multiface.in());
  multiface.read_port(multiface.port_in());
  CHECK(multiface.in());
  multiface.leave();
  CHECK_FALSE(multiface.in());
  multiface.write_port(0x3F);
  CHECK_FALSE(multiface.answers());
}

TEST_CASE("The Next starts the operating system on its card", "[specnext]") {
  TestMachine machine("specnext", "next");
  machine.insert("sd", card_with_roms(), "card.img");
  machine.run(5);
  CHECK(machine.peek(0x8000) == 0xFF); // the card's answer comes a byte after its command
  CHECK(machine.peek(0x8001) == 0x01);
  CHECK(machine.peek(0x8002) == 0x77);
  CHECK(machine.peek(0x0000) == 0xF3); // divMMC is out
  CHECK(machine.peek(0x8003) == 0);
  machine.press({"Drive Button"});
  CHECK(machine.peek(0x8003) == 1);
  machine.press({"Drive Button"});
  CHECK(machine.peek(0x8003) == 2);
  machine.press({"Reset"});
  CHECK(machine.peek(0x8002) == 0x77);
}

TEST_CASE("The Next starts NextZXOS, and a state halfway", "[specnext]") {
  const std::filesystem::path card = cores::testing::kLocalData / "specnext" / "sd" / "cspect-next-1gb.img";
  if (!std::filesystem::exists(card)) {
    SKIP("Local software is missing: " << card.string());
  }
  TestMachine machine("specnext", "next");
  machine.session().insert_media_file(machine.slot("sd"), card, "cspect-next-1gb.img");
  machine.run(100);
  const auto state = machine.session().save_state();
  machine.run(700);
  CHECK(machine.lit_pixels() > 1000);
  const auto picture = machine.picture();
  machine.session().load_state(state);
  machine.run(700);
  CHECK(machine.rows_changed(picture) == 0);
}

TEST_CASE("The Next's copper waits for the beam and writes registers", "[specnext]") {
  Copper copper;
  std::size_t at = 0;
  for (const int value : {0x40, 0x07, 0x80, 0x10, 0x41, 0x55, 0xFF, 0xFF}) { // MOVE, WAIT line 16, MOVE, WAIT for ever
    copper.write_list(at++, static_cast<std::uint8_t>(value));
  }
  std::vector<std::pair<int, std::int64_t>> moves;
  const auto wait = [](int line, int /*column*/, std::int64_t now) {
    return line >= 312 ? Copper::kNever : std::max<std::int64_t>(now, line * 100);
  };
  const auto move = [&](std::uint8_t number, std::uint8_t /*value*/, std::int64_t when) {
    moves.emplace_back(number, when);
  };
  copper.set_mode(Copper::kFromStart, 10);
  copper.run_to(1000, wait, move);
  REQUIRE(moves.size() == 1);
  CHECK(copper.due() == 1600);
  copper.run_to(5000, wait, move);
  REQUIRE(moves.size() == 2);
  CHECK(moves[0] == std::pair<int, std::int64_t>(0x40, 10));
  CHECK(moves[1].first == 0x41);
  CHECK(moves[1].second >= 1600);
  CHECK(copper.due() == Copper::kNever);
}

TEST_CASE("The Next's sprites: size, a sprite beside its anchor, and two that touch", "[specnext]") {
  constexpr std::uint8_t kTransparent = 0xE3;
  Sprites sprites;
  sprites.reset();
  sprites.select(0);
  for (int pixel = 0; pixel < 256; ++pixel) {
    sprites.write_pattern(pixel % 16 == 15 ? kTransparent : 0x42);
  }
  for (const int value : {40, 50, 0, 0xC0, 0x08,    // twice as wide, a composite anchor
                          60, 1, 0, 0xC0, 0x40}) {  // 60 to the right, one line down
    sprites.write_attribute(static_cast<std::uint8_t>(value));
  }
  Sprites::Line line{};
  sprites.draw_line(50, kTransparent, false, line);
  CHECK(line[39] == 0);
  CHECK(line[40] == (Sprites::kOpaque | 0x42));
  CHECK(line[69] == (Sprites::kOpaque | 0x42));
  CHECK(line[70] == 0);
  CHECK(line[100] == 0);
  sprites.draw_line(51, kTransparent, false, line);
  CHECK(line[100] == (Sprites::kOpaque | 0x42));
  CHECK(sprites.read_status() == 0);

  sprites.write_mirror_sprite(2);
  int attribute = 0;
  for (const int value : {45, 50, 0, 0x80}) {
    sprites.write_mirror_attribute(attribute++, static_cast<std::uint8_t>(value), false);
  }
  sprites.draw_line(50, kTransparent, false, line);
  CHECK(sprites.read_status() == 1);
  CHECK(sprites.read_status() == 0);
}

TEST_CASE("The Next's Layer 2 is in front of the ULA, in its window", "[specnext]") {
  cores::specnext::Registers registers{};
  registers[0x12] = 8;
  registers[0x14] = 0xE3;
  std::vector<std::uint8_t> memory(Memory::kSize);
  constexpr std::size_t kLayer2 = 0x40000 + 8 * kBank;
  std::fill_n(memory.begin() + kLayer2, 256 * 192, std::uint8_t{0x1C});
  memory[kLayer2 + 3] = 0xE3; // transparent
  Video video(registers, memory);
  video.reset();
  video.palette().set(Palette::kLayer2, 0x1C, Palette::widen(0x1C));
  video.palette().set(Palette::kLayer2, 0xE3, Palette::widen(0xE3));
  video.palette().set(Palette::kUla, 0x10, Palette::widen(0xE0));
  video.set_layer2(true);
  for (const int edge : {0, 99, 0, 191}) {
    video.write_clip(0, static_cast<std::uint8_t>(edge));
  }
  const auto timing = cores::specnext::timing_for(cores::specnext::kTimingPlus3, false);
  video.begin_frame(timing);
  video.end_frame();

  const auto view = video.view();
  constexpr std::uint32_t kGreen = 0xFF00FF00;
  constexpr std::uint32_t kRed = 0xFFFF0000;
  const std::size_t first = static_cast<std::size_t>(48) * Video::kWidth + 96; // of the ULA's pixels
  CHECK(view.pixels[first - 1] == kRed);
  CHECK(view.pixels[first] == kGreen);
  CHECK(view.pixels[first + 6] == kRed);
  CHECK(view.pixels[first + 199] == kGreen);
  CHECK(view.pixels[first + 200] == kRed);
}

TEST_CASE("The parts of a .nex program", "[specnext][nex]") {
  auto image = program({0x18, 0xFE});
  image[18 + 5] = 1; // bank 5, which comes first
  image.insert(image.begin() + kHeader, kBank, std::uint8_t{0x77});
  image.insert(image.end(), 10, std::uint8_t{0});
  REQUIRE(devices::is_nex(image));
  const auto nex = devices::read_nex(image);
  CHECK(nex.version == "V1.2");
  CHECK(nex.program_counter == 0x8000);
  CHECK(nex.stack_pointer == 0xBFFE);
  CHECK(nex.border == 4);
  CHECK(nex.entry_bank == 3);
  REQUIRE(nex.blocks.size() == 2);
  CHECK(nex.blocks[0].bank == 5);
  CHECK(nex.blocks[0].data[0] == 0x77);
  CHECK(nex.blocks[1].bank == 2);
  CHECK(nex.blocks[1].data[0] == 0x18);
  CHECK(nex.appended == 10);

  image.resize(kHeader);
  CHECK_THROWS(devices::read_nex(image));
}

TEST_CASE("The Next without a program shows the 48K's BASIC", "[specnext]") {
  TestMachine machine("specnext", "next");
  machine.run(150);
  CHECK(machine.lit_pixels() > 100);
  machine.press({"Key Return"}); // the ROM waits for a key under its copyright line
  machine.run(20);
  CHECK(machine.peek(0x5C3A) == 0xFF); // BASIC's variables: no error
}

TEST_CASE("The Next starts a .nex program, which may use the Z80N and the registers", "[specnext]") {
  auto machine = start({
      0x11, 0x0D, 0x0C,       // LD DE,&0C0D
      0xED, 0x30,             // MUL D,E
      0x7B,                   // LD A,E
      0x32, 0x00, 0x90,       // LD (&9000),A
      0xED, 0x91, 0x56, 0x04, // NEXTREG &56,4: &8000's page at &C000 too
      0x3E, 0x5A,             // LD A,&5A
      0x32, 0x01, 0xD0,       // LD (&D001),A
      0x01, 0x3B, 0x24,       // LD BC,&243B
      0x3E, 0x07,             // LD A,7
      0xED, 0x79,             // OUT (C),A
      0x04,                   // INC B
      0xED, 0x78,             // IN A,(C)
      0x32, 0x02, 0x90,       // LD (&9002),A
      0x18, 0xFE,             // JR $
  });
  CHECK(machine.peek(0x9000) == 156);
  CHECK(machine.peek(0x9001) == 0x5A);
  CHECK(machine.peek(0x9002) == 0x33); // 28 MHz
}

TEST_CASE("The Next can mute each side of a selected AY", "[specnext][sound]") {
  const auto energy = [](std::uint8_t chip_and_sides) {
    std::vector<std::uint8_t> code{0xF3}; // DI
    const auto select = [&](int value) { // LD BC,&FFFD : LD A,value : OUT (C),A
      for (const int byte : {0x01, 0xFD, 0xFF, 0x3E, value, 0xED, 0x79}) {
        code.push_back(static_cast<std::uint8_t>(byte));
      }
    };
    const auto put = [&](int reg, int value) { // select the register, then write &BFFD
      select(reg);
      for (const int byte : {0x06, 0xBF, 0x3E, value, 0xED, 0x79}) {
        code.push_back(static_cast<std::uint8_t>(byte));
      }
    };
    select(chip_and_sides);
    put(0, 0);
    put(1, 1);
    put(7, 0x3E);
    put(8, 0x0F);
    code.insert(code.end(), {0x18, 0xFE}); // JR $

    TestMachine machine("specnext", "next");
    auto image = program({});
    std::copy(code.begin(), code.end(), image.begin() + kHeader);
    machine.insert("program", std::move(image), "test.nex");
    machine.run(60);
    long left = 0;
    long right = 0;
    for (int frame = 0; frame < 25; ++frame) {
      machine.run(1);
      const auto& samples = machine.session().core().audio().samples;
      for (std::size_t index = 0; index + 1 < samples.size(); index += 2) {
        left += std::abs(static_cast<int>(samples[index]));
        right += std::abs(static_cast<int>(samples[index + 1]));
      }
    }
    return std::pair<long, long>{left, right};
  };

  const auto both = energy(0xFF); // chip 1, left and right
  const auto left_only = energy(0xDF);
  const auto right_only = energy(0xBF);

  CHECK(both.first > 100'000);
  CHECK(both.second > 100'000);
  CHECK(left_only.first > 100'000);
  CHECK(left_only.second == 0);
  CHECK(right_only.first == 0);
  CHECK(right_only.second > 100'000);
}

TEST_CASE("A .nex program in a folder finds the files beside it", "[specnext]") {
  auto image = program({
      0x3E, 0x2A,             // LD A,"*"
      0xDD, 0x21, 0x40, 0x80, // LD IX,&8040
      0x06, 0x01,             // LD B,1
      0xCF, 0x9A,             // F_OPEN
      0xDD, 0x21, 0x00, 0x90, // LD IX,&9000
      0x01, 0x04, 0x00,       // LD BC,4
      0xCF, 0x9D,             // F_READ
      0x18, 0xFE,             // JR $
  });
  const std::string name = "data/Level 1.bin";
  std::ranges::copy(name, image.begin() + kHeader + 0x40);
  const auto folder = test::temp_path("vitrine_next_folder");
  std::filesystem::create_directories(folder / "data");
  const auto write = [](const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) {
    std::ofstream(path, std::ios::binary)
        .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  };
  write(folder / "game.nex", image);
  write(folder / "data" / "Level 1.bin", {11, 22, 33, 44, 55});

  TestMachine machine("specnext", "next");
  auto& bay = *machine.session().core().service<emu::MediaBay>();
  const auto slot = host::media_slot_for(folder / "game.nex", bay).value();
  auto files = host::read_media_files(folder / "game.nex", bay, slot);
  REQUIRE(files.size() == 1);
  CHECK(files.front().path.ends_with("game.nex|+"));
  machine.session().insert_media(slot, std::move(files.front()));
  machine.run(60);
  CHECK(machine.peek(0x9000) == 11);
  CHECK(machine.peek(0x9003) == 44);
  CHECK(machine.peek(0x9004) == 0);

  // with another program beside it, the folder is no game's
  write(folder / "other.nex", image);
  CHECK(host::read_media_files(folder / "game.nex", bay, slot).front().path.ends_with("game.nex"));
  std::filesystem::remove(folder / "other.nex");
}

TEST_CASE("The Next's own interrupt vectors", "[specnext]") {
  auto machine = start({
      0xF3,                   // DI
      0x3E, 0x81,             // LD A,&81
      0xED, 0x47,             // LD I,A
      0xED, 0x5E,             // IM 2
      0xED, 0x91, 0xC0, 0x41, // NEXTREG &C0,&41: vectors from &40
      0x21, 0x20, 0x80,       // LD HL,&8020
      0x22, 0x56, 0x81,       // LD (&8156),HL: the ULA's, 11
      0xFB,                   // EI
      0x18, 0xFE,             // JR $
      0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
      0x21, 0x00, 0x90,       // &8020: LD HL,&9000
      0x34,                   // INC (HL)
      0xFB,                   // EI
      0xED, 0x4D,             // RETI
  });
  const int before = machine.peek(0x9000);
  CHECK(before > 5);
  machine.run(10);
  CHECK(machine.peek(0x9000) == before + 10);
}

TEST_CASE("The Next's controls each have a use", "[specnext]") {
  TestMachine machine("specnext", "next");
  cores::testing::check_controls(machine);
}

TEST_CASE("The Next: a replay and a state halfway", "[specnext]") {
  TestMachine machine("specnext", "next");
  cores::testing::check_replay(machine, 400, [](int frame) -> std::vector<std::string> {
    if (frame % 40 < 4 && frame > 200) {
      return {"Key P"};
    }
    return {};
  });
}

} // namespace vitrine
