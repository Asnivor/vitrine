// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) Paul Leaman
// Derived from: MAME @ db241df3f0 src/mame/capcom/cps1.cpp, src/mame/capcom/cps1_v.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors

#include "cores/cpschanger/cartridge.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::cores::cpschanger {
namespace {

using Video = devices::Cps1Video;

constexpr std::uint8_t kSprites = Video::kSprites;
constexpr std::uint8_t kScroll1 = Video::kScroll1;
constexpr std::uint8_t kScroll2 = Video::kScroll2;
constexpr std::uint8_t kScroll3 = Video::kScroll3;
constexpr std::uint8_t kAll = Video::kAll;
constexpr std::uint8_t kSpritesAndScroll2 = kSprites | kScroll2;

constexpr std::array<GameFacts, static_cast<std::size_t>(Game::Count)> kGames = {{
    {Controls::Home, true, true, &kWarriorsOfFateKey, {0xFF, 0xFF, 0xFF}, false},
    {Controls::Home, true, false, nullptr, {0xFF, 0xFF, 0xFF}, false},
    {Controls::Arcade, true, true, &kWarriorsOfFateKey, {0xFF, 0xFF, 0xFF}, false},
    // As they left the factory: the difficulty in the middle, and sound without a player
    {Controls::Arcade, false, false, nullptr, {0xFF, 0xF4, 0x9F}, true},
    {Controls::Arcade, false, false, nullptr, {0xFF, 0xFC, 0x9F}, true},
    {Controls::Arcade, false, false, nullptr, {0xFF, 0xF4, 0x9F}, true},
    {Controls::Arcade, false, false, nullptr, {0xFF, 0xFC, 0x9F}, true},
    {Controls::SixButtons, true, false, nullptr, {0xFF, 0xFC, 0x9F}, true},
    {Controls::Quiz, true, false, nullptr, {0xFF, 0xFE, 0xDF}, false},
    {Controls::SlamMasters, true, true, &kSlamMastersKey, {0xFF, 0xFF, 0xFF}, false},
}};

// The CPS-B's number and where it is, the multiplier's factors and product, the layers' order, the four priorities, the
// palette's pages, and the bits that let each scroll through.
constexpr std::array<Video::Registers, static_cast<std::size_t>(Chip::Count)> kChips = {{
    {-1, 0x0000, {-1, -1}, {-1, -1}, 0x26, {0x28, 0x2A, 0x2C, 0x2E}, 0x30, {0x02, 0x04, 0x08}},
    {0x20, 0x0002, {-1, -1}, {-1, -1}, 0x2C, {0x2A, 0x28, 0x26, 0x24}, 0x22, {0x02, 0x04, 0x08}},
    {0x24, 0x0003, {-1, -1}, {-1, -1}, 0x30, {0x2E, 0x2C, 0x2A, 0x28}, 0x26, {0x20, 0x10, 0x08}},
    {0x20, 0x0004, {-1, -1}, {-1, -1}, 0x2E, {0x26, 0x30, 0x28, 0x32}, 0x2A, {0x02, 0x04, 0x08}},
    {0x20, 0x0005, {-1, -1}, {-1, -1}, 0x28, {0x2A, 0x2C, 0x2E, 0x30}, 0x32, {0x02, 0x08, 0x20}},
    {0x32, 0xFFFF, {0x00, 0x02}, {0x04, 0x06}, 0x26, {0x28, 0x2A, 0x2C, 0x2E}, 0x30, {0x02, 0x04, 0x08}},
    {-1, 0xFFFF, {0x1E, 0x1C}, {0x1A, 0x18}, 0x20, {0x2E, 0x2C, 0x2A, 0x28}, 0x30, {0x30, 0x08, 0x30}},
    {-1, 0xFFFF, {0x06, 0x04}, {0x02, 0x00}, 0x20, {0x2E, 0x2C, 0x2A, 0x28}, 0x30, {0x20, 0x12, 0x12}},
    {-1, 0xFFFF, {0x06, 0x04}, {0x02, 0x00}, 0x28, {0x26, 0x24, 0x22, 0x20}, 0x30, {0x20, 0x10, 0x02}},
    {-1, 0xFFFF, {-1, -1}, {-1, -1}, 0x20, {0x2E, 0x2C, 0x2A, 0x28}, 0x30, {0x20, 0x14, 0x14}},
    {-1, 0xFFFF, {-1, -1}, {-1, -1}, 0x22, {0x24, 0x26, 0x28, 0x2A}, 0x2C, {0x10, 0x08, 0x04}},
    {0x2E, 0x0C01, {-1, -1}, {-1, -1}, 0x16, {0x00, 0x02, 0x28, 0x2A}, 0x2C, {0x04, 0x08, 0x10}},
    {0x1E, 0x0C02, {-1, -1}, {-1, -1}, 0x2A, {0x2C, 0x2E, 0x30, 0x32}, 0x1C, {0x04, 0x08, 0x10}},
}};

constexpr std::array<Video::Range, 4> kS224b = {{{kSprites, 0x0000, 0x43FF, 0},
                                                 {kScroll1, 0x4400, 0x4BFF, 0},
                                                 {kScroll3, 0x4C00, 0x5FFF, 0},
                                                 {kScroll2, 0x6000, 0x7FFF, 0}}};
constexpr std::array<Video::Range, 5> kS222b = {{{kSprites, 0x0000, 0x3FFF, 0},
                                                 {kSprites, 0x4000, 0x43FF, 1},
                                                 {kScroll1, 0x4400, 0x4BFF, 1},
                                                 {kScroll3, 0x4C00, 0x5FFF, 1},
                                                 {kScroll2, 0x6000, 0x7FFF, 1}}};
constexpr std::array<Video::Range, 5> kKd29b = {{{kSprites, 0x0000, 0x7FFF, 0},
                                                 {kSprites, 0x8000, 0x8FFF, 1},
                                                 {kScroll2, 0x9000, 0xBFFF, 1},
                                                 {kScroll1, 0xC000, 0xD7FF, 1},
                                                 {kScroll3, 0xD800, 0xFFFF, 1}}};
constexpr std::array<Video::Range, 6> kKd22b = {{{kSprites, 0x0000, 0x3FFF, 0},
                                                 {kSprites, 0x4000, 0x7FFF, 1},
                                                 {kSprites, 0x8000, 0x8FFF, 2},
                                                 {kScroll2, 0x9000, 0xBFFF, 2},
                                                 {kScroll1, 0xC000, 0xD7FF, 3},
                                                 {kScroll3, 0xD800, 0xFFFF, 3}}};
constexpr std::array<Video::Range, 2> kCc63b = {{{kSpritesAndScroll2, 0x0000, 0x7FFF, 0}, {kAll, 0x8000, 0xFFFF, 1}}};
constexpr std::array<Video::Range, 4> kKr63b = {{{kSpritesAndScroll2, 0x0000, 0x7FFF, 0},
                                                 {kScroll1, 0x8000, 0x9FFF, 1},
                                                 {kSpritesAndScroll2, 0x8000, 0xCFFF, 1},
                                                 {kScroll3, 0xD000, 0xFFFF, 1}}};
constexpr std::array<Video::Range, 7> kKr22b = {{{kSpritesAndScroll2, 0x0000, 0x3FFF, 0},
                                                 {kSpritesAndScroll2, 0x4000, 0x7FFF, 1},
                                                 {kSpritesAndScroll2, 0x8000, 0x87FF, 2},
                                                 {kScroll1, 0x8800, 0x97FF, 2},
                                                 {kSpritesAndScroll2, 0x9800, 0xBFFF, 2},
                                                 {kSpritesAndScroll2, 0xC000, 0xCFFF, 3},
                                                 {kScroll3, 0xD000, 0xFFFF, 3}}};
constexpr std::array<Video::Range, 6> kS9263b = {{{kSprites, 0x00000, 0x07FFF, 0},
                                                  {kSprites, 0x08000, 0x0FFFF, 1},
                                                  {kSprites, 0x10000, 0x11FFF, 2},
                                                  {kScroll3, 0x02000, 0x03FFF, 2},
                                                  {kScroll1, 0x04000, 0x04FFF, 2},
                                                  {kScroll2, 0x05000, 0x07FFF, 2}}};
constexpr std::array<Video::Range, 4> kQ522b = {{{kSpritesAndScroll2, 0x0000, 0x3FFF, 0},
                                                 {kSpritesAndScroll2, 0x4000, 0x6FFF, 1},
                                                 {kScroll3, 0x7000, 0x77FF, 1},
                                                 {kScroll1, 0x7800, 0x7FFF, 1}}};
// The later PALs leave it to the game.
constexpr std::array<Video::Range, 4> kInOrder = {{{kAll, 0x00000, 0x07FFF, 0},
                                                   {kAll, 0x08000, 0x0FFFF, 1},
                                                   {kAll, 0x10000, 0x17FFF, 2},
                                                   {kAll, 0x18000, 0x1FFFF, 3}}};

constexpr std::array<Video::Map, static_cast<std::size_t>(Pal::Count)> kPals = {{
    {{0x8000, 0, 0, 0}, kS224b},
    {{0x4000, 0x4000, 0, 0}, kS222b},
    {{0x8000, 0x8000, 0, 0}, kKd29b},
    {{0x4000, 0x4000, 0x4000, 0x4000}, kKd22b},
    {{0x8000, 0x8000, 0, 0}, kCc63b},
    {{0x8000, 0x8000, 0, 0}, kKr63b},
    {{0x4000, 0x4000, 0x4000, 0x4000}, kKr22b},
    {{0x8000, 0x8000, 0x8000, 0}, kS9263b},
    {{0x4000, 0x4000, 0, 0}, kQ522b},
    {{0x8000, 0x8000, 0, 0}, std::span(kInOrder).first(2)},
    {{0x8000, 0x8000, 0x8000, 0}, std::span(kInOrder).first(3)},
    {{0x8000, 0x8000, 0x8000, 0x8000}, kInOrder},
}};

std::size_t read_long(std::span<const std::uint8_t> from, std::size_t at) {
  return from[at] | std::size_t{from[at + 1]} << 8 | std::size_t{from[at + 2]} << 16 | std::size_t{from[at + 3]} << 24;
}

} // namespace

