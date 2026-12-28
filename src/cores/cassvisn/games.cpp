// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) 2024 猫大名ねこ猫
// Derived from: PD777 @ 27a1daa839 source/core/romSetup.cpp (each cartridge's wires, the slanted characters)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written as a table.

#include "cores/cassvisn/games.h"

#include "common/sha1.h"

#include <algorithm>
#include <string>

namespace vitrine::cores::cassvisn {
namespace {

constexpr std::array<std::uint8_t, 5> kYosakuSlants{0x30, 0x40, 0x48, 0x50, 0x60};
constexpr std::array<std::uint8_t, 1> kBaseballSlants{0x30};
constexpr std::array<std::uint8_t, 1> kVaderSlants{0x58};
constexpr std::array<std::uint8_t, 4> kPakPakSlants{0x40, 0x48, 0x50, 0x58};

constexpr std::array<std::uint8_t, kColumns> kStartAndSelect{0x01, 0, 0, 0x08, 0, 0, 0};
constexpr std::array<std::uint8_t, kColumns> kFourPushes{0x01, 0, 0, 0x08, 0, 0x04, 0x02};
constexpr std::array<std::uint8_t, kColumns> kOnePush{0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x20};

constexpr Directions kMaze{0b0001, 0b0010, 0b0100, 0b1000};
constexpr Directions kLadders{0, 0, 0b0101, 0b1010};

constexpr Game kGames[] = {
    // Yosaku, Baseball, Galaxian
    {"321262b6dd67789e03db8f03160cb1819529f43c", {1, 1, 2, 2, 0}, kStraight, kYosakuSlants, {}},
    {"e30f5ce85d8e2419025d52a7c733be2c127cc24f", {1, 0, 2, 0, 2}, kStraight, kBaseballSlants, {}},
    {"e8f0312de0d7f0934a66192c1aaa2c802532b021", {1, 1, 1, 1, 0}, kOnePush, {}, {}},
    // Big Sports 12, Battle Vader, PakPak Monster
    {"c59f6febf5f51eebc0cc8d288df6b5319510ecbf", {1, 0, 0, 0, 0}, kStartAndSelect, {}, {}},
    {"1c5774113c554e26e8d0b7002d2f7b9d79107c82", {1, 1, 2, 2, 0}, kStraight, kVaderSlants, {}},
    {"4393b21d3ef4e98ebf8d25ffb9b3f287fbbb23cb", {1, 0, 2, 1, 0}, kFourPushes, kPakPakSlants, kMaze},
    // New Baseball, Monster Mansion, Astro Command
    {"e783cb265618c598ad614bf29c833f3e47ee6487", {1, 0, 2, 0, 2}, kStraight, kBaseballSlants, {}},
    {"4f4c25fa9f96a345f7128ff0b52de315117da549", {1, 1, 2, 2, 0}, kStraight, {}, kLadders},
    {"6fc01434fd92172eeaa7600742525ed69ecb90c2", {1, 1, 2, 2, 0}, kStraight, {}, {}},
    // Monster Block, Elevator Panic
    {"dd629bd43bea70ece9f9cd25b70eeef1caf72828", {1, 0, 2, 1, 0}, kFourPushes, {}, kMaze},
    {"e5e602a7c5dd2725b67235d401203ddd398bee9b", {1, 1, 2, 2, 0}, kStraight, {}, kLadders},
    {},
};

} // namespace

const Game& find_game(std::span<const std::uint8_t> patterns) {
  const std::string hash = sha1_hex(std::as_bytes(patterns));
  const auto found = std::ranges::find(kGames, std::string_view(hash), &Game::patterns);
  return found != std::end(kGames) ? *found : kGames[std::size(kGames) - 1];
}

} // namespace vitrine::cores::cassvisn
