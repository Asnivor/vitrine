// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Super Nintendo's cartridges and controllers by themselves, and the consoles with their cartridges (local). Their
// own test cartridge is in tests/roms/snes.

#include "common/mirrored.h"
#include "cores/shared/tests/test_machine.h"
#include "cores/snes/boards.h"
#include "cores/snes/cartridge.h"
#include "cores/snes/controllers.h"
#include "cores/snes/header.h"
#include "cores/snes/msu1.h"
#include "cores/snes/super_game_boy.h"
#include "devices/soc/game_boy/cartridge.h"
#include "devices/soc/game_boy/game_boy_chip.h"
#include "host/media/media_files.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <vector>

using namespace vitrine;
using cores::testing::TestMachine;
using namespace cores::snes;

namespace {

const std::filesystem::path kCartridges = cores::testing::kLocalData / "consoles/snes/unpacked";

// Each 8K begins with its number, and there is a header at `place`.
std::vector<std::uint8_t> numbered(std::size_t size, std::size_t place, std::uint8_t mode, std::uint8_t type,
                                   std::uint8_t ram) {
  constexpr std::size_t kPart = 0x2000;
  constexpr std::uint8_t kSei = 0x78;
  constexpr std::string_view kTitle = "NUMBERS              ";
  std::vector<std::uint8_t> image(size);
  for (std::size_t part = 0; part * kPart < size; ++part) {
    image[part * kPart] = static_cast<std::uint8_t>(part);
    image[part * kPart + 1] = static_cast<std::uint8_t>(part >> 8);
  }
  std::ranges::copy(kTitle, image.begin() + static_cast<std::ptrdiff_t>(place) + 0x10);
  image[place + 0x25] = mode;
  image[place + 0x26] = type;
  image[place + 0x28] = ram;
  image[place + 0x2E] = image[place + 0x2F] = 0xFF;
  image[place + 0x4C] = 0x10; // the reset vector
  image[place + 0x4D] = 0x80;
  image[(place & ~std::size_t{0x7FFF}) + 0x10] = kSei;
  return image;
}

unsigned part_at(Cartridge& cartridge, std::uint32_t address) {
  return cartridge.read(address, 0xEE) | cartridge.read(address + 1, 0xEE) << 8;
}

constexpr int kCrystal = 21'477'273;

// A controller port of its own, with the definition that its hands are in.
struct Bench {
  emu::ControllerDefinition definition{"test"};
  Hands hands{definition};
  Port port;

  explicit Bench(PortDevice device) {
    const auto& all = hands.players;
    port.plug(device, {&all[1], &all[2], &all[3], &all[4]}, hands.mice[0], hands, false);
  }
  void hold(std::initializer_list<std::string_view> names,
            std::initializer_list<std::pair<std::string_view, int>> axes = {}) {
    emu::InputFrame input(definition);
    for (const std::string_view name : names) {
      input.set_pressed(*definition.find_button(name), true);
    }
    for (const auto& [name, value] : axes) {
      input.set_axis(*definition.find_axis(name), value);
    }
    hands.sample(input);
  }
  std::uint32_t read(int count, bool select = true) {
    std::uint32_t bits = 0;
    for (int index = 0; index < count; ++index) {
      bits = bits << 1 | (port.read(select) & 1);
    }
    return bits;
  }
  void latch() {
    port.latch(true);
    port.latch(false);
  }
};

} // namespace

TEST_CASE("Super Nintendo: the Barcode Battler's interface", "[snes][barcode]") {
  Bench bench(PortDevice::Barcodes);
  bench.latch();
  CHECK(bench.read(32) == 0x000E0000); // it is there, without a card
  bench.port.send(*devices::Barcode::from_digits("4006381333931"));
  bench.latch();
  CHECK(bench.read(16) == 0x000E); // what the console reads by itself leaves the card there
  bench.latch();
  CHECK(bench.read(28) == 0x000E008);
  CHECK(bench.read(28) == 0x4006381);
  CHECK(bench.read(24) == 0x333931);
  bench.latch();
  CHECK(bench.read(32) == 0x000E0000); // once
  bench.port.send(*devices::Barcode::from_digits("73513537"));
  bench.latch();
  CHECK(bench.read(28) == 0x000E008);
  CHECK(bench.read(28) == 0x0000073);
  CHECK(bench.read(24) == 0x513537);
}

namespace {

std::vector<std::uint8_t> msu_track(std::uint32_t loop, std::initializer_list<std::int16_t> samples) {
  std::vector<std::uint8_t> out = {'M', 'S', 'U', '1'};
  for (int i = 0; i < 4; ++i) {
    out.push_back(static_cast<std::uint8_t>(loop >> (8 * i)));
  }
  for (const auto sample : samples) {
    for (int side = 0; side < 2; ++side) {
      out.push_back(static_cast<std::uint8_t>(sample));
      out.push_back(static_cast<std::uint8_t>(sample >> 8));
    }
  }
  return out;
}

} // namespace