const GameFacts& facts_of(Game game) { return kGames[static_cast<std::size_t>(game)]; }
const Video::Registers& registers_of(Chip chip) { return kChips[static_cast<std::size_t>(chip)]; }
const Video::Map& map_of(Pal pal) { return kPals[static_cast<std::size_t>(pal)]; }

CpsFile CpsFile::parse(std::span<const std::uint8_t> image) {
  if (image.size() < kHeadSize || !std::ranges::equal(image.first(kMagic.size()), kMagic)) {
    throw std::runtime_error("not a .cps file, or all of a game's ROMs from MAME in one archive");
  }
  if (image[5] >= static_cast<std::uint8_t>(Game::Count) || image[6] >= static_cast<std::uint8_t>(Chip::Count) ||
      image[7] >= static_cast<std::uint8_t>(Pal::Count)) {
    throw std::runtime_error("the .cps file is for a board that isn't known here");
  }
  CpsFile file;
  file.game = static_cast<Game>(image[5]);
  file.chip = static_cast<Chip>(image[6]);
  file.pal = static_cast<Pal>(image[7]);
  file.player3 = image[8];
  file.player4 = image[9];
  constexpr std::size_t kSizes = 16;
  constexpr std::size_t kVectors = 8;
  constexpr std::size_t kLeastSound = 0x8000;
  std::size_t at = kHeadSize;
  std::size_t size_at = kSizes;
  for (auto* part : {&file.program, &file.sound_program, &file.samples, &file.graphics}) {
    const std::size_t size = read_long(image, size_at);
    if (size > image.size() - at) {
      throw std::runtime_error("the .cps file isn't whole");
    }
    *part = image.subspan(at, size);
    at += size;
    size_at += 4;
  }
  if (file.program.size() < kVectors || file.sound_program.size() < kLeastSound) {
    throw std::runtime_error("the .cps file has no program");
  }
  return file;
}

} // namespace vitrine::cores::cpschanger
