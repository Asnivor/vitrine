// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Neo Geo's cartridges by themselves, and with the console (local). Its own test cartridge is in tests/roms/neogeo.

#include "cores/neogeo/cartridge.h"
#include "cores/neogeo/decryption.h"
#include "cores/neogeo/rom_set.h"
#include "cores/shared/tests/test_machine.h"
#include "host/media/media_files.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <numeric>
#include <string>
#include <utility>
#include <vector>

using namespace vitrine;
using cores::neogeo::Cartridge;
using cores::neogeo::NeoFile;
using cores::testing::TestMachine;
using Bytes = std::vector<std::uint8_t>;

namespace {

// A set of ROMs as MAME has it, which the slot makes one file of. Skips the test when it isn't here.
void insert_set(TestMachine& machine, const std::string& name) {
  const auto folder = cores::testing::kLocalData / "consoles/neogeo";
  auto path = folder / (name + ".zip");
  if (!std::filesystem::exists(path)) {
    path = folder / "mame-sl" / (name + ".zip");
  }
  if (!std::filesystem::exists(path)) {
    SKIP("Local software is missing: " << path.string());
  }
  auto& bay = *machine.session().core().service<emu::MediaBay>();
  auto files = host::read_media_files(path, bay, machine.slot("cartridge"));
  REQUIRE(files.size() == 1);
  machine.insert("cartridge", std::move(files[0].data), files[0].name);
}

void put_long(Bytes& to, std::size_t at, std::size_t value) {
  for (std::size_t byte = 0; byte < 4; ++byte) {
    to[at + byte] = static_cast<std::uint8_t>(value >> byte * 8 & 0xFF);
  }
}

// A program whose every megabyte has its number all over, and a little of everything else.
Bytes make_neo(std::uint32_t number, std::size_t megabytes) {
  Bytes image(NeoFile::kHeadSize);
  image[0] = 'N';
  image[1] = 'E';
  image[2] = 'O';
  image[3] = 1;
  const std::size_t program = megabytes << 20;
  put_long(image, 4, program);
  put_long(image, 12, 0x100);
  put_long(image, 40, number);
  for (std::size_t megabyte = 0; megabyte < megabytes; ++megabyte) {
    image.insert(image.end(), 0x100000, static_cast<std::uint8_t>(megabyte));
  }
  image.resize(image.size() + 0x100);
  return image;
}

struct Bench {
  Bench(std::uint32_t number, std::size_t megabytes) : image(make_neo(number, megabytes)) {}
  // After the image is as it should be.
  void insert() { cartridge.insert(image); }
  std::uint8_t& program(std::size_t at) { return image[NeoFile::kHeadSize + at]; }

  Bytes image;
  std::vector<std::uint16_t> ram = std::vector<std::uint16_t>(0x8000);
  Cartridge cartridge{ram};
};

// The first 512K of a program with the console's name in it, as it is in a ROM.
Bytes program_rom(std::size_t size, std::uint8_t fill) {
  Bytes rom(size, fill);
  const std::string title = "EN-OEG";
  std::ranges::copy(title, rom.begin() + 0x100);
  return rom;
}

} // namespace

TEST_CASE("Neo Geo: a .neo file's parts", "[neogeo]") {
  Bytes image = make_neo(0x201, 1);
  const NeoFile file = NeoFile::parse(image);
  CHECK(file.number == 0x201);
  CHECK(file.program.size() == 0x100000);
  CHECK(file.sound_program.size() == 0x100);
  CHECK(file.graphics.empty());
  CHECK_THROWS(NeoFile::parse(std::span(image).first(image.size() - 1)));
  image[3] = 2;
  CHECK_THROWS(NeoFile::parse(image));
}

