// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// The table is worked out from MAME's hash/microvision.xml (CC0-1.0).

#include "cores/microvision/cartridges.h"

#include "common/sha1.h"

#include <algorithm>
#include <string>
#include <string_view>

namespace vitrine::cores::microvision {
namespace {

struct Known {
  std::string_view sha1;
  Chip chip;
  int clock_hz;
  bool straight;
  bool knob;
  unsigned buttons;
};

// clang-format off
constexpr Known kKnown[] = {
    {"515040a3bf6386590c025e12a9512c98efdd7e1e", Chip::Tms1100, 500000, true, true, 0x555}, // Alien Raiders, 1981
    {"c1b52a081c7fe6a51c5cfe41a4d446f1f8cfe24e", Chip::Tms1100, 500000, false, true, 0x555}, // Baseball, 1980
    {"30203278d7f2b0817e59bdf7e451be2d64a90f5a", Chip::Tms1100, 500000, false, true, 0x454}, // Block Buster, 1979
    {"93ffb75b82d1f48f451e0e1158d5a8d1cd465fe5", Chip::Tms1100, 500000, true, false, 0x858}, // Bowling, 1979
    {"e93d848784205ab49234ad26718e04d267b776ed", Chip::Tms1100, 500000, true, true, 0x555}, // Connect Four (TMS1100 version), 1979
    {"971f9117dc809f7b9796134208b47ea34990ae71", Chip::I8021, 3000000, false, true, 0x555}, // Connect Four (8021 version), 1979
    {"a8dabd296aefc46849db2b7d2d8e0de7c77b5b38", Chip::Tms1100, 500000, true, false, 0xAFA}, // Cosmic hunter, 1981
    {"9e53bd7e9b718ced3bffbdd50cf9ea1547183ea3", Chip::Tms1100, 550000, false, false, 0xFFF}, // Mindbuster, 1979
    {"e477d49fc835649164cff5ed158ee31dcf244efc", Chip::Tms1100, 550000, false, false, 0xAEA}, // Star Trek: Phaser Strike, 1979
    {"7ba8460369e1bb0708b0ef076342774059fd03d2", Chip::Tms1100, 550000, false, true, 0x454}, // Pinball, 1979
    {"1f95ecf3b1ec6a17db92e1ae903be269aa0b47d8", Chip::Tms1100, 350000, true, false, 0xFFF}, // Sea Duel, 1980
    {"1b758369849cc7dea3918774244f747895607377", Chip::Tms1100, 500000, true, true, 0x404}, // Super Blockbuster, 1982
    {"d49522dbe265e71b86488b5533d01bc9050811c9", Chip::Tms1100, 500000, true, false, 0xAAA}, // Vegas Slots, 1979
    {"6e3d2f47c836c43e8a3e74fffe30a64964e8df8c", Chip::I8021, 3000000, false, false, 0xFFF}, // MicroBird, 2018
    {"a1318228235189c9dcdc567a4b71bc82301ee5b4", Chip::Tms1100, 500000, true, false, 0xFFF}, // Tetris (TMS1100 version), 2019
    {"0ce4fd165e12585ca70b86333262576ec2edc880", Chip::I8021, 3000000, false, false, 0xFFF}, // Tetris (8021 version), 2018
};
// clang-format on

} // namespace

Cartridge read_cartridge(std::span<const std::uint8_t> image) {
  Cartridge cartridge;
  cartridge.chip = image.size() == kI8021Size ? Chip::I8021 : Chip::Tms1100;
  cartridge.clock_hz = cartridge.chip == Chip::I8021 ? kI8021Clock : kTms1100Clock;
  const std::string sha1 = sha1_hex(std::as_bytes(image));
  if (const auto known = std::ranges::find(kKnown, sha1, &Known::sha1); known != std::end(kKnown)) {
    cartridge.clock_hz = known->clock_hz;
    cartridge.straight = known->straight;
    cartridge.knob = known->knob;
    cartridge.buttons = known->buttons;
  }
  return cartridge;
}

} // namespace vitrine::cores::microvision