TEST_CASE("Super Nintendo: the MSU-1 reads its data and plays its tracks", "[snes][msu1]") {
  const std::vector<std::uint8_t> rom(0x8000, 0xEA);
  const std::vector<std::uint8_t> data = {10, 11, 12, 13};
  const auto once = msu_track(0, {1000, 2000});
  const auto round = msu_track(1, {100, 200, 300});
  const std::vector<emu::NamedFile> files = {
      {"Game.sfc", rom}, {"Game.msu", data}, {"Game-1.pcm", once}, {"Game-12.pcm", round}, {"Game.txt", data}};
  const auto image = Msu1Pack::bundle(files);
  REQUIRE(image.has_value());
  auto pack = Msu1Pack::open(*image);
  REQUIRE(pack.has_value());
  CHECK(std::ranges::equal(pack->rom, rom));
  CHECK(pack->tracks.size() == 2);
  CHECK_FALSE(Msu1Pack::open(rom).has_value());
  CHECK_FALSE(Msu1Pack::bundle(std::span(files).first(1)).has_value());
  for (const std::size_t size : {std::size_t{10}, std::size_t{30}, image->size() - 1}) {
    CHECK_FALSE(Msu1Pack::open(std::span(*image).first(size)).has_value()); // cut short
  }

  Msu1 chip;
  chip.insert(std::move(*pack));
  chip.power_on(0);
  std::string name;
  for (unsigned i = 2; i < 8; ++i) {
    name += static_cast<char>(chip.read(i));
  }
  CHECK(name == "S-MSU1");
  const auto seek = [&](std::uint8_t to) {
    chip.write(0, to);
    for (unsigned i = 1; i < 4; ++i) {
      chip.write(i, 0);
    }
  };
  seek(2);
  CHECK(chip.read(1) == 12);
  CHECK(chip.read(1) == 13);
  CHECK(chip.read(1) == 0); // after its end

  const auto choose = [&](std::uint8_t track) {
    chip.write(4, track);
    chip.write(5, 0);
  };
  choose(5);
  CHECK((chip.read(0) & 0x08) != 0); // isn't there
  choose(1);
  CHECK((chip.read(0) & 0x38) == 0);
  chip.write(6, 255);
  chip.write(7, 1);
  CHECK((chip.read(0) & 0x10) != 0);
  chip.steps().clear();
  chip.run_to(10, false);
  REQUIRE(chip.steps().size() == 3); // two samples, and silence
  CHECK(chip.steps()[0].left == 1000);
  CHECK(chip.steps()[1].right == 2000);
  CHECK(chip.steps()[2].left == 0);
  CHECK((chip.read(0) & 0x10) == 0);

  // one that goes round from its second sample, left and taken up again
  choose(12);
  chip.write(7, 3);
  chip.steps().clear();
  chip.run_to(14, false);
  REQUIRE(chip.steps().size() == 4);
  CHECK(chip.steps()[2].left == 300);
  CHECK(chip.steps()[3].left == 0);
  chip.write(7, 4); // it stops, to go on later
  choose(1);
  choose(12);
  chip.write(7, 1);
  chip.steps().clear();
  chip.run_to(15, false);
  REQUIRE(chip.steps().size() == 1);
  CHECK(chip.steps()[0].left == 200);
}

TEST_CASE("Super Nintendo: a game with the MSU-1's files beside it is one medium", "[snes][msu1]") {
  const auto folder =
      std::filesystem::temp_directory_path() / ("vitrine-msu-" + std::to_string(std::random_device{}()));
  std::filesystem::create_directories(folder);
  const auto write = [&](const char* name, std::span<const std::uint8_t> bytes) {
    std::ofstream(folder / name, std::ios::binary)
        .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  };
  // It plays track 1 over and over, and keeps what the chip says.
  auto rom = numbered(0x8000, 0x7FB0, 0x20, 0, 0);
  const std::vector<std::uint8_t> program = {
      0x78,                                     // SEI
      0xA9, 0x01, 0x8D, 0x04, 0x20,             // LDA #1, STA 2004
      0x9C, 0x05, 0x20,                         // STZ 2005
      0xA9, 0xFF, 0x8D, 0x06, 0x20,             // LDA #FF, STA 2006
      0xA9, 0x03, 0x8D, 0x07, 0x20,             // LDA #3, STA 2007
      0xAD, 0x00, 0x20, 0x85, 0x10,             // LDA 2000, STA 10
      0xAD, 0x02, 0x20, 0x85, 0x11, 0x80, 0xF4, // LDA 2002, STA 11, and again
  };
  std::ranges::copy(program, rom.begin() + 0x10);
  write("Game.sfc", rom);
  write("Game.msu", {});
  write("Game-1.pcm", msu_track(0, {8000, 8000, -8000, -8000}));
  write("Other-1.pcm", msu_track(0, {1}));
  {
    TestMachine machine("snes", "snes");
    auto files = host::read_media_files(folder / "Game.sfc", *machine.session().core().service<emu::MediaBay>(), 0);
    REQUIRE(files.size() == 1);
    CHECK(files.front().path.ends_with("|+"));
    machine.session().insert_media(0, std::move(files.front().data), files.front().name);
    machine.run(4);
    const auto domains = machine.session().core().service<emu::MemoryDomains>();
    REQUIRE(domains != nullptr);
    auto* ram = domains->find("System Bus");
    REQUIRE(ram != nullptr);
    CHECK(ram->peek(0x7E0010) == 0x32); // plays, repeats, and its revision
    CHECK(ram->peek(0x7E0011) == 'S');
  }
  std::filesystem::remove_all(folder);
}