TEST_CASE("Neo Geo: a set of ROMs becomes one file", "[neogeo]") {
  const Bytes first = program_rom(0x200000, 1);
  Bytes turned(first.begin() + 0x100000, first.end()); // two megabytes in one ROM have the first half last
  turned.insert(turned.end(), first.begin(), first.begin() + 0x100000);
  const Bytes sound(0x20000, 2);
  const Bytes letters(0x20000, 3);
  const Bytes voice(0x80000, 4);
  const Bytes even(0x80000, 5);
  const Bytes odd(0x80000, 6);
  std::vector<emu::NamedFile> files = {{"201-c2.c2", odd},    {"201-c1.c1", even},    {"201-m1.m1", sound},
                                       {"201-p1.p1", turned}, {"201-s1.s1", letters}, {"201-v1.v1", voice}};

  SECTION("as they are") {
    const auto image = cores::neogeo::neo_from_set(files);
    REQUIRE(image);
    const NeoFile file = NeoFile::parse(*image);
    CHECK(std::ranges::equal(file.program, first));
    CHECK(std::ranges::equal(file.sound_program, sound));
    CHECK(std::ranges::equal(file.characters, letters));
    CHECK(std::ranges::equal(file.samples_a, voice));
    CHECK(std::ranges::equal(file.samples_b, voice));
    REQUIRE(file.graphics.size() == 0x100000);
    CHECK(file.graphics[0] == 5);
    CHECK(file.graphics[1] == 6);
  }
  SECTION("another version in a folder isn't looked at") {
    const Bytes other = program_rom(0x100000, 9);
    files.push_back({"other/201-p1a.p1", other});
    const auto image = cores::neogeo::neo_from_set(files);
    REQUIRE(image);
    CHECK(std::ranges::equal(NeoFile::parse(*image).program, first));
  }
  SECTION("program ROMs named by colours, before the one with the highest number") {
    std::erase_if(files, [](const emu::NamedFile& file) { return file.name.ends_with(".p1"); });
    const std::span<const std::uint8_t> all(first);
    files.push_back({"214-p5.p5", all.subspan(0x100000)});
    files.push_back({"red.ep2", all.subspan(0x80000, 0x80000)});
    files.push_back({"blue.ep1", all.first(0x80000)});
    const auto image = cores::neogeo::neo_from_set(files);
    REQUIRE(image);
    CHECK(std::ranges::equal(NeoFile::parse(*image).program, first));
  }
  SECTION("samples for the two parts of the sound chip") {
    const Bytes any_rate(0x80000, 7);
    files.push_back({"201-v21.v21", any_rate});
    const auto image = cores::neogeo::neo_from_set(files);
    REQUIRE(image);
    CHECK(NeoFile::parse(*image).samples_a[0] == 4);
    CHECK(NeoFile::parse(*image).samples_b[0] == 7);
  }
  SECTION("something is missing") {
    files.erase(files.begin());
    files.erase(files.begin());
    CHECK_FALSE(cores::neogeo::neo_from_set(files));
  }
}

TEST_CASE("Neo Geo: the characters at the end of the graphics", "[neogeo]") {
  Bytes graphics(0x40000);
  std::iota(graphics.end() - 0x20000, graphics.end(), std::uint8_t{0});
  const Bytes characters = cores::neogeo::characters_in(graphics, 0x20000);
  CHECK(characters[0] == 0x02);
  CHECK(characters[1] == 0x06);
  CHECK(characters[8] == 0x00);
  CHECK(characters[16] == 0x03);
  CHECK(characters[24] == 0x01);
}

TEST_CASE("Neo Geo: samples with their halves the other way round", "[neogeo]") {
  Bytes samples = {0, 1, 2, 3, 4, 5, 6, 7};
  cores::neogeo::swap_samples(samples, 4);
  CHECK(samples == Bytes{2, 3, 0, 1, 6, 7, 4, 5});
}

TEST_CASE("Neo Geo: cartridges choose their second megabyte", "[neogeo]") {
  Bench bench(0x201, 4);
  bench.insert();
  CHECK(bench.cartridge.read_fixed(0x1000) == 0);
  CHECK(bench.cartridge.read_bank(0x201000, 3) == 0x0101);
  bench.cartridge.write_bank(0x2FFFF0, 2, 3);
  CHECK(bench.cartridge.read_bank(0x201000, 3) == 0x0303);
  bench.cartridge.write_bank(0x2FFFF0, 5, 3); // there is no such one
  CHECK(bench.cartridge.read_bank(0x201000, 3) == 0x0101);
}

