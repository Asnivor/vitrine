// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Game Boy's chip with programs of a few bytes, and the cartridges' boards.

#include "devices/soc/game_boy/cartridge.h"
#include "devices/soc/game_boy/game_boy_chip.h"
#include "devices/soc/game_boy/sm83_disassembler.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <stdexcept>
#include <vector>

using namespace vitrine::devices;

namespace {

constexpr std::size_t kLogo = 0x104;
constexpr std::size_t kType = 0x147;
constexpr std::size_t kRamSize = 0x149;
constexpr std::size_t kEntry = 0x100;
constexpr std::size_t kBank = 0x4000;

// Every bank of 16K begins with its number.
std::vector<std::uint8_t> image(std::uint8_t type, std::size_t banks, std::uint8_t ram) {
  std::vector<std::uint8_t> rom(banks * kBank);
  for (std::size_t bank = 0; bank < banks; ++bank) {
    rom[bank * kBank] = static_cast<std::uint8_t>(bank);
    rom[bank * kBank + 1] = static_cast<std::uint8_t>(bank >> 8);
  }
  rom[kLogo] = 0xCE; // in the first bank alone: a second one would make it a cartridge of several games
  rom[kType] = type;
  rom[kRamSize] = ram;
  return rom;
}

struct Bench {
  explicit Bench(std::initializer_list<std::uint8_t> program, GameBoyChip::Model model = GameBoyChip::Model::Dmg) {
    auto rom = image(0, 2, 0);
    std::copy(program.begin(), program.end(), rom.begin() + kEntry);
    cartridge.insert(rom);
    synth.set_rates(4'194'304.0, 48'000.0);
    chip = std::make_unique<GameBoyChip>(model, cartridge, synth);
    chip->power_on(0);
  }
  int steps(int count) {
    int ticks = 0;
    for (int step = 0; step < count; ++step) {
      ticks += chip->step();
    }
    return ticks;
  }

  GameBoyCartridge cartridge;
  StereoSynth synth;
  std::unique_ptr<GameBoyChip> chip;
};

} // namespace

TEST_CASE("Game Boy chip: sums, their flags and the time they take", "[game_boy]") {
  // ld a,3Ah; add a,C6h; daa; ld hl,C000h; ld [hl+],a; inc [hl]
  Bench bench({0x3E, 0x3A, 0xC6, 0xC6, 0x27, 0x21, 0x00, 0xC0, 0x22, 0x34});
  CHECK(bench.steps(2) == 4 * 4 * 2); // four cycles
  CHECK(bench.chip->reg(GameBoyChip::kAF) == 0x00B0);
  bench.steps(1);
  CHECK(bench.chip->reg(GameBoyChip::kAF) == 0x6610);
  bench.steps(2);
  CHECK(bench.chip->peek(0xC000) == 0x66);
  CHECK(bench.chip->reg(GameBoyChip::kHL) == 0xC001);
  CHECK(bench.steps(1) == 3 * 4 * 2);
}

TEST_CASE("Game Boy chip: a picture takes 70224 periods", "[game_boy]") {
  Bench bench({0x18, 0xFE}); // jr to itself
  const auto next = [&] {
    int ticks = 0;
    while (!bench.chip->take_picture()) {
      ticks += bench.chip->step();
    }
    return ticks;
  };
  next(); // one was there already
  next(); // the one that the first program ended in
  int four = 0;
  for (int picture = 0; picture < 4; ++picture) {
    four += next();
  }
  CHECK(std::abs(four - 4 * GameBoyChip::kTicksPerFrame) <= 24);
}

TEST_CASE("Game Boy chip: a pixel says which palette it is of", "[game_boy]") {
  // The palettes, of which the second one of the objects is a shade darker, then the picture with objects.
  Bench bench({0x3E, 0xE4, 0xE0, 0x47, 0xE0, 0x48, 0x3E, 0xE8, 0xE0, 0x49, 0x3E, 0x93, 0xE0, 0x40, 0x18, 0xFE});
  for (std::size_t row = 0; row < 8; ++row) { // the second tile is full of colour 1
    bench.chip->video_ram()[0x10 + row * 2] = 0xFF;
  }
  std::ranges::copy(std::array<std::uint8_t, 8>{16, 8, 1, 0, 16, 24, 1, 0x10}, bench.chip->oam().begin());
  while (!bench.chip->take_picture()) {
    bench.chip->step();
  }
  bench.chip->step();
  while (!bench.chip->take_picture()) {
    bench.chip->step();
  }
  const auto& picture = bench.chip->picture();
  CHECK(picture[4] == (4 | 1));
  CHECK(picture[12] == 0);
  CHECK(picture[20] == (8 | 2));
}

TEST_CASE("Game Boy chip: the first program's end by model", "[game_boy]") {
  CHECK(Bench({0}).chip->reg(GameBoyChip::kAF) >> 8 == 0x01);
  CHECK(Bench({0}, GameBoyChip::Model::Pocket).chip->reg(GameBoyChip::kAF) >> 8 == 0xFF);
  const Bench color({0}, GameBoyChip::Model::Color);
  CHECK(color.chip->reg(GameBoyChip::kAF) >> 8 == 0x11);
  CHECK_FALSE(color.chip->color_mode()); // its cartridge doesn't know the Color
}

TEST_CASE("Game Boy cartridges: the boards' banks", "[game_boy]") {
  GameBoyCartridge cartridge;
  const auto high = [&] { return cartridge.peek(0x4000) | cartridge.peek(0x4001) << 8; };
  SECTION("none") {
    cartridge.insert(image(0, 2, 0));
    cartridge.write(0x2000, 0);
    CHECK(high() == 1);
  }
  SECTION("MBC1") {
    cartridge.insert(image(0x03, 128, 3));
    cartridge.write(0x2000, 0); // counts as 1
    CHECK(high() == 1);
    cartridge.write(0x2000, 0x12);
    cartridge.write(0x4000, 2);
    CHECK(high() == 0x52);
    CHECK(cartridge.peek(0) == 0);
    cartridge.write(0x6000, 1);
    CHECK(cartridge.peek(0) == 0x40);
    cartridge.write(0x0000, 0x0A);
    cartridge.write(0xA000, 0x77);
    cartridge.write(0x4000, 1);
    cartridge.write(0xA000, 0x11);
    cartridge.write(0x4000, 2);
    CHECK(cartridge.read(0xA000, 0xFF) == 0x77);
    cartridge.write(0x0000, 0);
    CHECK(cartridge.read(0xA000, 0xFF) == 0xFF);
  }
  SECTION("MBC2") {
    cartridge.insert(image(0x06, 16, 0));
    cartridge.write(0x2100, 7);
    CHECK(high() == 7);
    cartridge.write(0x2000, 0x0A); // without the address's bit 8 it is the RAM's switch
    cartridge.write(0xA000, 0x35);
    CHECK((cartridge.read(0xA200, 0xFF) & 0x0F) == 5);
  }
  SECTION("MBC3") {
    cartridge.insert(image(0x13, 128, 3));
    cartridge.write(0x2000, 0x55);
    CHECK(high() == 0x55);
  }
  SECTION("MBC5") {
    cartridge.insert(image(0x1B, 512, 4));
    cartridge.write(0x2000, 0x23);
    cartridge.write(0x3000, 1);
    CHECK(high() == 0x123);
    cartridge.write(0x2000, 0);
    cartridge.write(0x3000, 0);
    CHECK(high() == 0);
  }
}

TEST_CASE("Game Boy cartridges: MBC3's clock counts the console's seconds", "[game_boy]") {
  GameBoyCartridge cartridge;
  cartridge.insert(image(0x10, 4, 3));
  cartridge.write(0x0000, 0x0A);
  constexpr unsigned kSecond = 8'388'608;
  for (int part = 0; part < 61 * 1024; ++part) {
    cartridge.run(kSecond / 1024, true);
  }
  cartridge.write(0x6000, 0);
  cartridge.write(0x6000, 1);
  cartridge.write(0x4000, 0x08);
  CHECK(cartridge.read(0xA000, 0xFF) == 1);
  cartridge.write(0x4000, 0x09);
  CHECK(cartridge.read(0xA000, 0xFF) == 1);
}

TEST_CASE("Game Boy chip: the Mega Duck's registers", "[game_boy]") {
  std::vector<std::uint8_t> rom(0x18000);
  for (std::size_t bank = 0; bank < rom.size() / kBank; ++bank) {
    rom[bank * kBank + 0x100] = static_cast<std::uint8_t>(bank);
  }
  // ld a,C3h; ldh [10h],a; ldh a,[10h]; ld b,a; ld a,3Fh; ldh [21h],a; ldh a,[21h]; ld c,a; ldh a,[45h]
  constexpr std::array<std::uint8_t, 16> kProgram = {0x3E, 0xC3, 0xE0, 0x10, 0xF0, 0x10, 0x47, 0x3E,
                                                     0x3F, 0xE0, 0x21, 0xF0, 0x21, 0x4F, 0xF0, 0x45};
  std::copy(kProgram.begin(), kProgram.end(), rom.begin());
  GameBoyCartridge cartridge;
  cartridge.insert_mega_duck(rom);
  StereoSynth synth;
  synth.set_rates(4'194'304.0, 48'000.0);
  GameBoyChip chip(GameBoyChip::Model::Dmg, cartridge, synth, GameBoyChip::Registers::MegaDuck);
  chip.power_on(0);
  REQUIRE(chip.reg(GameBoyChip::kPC) == 0);
  for (int step = 0; step < 9; ++step) {
    chip.step();
  }
  CHECK(chip.reg(GameBoyChip::kBC) == 0xC300); // the sound is off, and takes nothing
  CHECK(chip.peek(0xFF10) == 0xC3);
  CHECK(chip.reg(GameBoyChip::kAF) >> 8 == 0x70);

  CHECK(cartridge.peek(0x4100) == 1);
  cartridge.write(0x0001, 3);
  CHECK(cartridge.peek(0x0100) == 0);
  CHECK(cartridge.peek(0x4100) == 3);
  cartridge.write(0xB000, 2);
  CHECK(cartridge.peek(0x0100) == 4);
  CHECK(cartridge.peek(0x4100) == 5);
}

TEST_CASE("Game Boy cartridges: what isn't one is refused", "[game_boy]") {
  GameBoyCartridge cartridge;
  CHECK_THROWS_AS(cartridge.insert({}), std::runtime_error);
  CHECK_THROWS_AS(cartridge.insert(std::vector<std::uint8_t>(GameBoyCartridge::kLargest + 1)), std::runtime_error);
}

TEST_CASE("SM83 disassembler", "[game_boy]") {
  const auto text = [](std::vector<std::uint8_t> bytes) {
    bytes.resize(3);
    return disassemble_sm83(0x150, [&](std::uint16_t at) { return bytes.at(at - 0x150U); }).text;
  };
  CHECK(text({0x2A}) == "ld a, [hl+]");
  CHECK(text({0x20, 0xFE}) == "jr nz, $0150");
  CHECK(text({0xE0, 0x40}) == "ldh [$40], a");
  CHECK(text({0xCB, 0x7E}) == "bit 7, [hl]");
  CHECK(text({0xF8, 0xFE}) == "ld hl, sp - $02");
  CHECK(text({0xCD, 0x34, 0x12}) == "call $1234");
  CHECK(text({0xD3}) == "db $D3");
}