TEST_CASE("Super Nintendo: a cartridge's header is found, and says what it is", "[snes]") {
  const Header low = read_header(numbered(0x80000, 0x7FB0, 0x20, 0x02, 0x03));
  CHECK(low.found);
  CHECK(low.map == Map::Lo);
  CHECK(low.title == "NUMBERS");
  CHECK(low.ram == 0x2000);
  CHECK(low.battery);
  CHECK_FALSE(low.pal);
  CHECK(read_header(numbered(0x100000, 0xFFB0, 0x31, 0x00, 0)).map == Map::Hi);
  CHECK(read_header(numbered(0x600000, 0x40FFB0, 0x35, 0x00, 0)).map == Map::ExHi);
  CHECK(read_header(numbered(0x600000, 0x407FB0, 0x20, 0x00, 0)).map == Map::ExLo);
  CHECK(read_header(numbered(0x80000, 0x7FB0, 0x20, 0x03, 0)).chip == Chip::Dsp1);
  CHECK(read_header(numbered(0x80000, 0x7FB0, 0x20, 0x15, 0)).chip == Chip::SuperFx);
  CHECK(read_header(numbered(0x80000, 0x7FB0, 0x23, 0x35, 5)).chip == Chip::Sa1);
  std::vector<std::uint8_t> copied(512);
  const auto image = numbered(0x80000, 0x7FB0, 0x20, 0x00, 0);
  copied.insert(copied.end(), image.begin(), image.end());
  CHECK(without_copier(copied).size() == image.size());
  CHECK(without_copier(image).size() == image.size());
}

TEST_CASE("Super Nintendo: a file changed for a copier has the DSP-1 where the copier had it", "[snes]") {
  constexpr std::uint8_t kOpen = 0xEE;
  const std::vector<std::uint8_t> program(0x2000);
  auto image = numbered(0x80000, 0x7FB0, 0x20, 0x03, 0);
  const auto has_chip = [&](std::uint32_t address) {
    Cartridge cartridge(kCrystal);
    cartridge.insert(image, program);
    return cartridge.read(address, kOpen) != kOpen;
  };
  CHECK(has_chip(0x006000));
  CHECK(has_chip(0x007000));
  CHECK(has_chip(0x3FC000));
  // As it left the factory: with its checksum.
  image[0x7FB0 + 0x2C] = image[0x7FB0 + 0x2D] = 0xFF;
  image[0x7FB0 + 0x2E] = image[0x7FB0 + 0x2F] = 0;
  unsigned sum = 0;
  for (const std::uint8_t byte : image) {
    sum += byte;
  }
  image[0x7FB0 + 0x2E] = static_cast<std::uint8_t>(sum);
  image[0x7FB0 + 0x2F] = static_cast<std::uint8_t>(sum >> 8);
  image[0x7FB0 + 0x2C] = static_cast<std::uint8_t>(~sum);
  image[0x7FB0 + 0x2D] = static_cast<std::uint8_t>(~sum >> 8);
  CHECK_FALSE(has_chip(0x006000));
  CHECK_FALSE(has_chip(0x007000));
  CHECK(has_chip(0x3FC000));
}

TEST_CASE("Super Nintendo: each map has the ROM and the RAM in their places", "[snes]") {
  Cartridge cartridge(kCrystal);
  SECTION("low") {
    cartridge.insert(numbered(0x80000, 0x7FB0, 0x20, 0x02, 0x01));
    CHECK(part_at(cartridge, 0x008000) == 0);
    CHECK(part_at(cartridge, 0x00A000) == 1);
    CHECK(part_at(cartridge, 0x018000) == 4);
    CHECK(part_at(cartridge, 0x8F8000) == 0x3C);
    CHECK(part_at(cartridge, 0x108000) == 0); // over and over
    CHECK(cartridge.read(0x006000, 0xEE) == 0xEE);
    cartridge.write(0x700123, 0x5A);
    CHECK(cartridge.read(0x700923, 0xEE) == 0x5A); // 2K, over and over
    CHECK(cartridge.read(0xF08123, 0xEE) == 0x5A); // a small ROM leaves it the whole bank
    cartridge.write(0x008000, 0x77);
    CHECK(part_at(cartridge, 0x008000) == 0);
  }
  SECTION("high") {
    cartridge.insert(numbered(0x180000, 0xFFB0, 0x21, 0x02, 0x03));
    CHECK(part_at(cartridge, 0xC00000) == 0);
    CHECK(part_at(cartridge, 0x008000) == 4);
    CHECK(part_at(cartridge, 0xD2E000) == 0x97);
    CHECK(part_at(cartridge, 0xD80000) == 0x80); // the half megabyte is there twice
    CHECK(part_at(cartridge, 0x400000) == 0);
    cartridge.write(0x206001, 0x5A);
    CHECK(cartridge.read(0xBF6001, 0xEE) == 0x5A);
    CHECK(cartridge.read(0x006001, 0xEE) == 0xEE);
  }
  SECTION("high, with more than 32 megabits") {
    cartridge.insert(numbered(0x600000, 0x40FFB0, 0x25, 0x00, 0));
    CHECK(part_at(cartridge, 0xC00000) == 0);
    CHECK(part_at(cartridge, 0x400000) == 0x200);
    CHECK(part_at(cartridge, 0x008000) == 0x204);
    CHECK(part_at(cartridge, 0x808000) == 4);
  }
}