TEST_CASE("Neo Geo: the chips on the boards", "[neogeo]") {
  SECTION("Kof98's first words can be covered") {
    Bench bench(0x242, 5);
    bench.insert();
    CHECK(bench.cartridge.read_fixed(0x100) == 0);
    bench.cartridge.write_bank(0x20AAAA, 0x0090, 3);
    CHECK(bench.cartridge.read_fixed(0x100) == 0x00C2);
    CHECK(bench.cartridge.read_fixed(0x102) == 0x00FD);
    CHECK(bench.cartridge.read_fixed(0x104) == 0);
    bench.cartridge.write_bank(0x20AAAA, 0x00F0, 3);
    CHECK(bench.cartridge.read_fixed(0x100) == 0x4E45);
  }
  SECTION("the serializer gives back what went in, two dots at a time") {
    // The answers that Fatal Fury 2 expects
    Bench bench(0x047, 1);
    bench.insert();
    bench.cartridge.write_bank(0x255552, 0x5555, 3);
    CHECK(bench.cartridge.read_bank(0x255550, 3) == 0xFF);
    bench.cartridge.write_bank(0x255550, 0, 3);
    CHECK(bench.cartridge.read_bank(0x255550, 3) == 0x00);
    bench.cartridge.write_bank(0x255550, 0, 3);
    CHECK(bench.cartridge.read_bank(0x255550, 3) == 0xFF);
    bench.cartridge.write_bank(0x256782, 0x1234, 3);
    CHECK(bench.cartridge.read_bank(0x236000, 3) == 0xF0);
    CHECK(bench.cartridge.read_bank(0x236004, 3) == 0x0F);
  }
  SECTION("Metal Slug X is asked for the bits of a table") {
    Bench bench(0x250, 5);
    bench.program(0xDEDD3) = 0xA0; // the byte at DEDD2h
    bench.insert();
    bench.cartridge.write_bank(0x2FFFEA, 0, 3);
    bench.cartridge.write_bank(0x2FFFE2, 1, 3);
    CHECK(bench.cartridge.read_bank(0x2FFFE0, 3) == 1);
    CHECK(bench.cartridge.read_bank(0x2FFFE0, 3) == 0);
    CHECK(bench.cartridge.read_bank(0x2FFFE0, 3) == 1);
    bench.cartridge.write_bank(0x2FFFE0, 0, 3);
    bench.cartridge.write_bank(0x2FFFE2, 0x0FFF, 3);
    bench.ram[0xF00A / 2] = 3;
    CHECK(bench.cartridge.read_bank(0x2FFFE0, 3) == 1);
    bench.ram[0xF00A / 2] = 2;
    CHECK(bench.cartridge.read_bank(0x2FFFE0, 3) == 0);
  }
  SECTION("the SMA: its number, its random ones and its banks") {
    Bench bench(0x251, 9);
    bench.insert();
    CHECK(bench.cartridge.read_bank(0x2FE446, 3) == 0x9A37);
    CHECK(bench.cartridge.read_bank(0x2FFFF8, 3) == 0x2345);
    CHECK(bench.cartridge.read_bank(0x2FFFFA, 3) == 0x468A);
    bench.cartridge.write_bank(0x2FFFF0, 1 << 14, 3);
    CHECK(bench.cartridge.read_bank(0x201000, 3) == 0x0202);
  }
  SECTION("the PVC: colours, and a bank to 256 bytes") {
    Bench bench(0x268, 8);
    bench.program(0x267) = 0x4F;
    bench.insert();
    bench.cartridge.write_bank(0x2FFFE0, 0xD0A5, 3);
    const std::uint16_t green_blue = bench.cartridge.read_bank(0x2FFFE2, 3);
    const std::uint16_t dark_red = bench.cartridge.read_bank(0x2FFFE4, 3);
    CHECK(green_blue == 0x140B);
    CHECK(dark_red == 0x0101);
    bench.cartridge.write_bank(0x2FFFE8, green_blue, 3);
    bench.cartridge.write_bank(0x2FFFEA, dark_red, 3);
    CHECK(bench.cartridge.read_bank(0x2FFFEC, 3) == 0xD0A5);
    bench.cartridge.write_bank(0x2FFFF0, 0x0000, 3);
    bench.cartridge.write_bank(0x2FFFF2, 0x2000, 3);
    CHECK(bench.cartridge.read_bank(0x201000, 3) == 0x0303);
  }
  SECTION("BrezzaSoft's RAM is kept") {
    Bench bench(0x008, 1);
    bench.insert();
    bench.cartridge.write_bank(0x200010, 0x1234, 3);
    bench.cartridge.write_bank(0x200010, 0x5656, 1);
    CHECK(bench.cartridge.read_bank(0x200010, 3) == 0x1256);
    CHECK(bench.cartridge.kept().size() == 0x2000);
  }
}

TEST_CASE("Neo Geo: sets of ROMs start and take their controls", "[neogeo]") {
  for (const char* model : {"export", "japan"}) {
    for (const char* name : {"nam1975", "fatfury1", "viewpoin", "samsho", "mslug", "kof96a", "kof98", "blazstar"}) {
      DYNAMIC_SECTION(model << ", " << name) {
        TestMachine machine("neogeo", model);
        insert_set(machine, name);
        machine.run(900);
        CHECK(machine.run_until([&] { return machine.lit_pixels() > 500; }, 900)); // dark between two scenes
        const auto before = machine.picture();
        machine.press({"P1 Start"}, 10, 200);
        machine.press({"P1 A"}, 10, 200);
        CHECK(machine.rows_changed(before) > 30);
      }
    }
  }
}

TEST_CASE("Neo Geo: the same after going back to a state", "[neogeo][determinism]") {
  TestMachine machine("neogeo", "export");
  insert_set(machine, "puzzledp");
  cores::testing::check_replay(machine, 1200, [](int frame) {
    return frame % 60 < 8 ? std::vector<std::string>{"P1 Start"} : std::vector<std::string>{"P1 Left", "P1 A"};
  });
}