TEST_CASE("Super Nintendo: the ST018 answers the console", "[snes]") {
  // A program that sends back each byte that it gets, and one more.
  constexpr std::array<std::uint32_t, 7> kProgram = {
      0xE3A01440, // MOV R1, #40000000h
      0xE5D10020, // wait: LDRB R0, [R1, #20h]
      0xE3100008, // TST R0, #8
      0x0AFFFFFC, // BEQ wait
      0xE5D10010, // LDRB R0, [R1, #10h]
      0xE2800001, // ADD R0, R0, #1
      0xE5C10000, // STRB R0, [R1]
  };
  constexpr std::uint32_t kAgain = 0xEAFFFFF8; // B wait
  std::vector<std::uint8_t> rom(ArmBoard::kRomSize);
  for (std::size_t index = 0; index <= kProgram.size(); ++index) {
    const std::uint32_t word = index < kProgram.size() ? kProgram[index] : kAgain;
    for (std::size_t byte = 0; byte < 4; ++byte) {
      rom[4 * index + byte] = static_cast<std::uint8_t>(word >> (8 * byte) & 0xFF);
    }
  }
  ArmBoard chip(21'477'272);
  CHECK_FALSE(chip.load(std::span(rom).first(100)));
  REQUIRE(chip.load(rom));
  chip.power_on();
  CHECK(chip.read(0x3804, 0) == 0x00); // still starting
  chip.run(70'000);
  CHECK(chip.read(0x3804, 0) == 0x80);
  for (const int value : {0x12, 0x7F}) {
    chip.write(0x3802, static_cast<std::uint8_t>(value));
    CHECK(chip.read(0x3804, 0) == 0x88);
    chip.run(200);
    CHECK(chip.read(0x3804, 0) == 0x81);
    CHECK(chip.read(0x3800, 0) == value + 1);
    CHECK(chip.read(0x3804, 0) == 0x80);
  }
  CHECK(chip.read(0x3904, 0x55) == 0x55); // it isn't there
  chip.write(0x3804, 1);
  chip.run(70'000);
  CHECK(chip.read(0x3804, 0) == 0x00); // held in reset
}

TEST_CASE("Super Nintendo: the OBC1 finds an object's bytes", "[snes]") {
  Cartridge cartridge(kCrystal);
  cartridge.insert(numbered(0x80000, 0x7FB0, 0x20, 0x25, 0x03));
  cartridge.power_on();
  CHECK_FALSE(cartridge.lacks_chip());
  cartridge.write(0x007FF5, 1); // the first table
  cartridge.write(0x007FF6, 6);
  cartridge.write(0x007FF1, 0x5A);
  CHECK(cartridge.ram()[0x1800 + 6 * 4 + 1] == 0x5A);
  CHECK(cartridge.read(0x807FF1, 0) == 0x5A);
  cartridge.ram()[0x1A01] = 0xFF;
  cartridge.write(0x007FF4, 1); // the seventh object's two bits
  CHECK(cartridge.ram()[0x1A01] == 0xDF);
  cartridge.write(0x007FF5, 0);
  cartridge.write(0x007FF0, 0x33);
  CHECK(cartridge.ram()[0x1C00 + 6 * 4] == 0x33);
}

TEST_CASE("Super Nintendo: the Sufami Turbo's two cartridges lie beside its ROM", "[snes]") {
  const auto marked = [](std::size_t size) {
    constexpr std::string_view kMark = "BANDAI SFC-ADX";
    auto image = numbered(size, 0x7FB0, 0x20, 0x00, 0);
    std::ranges::copy(kMark, image.begin());
    return image;
  };
  auto first = marked(0x80000);
  auto second = marked(0x20000);
  first[0x37] = 1; // 2K of RAM
  second[0x37] = 4;
  Cartridge cartridge(kCrystal);
  cartridge.insert(marked(0x40000), {}, {first, second});
  CHECK(cartridge.small_slots() == 2);
  CHECK_FALSE(cartridge.lacks_chip());
  CHECK(part_at(cartridge, 0x01A000) == 5);
  CHECK(part_at(cartridge, 0x21A000) == 5);
  CHECK(part_at(cartridge, 0xAFE000) == 0x3F);
  CHECK(part_at(cartridge, 0x41A000) == 5);
  CHECK(part_at(cartridge, 0x412000) == 5); // here the lower halves are the same
  cartridge.write(0x600801, 0x5A);
  CHECK(cartridge.small_ram(0).size() == 0x800);
  CHECK(cartridge.small_ram(0)[1] == 0x5A);
  cartridge.write(0xF01FFF, 0xA5);
  CHECK(cartridge.small_ram(1)[0x1FFF] == 0xA5);
}

TEST_CASE("Super Nintendo: the Satellaview's cartridge puts its memories where it is told", "[snes]") {
  auto image = numbered(0x100000, 0x7FB0, 0x20, 0x00, 0);
  constexpr std::string_view kCodes = "01ZBSJ";
  std::ranges::copy(kCodes, image.begin() + 0x7FB0);
  image[0x7FB0 + 0x2A] = 0x33;
  const std::vector<std::uint8_t> pack = numbered(0x100000, 0xFFB0, 0x21, 0x00, 0);
  Cartridge cartridge(kCrystal);
  cartridge.insert(image, {}, {pack, {}});
  cartridge.power_on();
  CHECK(cartridge.small_slots() == 1);
  CHECK(part_at(cartridge, 0x00A000) == 1);
  CHECK(part_at(cartridge, 0xC14000) == 0x0A); // the pack
  cartridge.write(0x700005, 0x5A);
  CHECK(cartridge.read(0x700005, 0xEE) == 0x5A);
  CHECK(cartridge.read(0x500005, 0xEE) != 0x5A);
  cartridge.write(0x055000, 0x00); // the RAM to the first of its places,
  cartridge.write(0x065000, 0x00);
  CHECK(cartridge.read(0x700005, 0xEE) == 0x5A); // but not yet
  cartridge.write(0x0E5000, 0x80);
  CHECK(cartridge.read(0x400005, 0xEE) == 0x5A);
  CHECK(cartridge.read(0x055000, 0xEE) == 0);
  CHECK(cartridge.read(0x025000, 0xEE) == 0x80);
  cartridge.write(0x115001, 0x77); // with a battery
  CHECK(cartridge.kept()[0x1001] == 0x77);
  cartridge.write(0x085000, 0x00); // the ROM's upper half away: there is the pack
  cartridge.write(0x0E5000, 0x80);
  CHECK(part_at(cartridge, 0x81A000) == 0x0D);
  CHECK(part_at(cartridge, 0x01A000) == 5);
}

TEST_CASE("Super Nintendo: a game with a slot for a memory pack", "[snes]") {
  auto image = numbered(0x100000, 0x7FB0, 0x20, 0x02, 3);
  constexpr std::string_view kCodes = "01ZXXJ";
  std::ranges::copy(kCodes, image.begin() + 0x7FB0);
  image[0x7FB0 + 0x2A] = 0x33;
  Cartridge cartridge(kCrystal);
  cartridge.insert(image, {}, {numbered(0x100000, 0x7FB0, 0x20, 0x00, 0), {}});
  cartridge.power_on();
  CHECK(cartridge.small_slots() == 1);
  CHECK(part_at(cartridge, 0x018000) == 4);
  CHECK(part_at(cartridge, 0xC18000) == 0x0C);
  cartridge.write(0x700005, 0x5A);
  CHECK(cartridge.read(0xF02005, 0xEE) == 0x5A);
}

TEST_CASE("Super Nintendo: Sharp's clock is read, set, and goes on", "[snes]") {
  std::array<std::uint8_t, SharpClock::kKept> digits{};
  SharpClock clock(digits, kCrystal);
  clock.power_on();
  const auto read = [&] {
    std::vector<int> all;
    clock.write(0x2801, 0x0D);
    CHECK(clock.read(0x2800, 0) == 15);
    for (std::size_t digit = 0; digit < digits.size(); ++digit) {
      all.push_back(clock.read(0x2800, 0));
    }
    CHECK(clock.read(0x2800, 0) == 15);
    return all;
  };
  CHECK(read() == std::vector<int>{0, 0, 0, 0, 0, 0, 1, 0, 1, 5, 9, 9, 0});
  clock.write(0x2801, 0x0E);
  clock.write(0x2801, 0);
  for (const int digit : {9, 5, 9, 5, 3, 2, 8, 2, 2, 6, 9, 9}) { // 23:59:59 on the 28th of February 1996
    clock.write(0x2801, static_cast<std::uint8_t>(digit));
  }
  CHECK(digits.back() == 3); // a Wednesday
  for (int step = 0; step < 100; ++step) {
    clock.run(kCrystal / 100 + 1);
  }
  CHECK(read() == std::vector<int>{0, 0, 0, 0, 0, 0, 9, 2, 2, 6, 9, 9, 4});
}

TEST_CASE("Super Nintendo: a memory whose size isn't a power of two", "[snes]") {
  CHECK(mirrored(0x000000, 0x300000) == 0x000000);
  CHECK(mirrored(0x2FFFFF, 0x300000) == 0x2FFFFF);
  CHECK(mirrored(0x300000, 0x300000) == 0x200000);
  CHECK(mirrored(0x3FFFFF, 0x300000) == 0x2FFFFF);
  CHECK(mirrored(0x140000, 0x140000) == 0x100000);
  CHECK(mirrored(0x500000, 0x100000) == 0);
}

TEST_CASE("Super Nintendo: a controller's sixteen bits", "[snes]") {
  Bench bench(PortDevice::Pad);
  bench.hold({"P2 B", "P2 Up", "P2 R"});
  bench.latch();
  CHECK(bench.read(16) == 0x8810);
  CHECK(bench.read(4) == 0xF);
  bench.port.latch(true);
  CHECK(bench.read(3) == 7); // the first over and over
}

TEST_CASE("Super Nintendo: the mouse", "[snes]") {
  Bench bench(PortDevice::Mouse);
  bench.hold({"P1 Mouse Left"}, {{"P1 Mouse X", 5}, {"P1 Mouse Y", -3}});
  bench.latch();
  CHECK(bench.read(32) == 0x0041'8305);
  bench.port.latch(true);
  bench.read(1); // a pulse while it is latched: the next speed
  bench.port.latch(false);
  bench.hold({"P1 Mouse Right"}, {{"P1 Mouse X", -10}});
  bench.latch();
  CHECK(bench.read(32) == 0x0091'008F);
}

TEST_CASE("Super Nintendo: the Super Multitap has two pairs", "[snes]") {
  Bench bench(PortDevice::Multitap);
  bench.hold({"P2 B", "P3 Y", "P4 Select", "P5 Start"});
  bench.port.latch(true);
  CHECK(bench.port.read(true) == 2);
  bench.port.latch(false);
  CHECK(bench.port.read(true) == 1);
  CHECK(bench.port.read(true) == 2);
  CHECK(bench.port.read(false) == 0);
  CHECK(bench.port.read(false) == 0);
  CHECK(bench.port.read(false) == 1);
  CHECK(bench.port.read(false) == 2);
}

TEST_CASE("Super Nintendo: the Twin Tap has two one-button units", "[snes][twintap]") {
  Bench bench(PortDevice::TwinTap);
  bench.latch();
  CHECK(bench.read(16) == 0x000E);
  bench.hold({"Twin Tap 1"});
  bench.latch();
  CHECK(bench.read(16) == 0x400E);
  bench.hold({"Twin Tap 2"});
  bench.latch();
  CHECK(bench.read(16) == 0x800E);
  bench.hold({"Twin Tap 1", "Twin Tap 2"});
  bench.latch();
  CHECK(bench.read(16) == 0xC00E);
}

TEST_CASE("Super Nintendo: the Super Scope's switch and its place", "[snes]") {
  Bench bench(PortDevice::SuperScope);
  const std::initializer_list<std::pair<std::string_view, int>> kPlace = {{"Super Scope X", 100},
                                                                          {"Super Scope Y", 50}};
  bench.hold({"Super Scope Trigger"}, kPlace);
  CHECK(bench.port.target(224).there);
  CHECK(bench.port.target(224).x == 100);
  CHECK_FALSE(bench.port.target(40).there);
  bench.latch();
  CHECK(bench.read(8) == 0x80);
  bench.latch();
  CHECK(bench.read(8) == 0); // it fires once
  bench.hold({"Super Scope Turbo"}, kPlace);
  bench.latch();
  CHECK(bench.read(8) == 0x20);
  bench.hold({"Super Scope Trigger"}, kPlace);
  bench.latch();
  CHECK(bench.read(8) == 0xA0);
  bench.latch();
  CHECK(bench.read(8) == 0xA0);
}

// The cartridges are shared out among some tests, which can run side by side.
static void play_cartridges(int part) {
  constexpr int kParts = 3;
  int number = 0;
  for (const char* name : {"marioworld", "zelda3", "actraiser", "axelay", "aladdin", "ctrigger", "earthbound", "fzero",
                           "ghouls", "kinst", "metroid", "sf2turbo", "topgear"}) {
    if (number++ % kParts != part) {
      continue;
    }
    DYNAMIC_SECTION(name) {
      TestMachine machine("snes", "snes");
      machine.insert_file("cartridge", kCartridges / (std::string(name) + ".sfc"));
      machine.run(900);
      CHECK(machine.run_until([&] { return machine.lit_pixels() > 1000; }, 600));
      const auto before = machine.picture();
      machine.press({"P1 Start"}, 8, 200);
      machine.press({"P1 Start"}, 8, 200);
      machine.press({"P1 B"}, 8, 200);
      CHECK(machine.rows_changed(before) > 30);
    }
  }
}

TEST_CASE("Super Nintendo: cartridges start and take their controls (1 of 3)", "[snes]") { play_cartridges(0); }
TEST_CASE("Super Nintendo: cartridges start and take their controls (2 of 3)", "[snes]") { play_cartridges(1); }
TEST_CASE("Super Nintendo: cartridges start and take their controls (3 of 3)", "[snes]") { play_cartridges(2); }

// The cartridges are shared out among some tests, which can run side by side.
static void play_chips(int part) {
  constexpr int kParts = 4;
  int number = 0;
  for (const char* name :
       {"mariokart", "pilotwings", "suzuka8", "f1roc2", "yoshi", "starfox2", "stuntrace", "doom", "mariorpg", "kirby3",
        "megamanx2", "megamanx3", "starocean", "sfa2", "metalcombat", "bsx", "morita2"}) {
    if (number++ % kParts != part) {
      continue;
    }
    DYNAMIC_SECTION(name) {
      TestMachine machine("snes", "snes");
      machine.insert_file("cartridge", kCartridges / (std::string(name) + ".sfc"));
      machine.run(900);
      CHECK(machine.run_until([&] { return machine.lit_pixels() > 1000; }, 600));
      const auto before = machine.picture();
      for (int count = 0; count < 5; ++count) {
        machine.press({"P1 Start"}, 8, 100);
        machine.press({"P1 B"}, 8, 100);
      }
      CHECK(machine.rows_changed(before) > 30);
    }
  }
}

TEST_CASE("Super Nintendo: cartridges with chips start (1 of 4)", "[snes]") { play_chips(0); }
TEST_CASE("Super Nintendo: cartridges with chips start (2 of 4)", "[snes]") { play_chips(1); }
TEST_CASE("Super Nintendo: cartridges with chips start (3 of 4)", "[snes]") { play_chips(2); }
TEST_CASE("Super Nintendo: cartridges with chips start (4 of 4)", "[snes]") { play_chips(3); }

// With an empty battery it checks its chip first, then its memories, and wants the power off and on after each.
TEST_CASE("Super Nintendo: Tengai Makyou Zero finds its chip and its clock right", "[snes]") {
  TestMachine machine("snes", "sfc");
  machine.insert_file("cartridge", kCartridges / "tengai.sfc");
  machine.run(600);
  machine.press({"P1 A"}, 8, 400);
  machine.press({"Power"}, 2, 500);
  machine.press({"P1 B"}, 8, 400);
  machine.press({"Power"}, 2, 900);
  CHECK(machine.run_until([&] { return machine.lit_pixels() > 5000; }, 600)); // its introduction, and no more text
}

TEST_CASE("Super Nintendo: a Sufami Turbo cartridge brings its base along", "[snes]") {
  TestMachine machine("snes", "sfc");
  machine.insert_file("small", kCartridges / "poipoi.st");
  machine.run(900);
  CHECK(machine.run_until([&] { return machine.lit_pixels() > 1000; }, 600));
  const auto before = machine.picture();
  for (int count = 0; count < 5; ++count) {
    machine.press({"P1 Start"}, 8, 100);
    machine.press({"P1 B"}, 8, 100);
  }
  CHECK(machine.rows_changed(before) > 30);
}

namespace {

// Nintendo's logo isn't in it: only the title and the sums' place.
std::vector<std::uint8_t> small_game(std::initializer_list<std::uint8_t> program) {
  constexpr std::size_t kEntry = 0x100;
  constexpr std::size_t kTitle = 0x134;
  std::vector<std::uint8_t> image(0x8000);
  std::ranges::copy(program, image.begin() + kEntry);
  image[kTitle] = 'V';
  return image;
}

struct Unwatched final : devices::GameBoyChip::Partner {
  void line(std::span<const std::uint16_t, devices::GameBoyChip::kWidth> /*pixels*/) override {}
  void picture() override {}
  unsigned choose_buttons(bool /*p14*/, bool /*p15*/) override { return 0x0F; }
};

} // namespace

TEST_CASE("Super Game Boy: the cartridge's header comes in six messages", "[snes][super_game_boy]") {
  constexpr int kLine = 1364;
  SuperGameBoyBoard board(false, {}, small_game({0x18, 0xFE}), kCrystal); // it stands still
  board.power_on();
  board.run(kLine);
  CHECK(board.read(0x6002, 0) == 0); // held
  board.write(0x6003, 0x81);
  for (unsigned number = 0; number < 6; ++number) {
    board.run(kLine);
    REQUIRE(board.read(0x6002, 0) == 1);
    CHECK(board.read(0x7000, 0) == 0xF1 + number * 2);
    CHECK(board.read(0x6002, 0) == 0);
    if (number == 3) {
      CHECK(board.read(0x7008, 0) == 'V');
      CHECK(board.read(0x7001, 0) == 'V');
    }
  }
  board.run(kLine);
  CHECK(board.read(0x6002, 0) == 0);
}

TEST_CASE("Super Game Boy: the picture's rows and lines go by", "[snes][super_game_boy]") {
  constexpr int kLine = 456 * 5; // of the Game Boy's
  SuperGameBoyBoard board(false, {}, small_game({0x18, 0xFE}), kCrystal);
  board.power_on();
  board.write(0x6003, 0x81);
  for (int number = 0; number < 7; ++number) {
    board.run(kLine);
    board.read(0x7000, 0);
  }
  std::array<bool, 4> rows{};
  std::array<bool, 19> places{};
  for (int line = 0; line < 200; ++line) {
    board.run(kLine);
    const unsigned at = board.read(0x6000, 0);
    rows[at & 3] = true;
    REQUIRE(at / 8 < places.size());
    places[at / 8] = true;
  }
  CHECK(std::ranges::count(rows, true) == 4);
  CHECK(std::ranges::count(places, true) == 19);
}

TEST_CASE("Super Game Boy: mooneye's programs (local)", "[snes][super_game_boy]") {
  using Chip = devices::GameBoyChip;
  const auto folder = cores::testing::kLocalData / "consoles/gameboy/suites/mooneye-test-suite/acceptance";
  if (!std::filesystem::exists(folder)) {
    SKIP("Local programs are missing: " << folder.string());
  }
  std::vector<std::filesystem::path> programs;
  for (const auto& entry : std::filesystem::recursive_directory_iterator(folder)) {
    if (entry.path().extension() == ".gb") {
      programs.push_back(entry.path());
    }
  }
  std::ranges::sort(programs);
  for (const bool second : {false, true}) {
    const std::string model = second ? "sgb2" : "sgb";
    const auto boot = cores::testing::read_file(cores::testing::kLocalData / "firmware/snes" / (model + "_boot.bin"));
    if (boot.size() != SuperGameBoyBoard::kBootRom) {
      SKIP("The boot ROM is missing: " << model);
    }
    for (const auto& program : programs) {
      const std::string name = program.stem().string();
      const auto dash = name.rfind('-');
      const std::string consoles = dash == std::string::npos ? "" : name.substr(dash + 1);
      if (!consoles.empty() && consoles != "GS" && consoles != "S" && consoles != model) {
        continue;
      }
      devices::GameBoyCartridge cartridge;
      devices::StereoSynth synth(1);
      std::vector<Chip::SoundStep> steps;
      Unwatched partner;
      Chip chip(second ? Chip::Model::Super2 : Chip::Model::Super, cartridge, synth);
      cartridge.insert(cores::testing::read_file(program));
      cartridge.power_on();
      chip.set_boot_rom(boot);
      chip.set_partner(&partner);
      chip.set_sound_steps(&steps);
      chip.power_on(0);
      bool good = false;
      for (int picture = 0; picture < 1500 && !good; ++picture) {
        for (int ticks = 0; ticks < Chip::kTicksPerFrame;) {
          ticks += chip.step();
        }
        steps.clear();
        good = chip.reg(Chip::kBC) == 0x0305 && chip.reg(Chip::kDE) == 0x080D && chip.reg(Chip::kHL) == 0x1522;
      }
      INFO(model << ": " << name);
      CHECK(good);
    }
  }
}

TEST_CASE("Super Game Boy: games bring it along and play in its frame", "[snes][super_game_boy]") {
  const std::filesystem::path games = cores::testing::kLocalData / "consoles/gameboy/unpacked";
  for (const char* which : {"sgb", "sgb2"}) {
    for (const char* name : {"dkong", "tetris", "pokered"}) {
      DYNAMIC_SECTION(which << ", " << name) {
        TestMachine machine("snes", "snes", {{"super_game_boy", std::string(which)}});
        machine.insert_file("small", games / (std::string(name) + ".gb"));
        machine.run(900);
        CHECK(machine.lit_pixels() > 5000);
        const auto before = machine.picture();
        for (int count = 0; count < 4; ++count) {
          machine.press({"P1 Start"}, 8, 120);
        }
        CHECK(machine.rows_changed(before) > 30);
      }
    }
  }
}

TEST_CASE("Super Game Boy: the same after going back to a state", "[snes][super_game_boy][determinism]") {
  TestMachine machine("snes", "snes");
  machine.insert_file("small", cores::testing::kLocalData / "consoles/gameboy/unpacked/dkong.gb");
  cores::testing::check_replay(machine, 1000, [](int frame) {
    return frame % 90 < 6 ? std::vector<std::string>{"P1 Start"} : std::vector<std::string>{"P1 Right"};
  });
}

TEST_CASE("Super Nintendo: every console plays", "[snes]") {
  for (const auto& [model, name] :
       {std::pair{"snes_pal", "fzero_eu"}, std::pair{"snes_pal", "actraiser_eu"}, std::pair{"sfc", "marioworld"},
        std::pair{"snes2", "marioworld"}, std::pair{"sfcjr", "marioworld"}}) {
    DYNAMIC_SECTION(model << ", " << name) {
      TestMachine machine("snes", model);
      machine.insert_file("cartridge", kCartridges / (std::string(name) + ".sfc"));
      machine.run(600);
      CHECK(machine.run_until([&] { return machine.lit_pixels() > 1000; }, 600));
    }
  }
}

TEST_CASE("Super Nintendo: Mario Paint finds its mouse", "[snes]") {
  constexpr int kWalkerRows = 32; // Mario walks across the title all the time
  // With and without a click on one of the title's letters, at the same time.
  const auto play = [](bool click) {
    TestMachine machine("snes", "snes");
    machine.insert_file("cartridge", kCartridges / "mariopaint.sfc");
    machine.run(900);
    CHECK(machine.lit_pixels() > 1000);
    const auto before = machine.picture();
    auto input = machine.session().make_input();
    input.set_axis(machine.session().controller().find_axis("P1 Mouse X").value(), -3);
    input.set_axis(machine.session().controller().find_axis("P1 Mouse Y").value(), -3);
    for (int frame = 0; frame < 20; ++frame) {
      machine.session().run_frame(input);
    }
    machine.run(5);
    CHECK(machine.rows_changed(before) > kWalkerRows + 16); // the hand has left one place for another
    if (click) {
      machine.press({"P1 Mouse Left"}, 8, 0);
    } else {
      machine.run(8);
    }
    machine.run(300);
    return machine.picture();
  };
  const auto clicked = play(true); // apart from the check, as either may skip
  const auto left_alone = play(false);
  CHECK(clicked != left_alone);
}

TEST_CASE("Super Nintendo: the same after going back to a state", "[snes][determinism]") {
  const auto play = [](int frame) {
    return frame % 90 < 6 ? std::vector<std::string>{"P1 Start"} : std::vector<std::string>{"P1 Right", "P1 B"};
  };
  for (const char* name : {"marioworld", "zelda3"}) {
    DYNAMIC_SECTION(name) {
      TestMachine machine("snes", "snes");
      machine.insert_file("cartridge", kCartridges / (std::string(name) + ".sfc"));
      cores::testing::check_replay(machine, 1000, play);
    }
  }
}
