// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) S. Smith, David Haywood, Fabio Priuli
// Copyright (c) cam900
// Copyright (c) 2022-2026 Rupert Carmichael
// Derived from: MAME @ db241df3f0 src/devices/bus/neogeo/prot_sma.cpp, src/devices/bus/neogeo/prot_pvc.cpp,
// src/devices/bus/neogeo/prot_kof98.cpp, src/devices/bus/neogeo/prot_mslugx.cpp,
// src/devices/bus/neogeo/prot_fatfury2.cpp, src/devices/machine/alpha_8921.cpp Derived from: Geolith @ bb25aaaa35
// src/geo_neo.c, src/geo_m68k.c, src/geo_sma.h Modifications: Copyright (C) 2026 Vitrine contributors

#include "cores/neogeo/cartridge.h"

#include "cores/neogeo/rom_set.h"

#include <algorithm>
#include <bit>
#include <cstddef>

namespace vitrine::cores::neogeo {
namespace {

using FixBanks = devices::SnkLspc::FixBanks;

constexpr std::uint32_t kBankSize = 0x100000;
constexpr std::uint32_t kBankRegister = 0x2FFFF0;
constexpr std::uint16_t kNothing = 0xFFFF;

template <std::size_t Size>
constexpr std::uint32_t pick(std::uint32_t value, const std::array<std::uint8_t, Size>& bits) {
  std::uint32_t result = 0;
  for (const std::uint8_t bit : bits) { // from the highest down
    result = result << 1 | (value >> bit & 1);
  }
  return result;
}

} // namespace

// ---- the SMA chip: a number of six bits hidden in sixteen, for one of these places ----
struct Cartridge::SmaBoard {
  std::array<std::uint32_t, 2> random;
  std::uint32_t bank_register;
  std::array<std::uint8_t, 6> bits;
  std::array<std::uint32_t, 64> banks; // after the first megabyte
};

const std::array<Cartridge::SmaBoard, 6> Cartridge::kSmaBoards = {{
    {{0x2FFFF8, 0x2FFFFA}, // The King of Fighters '99
     0x2FFFF0,
     {5, 12, 10, 8, 6, 14},
     {0x000000, 0x100000, 0x200000, 0x300000, 0x3CC000, 0x4CC000, 0x3F2000, 0x4F2000, 0x407800, 0x507800, 0x40D000,
      0x50D000, 0x417800, 0x517800, 0x420800, 0x520800, 0x424800, 0x524800, 0x429000, 0x529000, 0x42E800, 0x52E800,
      0x431800, 0x531800, 0x54D000, 0x551000, 0x567000, 0x592800, 0x588800, 0x581800, 0x599800, 0x594800, 0x598000}},
    {{0x2FFFCC, 0x2FFFF0}, // Garou, the arcade's
     0x2FFFC0,
     {12, 14, 6, 7, 9, 5},
     {0x000000, 0x100000, 0x200000, 0x300000, 0x280000, 0x380000, 0x2D0000, 0x3D0000, 0x2F0000, 0x3F0000, 0x400000,
      0x500000, 0x420000, 0x520000, 0x440000, 0x540000, 0x498000, 0x598000, 0x4A0000, 0x5A0000, 0x4A8000, 0x5A8000,
      0x4B0000, 0x5B0000, 0x4B8000, 0x5B8000, 0x4C0000, 0x5C0000, 0x4C8000, 0x5C8000, 0x4D0000, 0x5D0000, 0x458000,
      0x558000, 0x460000, 0x560000, 0x468000, 0x568000, 0x470000, 0x570000, 0x478000, 0x578000, 0x480000, 0x580000,
      0x488000, 0x588000, 0x490000, 0x590000, 0x5D0000, 0x5D8000, 0x5E0000, 0x5E8000, 0x5F0000, 0x5F8000, 0x600000}},
    {{0x2FFFCC, 0x2FFFF0}, // Garou
     0x2FFFC0,
     {13, 11, 2, 14, 8, 4},
     {0x000000, 0x100000, 0x200000, 0x300000, 0x280000, 0x380000, 0x2D0000, 0x3D0000, 0x2C8000, 0x3C8000, 0x400000,
      0x500000, 0x420000, 0x520000, 0x440000, 0x540000, 0x598000, 0x698000, 0x5A0000, 0x6A0000, 0x5A8000, 0x6A8000,
      0x5B0000, 0x6B0000, 0x5B8000, 0x6B8000, 0x5C0000, 0x6C0000, 0x5C8000, 0x6C8000, 0x5D0000, 0x6D0000, 0x458000,
      0x558000, 0x460000, 0x560000, 0x468000, 0x568000, 0x470000, 0x570000, 0x478000, 0x578000, 0x480000, 0x580000,
      0x488000, 0x588000, 0x490000, 0x590000, 0x5D8000, 0x6D8000, 0x5E0000, 0x6E0000, 0x5E8000, 0x6E8000, 0x6E8000}},
    {{0x2FFFF8, 0x2FFFFA}, // Metal Slug 3
     0x2FFFE4,
     {9, 3, 6, 15, 12, 14},
     {0x000000, 0x020000, 0x040000, 0x060000, 0x070000, 0x090000, 0x0B0000, 0x0D0000, 0x0E0000, 0x0F0000,
      0x120000, 0x130000, 0x140000, 0x150000, 0x180000, 0x190000, 0x1A0000, 0x1B0000, 0x1E0000, 0x1F0000,
      0x200000, 0x210000, 0x240000, 0x250000, 0x260000, 0x270000, 0x2A0000, 0x2B0000, 0x2C0000, 0x2D0000,
      0x300000, 0x310000, 0x320000, 0x330000, 0x360000, 0x370000, 0x380000, 0x390000, 0x3C0000, 0x3D0000,
      0x400000, 0x410000, 0x440000, 0x450000, 0x460000, 0x470000, 0x4A0000, 0x4B0000, 0x4C0000}},
    {{0x2FFFF8, 0x2FFFFA}, // Metal Slug 3, a second board
     0x2FFFE4,
     {11, 12, 6, 1, 3, 15},
     {0x000000, 0x030000, 0x040000, 0x070000, 0x080000, 0x0A0000, 0x0C0000, 0x0E0000, 0x0F0000, 0x100000,
      0x130000, 0x140000, 0x150000, 0x160000, 0x190000, 0x1A0000, 0x1B0000, 0x1C0000, 0x1F0000, 0x200000,
      0x210000, 0x220000, 0x250000, 0x260000, 0x270000, 0x280000, 0x2B0000, 0x2C0000, 0x2D0000, 0x2E0000,
      0x310000, 0x320000, 0x330000, 0x340000, 0x370000, 0x380000, 0x390000, 0x3A0000, 0x3D0000, 0x3E0000,
      0x400000, 0x410000, 0x440000, 0x450000, 0x460000, 0x470000, 0x4A0000, 0x4B0000, 0x4C0000}},
    {{0x2FFFD8, 0x2FFFDA}, // The King of Fighters 2000
     0x2FFFEC,
     {5, 10, 3, 7, 14, 15},
     {0x000000, 0x100000, 0x200000, 0x300000, 0x3F7800, 0x4F7800, 0x3FF800, 0x4FF800, 0x407800,
      0x507800, 0x40F800, 0x50F800, 0x416800, 0x516800, 0x41D800, 0x51D800, 0x424000, 0x524000,
      0x523800, 0x623800, 0x526000, 0x626000, 0x528000, 0x628000, 0x52A000, 0x62A000, 0x52B800,
      0x62B800, 0x52D000, 0x62D000, 0x52E800, 0x62E800, 0x618000, 0x619000, 0x61A000, 0x61A800}},
}};

// ---- which cartridge it is ----

void Cartridge::insert(std::span<const std::uint8_t> image) {
  program_.clear();
  characters_ = graphics_ = sound_program_ = samples_a_ = samples_b_ = {};
  board_ = Board::Plain;
  fix_banks_ = FixBanks::None;
  wants_mahjong_ = false;
  own_ram_.fill(0);
  if (!image.empty()) {
    const NeoFile file = NeoFile::parse(image);
    program_.resize(file.program.size() / 2);
    for (std::size_t at = 0; at < program_.size(); ++at) {
      program_[at] = static_cast<std::uint16_t>(file.program[at * 2] | file.program[at * 2 + 1] << 8);
    }
    characters_ = file.characters;
    graphics_ = file.graphics;
    sound_program_ = file.sound_program;
    samples_a_ = file.samples_a;
    samples_b_ = file.samples_b;
    find_board(file.number, file.program);
  }
  power_on();
}

// A number has several programs: the boards' first, and those that were changed to do without. A byte tells them apart.
void Cartridge::find_board(std::uint32_t number, std::span<const std::uint8_t> program) {
  const auto has = [&](std::size_t place, std::uint8_t value) {
    return place < program.size() && program[place] == value;
  };
  const bool hidden = program.size() > 0x500000; // the SMA boards' are nine megabytes
  const auto sma = [&](std::size_t which) {
    board_ = Board::Sma;
    sma_ = which;
  };
  switch (number) {
  case 0x006: // Riding Hero
  case 0x019: // League Bowling
  case 0x038: // Thrash Rally
    board_ = Board::Linkable;
    break;
  case 0x008: // Jockey Grand Prix
  case 0x3E7: // V-Liner
  case 0x999:
    board_ = Board::Brezza;
    break;
  case 0x004: // Mahjong Kyoretsuden
  case 0x027: // Minnasan no Okagesamadesu
  case 0x036: // Bakatonosama Mahjong Manyuki
  case 0x048: // and its Kai
    wants_mahjong_ = true;
    break;
  case 0x047: // Fatal Fury 2
  case 0x052: // Super Sidekicks
    board_ = Board::Serializer;
    break;
  case 0x242:
    board_ = Board::Kof98;
    break;
  case 0x250:
    board_ = Board::Mslugx;
    break;
  case 0x151:
  case 0x251:
    if (hidden) {
      sma(0);
    }
    break;
  case 0x253:
    if (has(0xFE481, 0x9F)) {
      sma(2);
      fix_banks_ = FixBanks::Rows;
    } else if (has(0xFE481, 0x41)) {
      sma(1);
      fix_banks_ = FixBanks::Rows;
    }
    break;
  case 0x256:
    fix_banks_ = FixBanks::Rows;
    if (hidden) {
      sma(has(0x141, 0x33) ? 4 : 3);
    }
    break;
  case 0x257:
    fix_banks_ = FixBanks::Characters;
    if (hidden) {
      sma(5);
    }
    break;
  case 0x263: // Metal Slug 4
    if (!has(0x809, 0x0C)) {
      fix_banks_ = FixBanks::Rows;
    }
    break;
  case 0x266: // Matrimelee
    fix_banks_ = FixBanks::Characters;
    break;
  case 0x268: // Metal Slug 5
    if (has(0x267, 0x4F)) {
      board_ = Board::Pvc;
    }
    break;
  case 0x269: // SVC Chaos
    if (has(0x3D25, 0xC4)) {
      fix_banks_ = FixBanks::Characters;
    }
    if (has(0x2F8F, 0xC0)) {
      board_ = Board::Pvc;
    }
    break;
  case 0x271: // The King of Fighters 2003
    if (!has(0x689, 0x10) && !has(0xC1, 0x02)) {
      board_ = Board::Pvc;
      fix_banks_ = FixBanks::Characters;
    }
    break;
  default:
    break;
  }
}

void Cartridge::power_on() {
  choose_bank(0);
  if (board_ != Board::Brezza) {
    own_ram_.fill(0);
  }
  shifted_ = 0;
  random_ = 0x2345;
  command_ = 0;
  counter_ = 0;
  cover_ = 0;
  link_line_ = false;
}

void Cartridge::choose_bank(std::uint32_t number) {
  bank_ = (number + 1) * kBankSize;
  if (bank_ / 2 >= program_.size()) { // a small one's megabyte is there as well
    bank_ = program_.size() * 2 > kBankSize ? kBankSize : 0;
  }
}

// ---- the program ----

std::uint16_t Cartridge::read_fixed(std::uint32_t address) const {
  constexpr std::uint32_t kCovered = 0x100;
  if (cover_ != 0 && (address & ~2U) == kCovered) {
    constexpr std::array<std::array<std::uint16_t, 2>, 2> kCovers = {{{0x00C2, 0x00FD}, {0x4E45, 0x4F2D}}};
    return kCovers[cover_ - 1U][address >> 1 & 1];
  }
  return word(address);
}

std::uint16_t Cartridge::own_word(std::uint32_t address) const {
  const std::size_t at = address & (kOwnRam - 2);
  return static_cast<std::uint16_t>(own_ram_[at] | own_ram_[at + 1] << 8);
}
void Cartridge::put_own_word(std::uint32_t address, std::uint32_t value) {
  const std::size_t at = address & (kOwnRam - 2);
  own_ram_[at] = static_cast<std::uint8_t>(value & 0xFF);
  own_ram_[at + 1] = static_cast<std::uint8_t>(value >> 8 & 0xFF);
}

std::uint16_t Cartridge::read_bank(std::uint32_t address, int lanes) {
  switch (board_) {
  case Board::Linkable:
    if (address == 0x200000) {
      if ((lanes & 2) != 0) {
        link_line_ = !link_line_; // enough for a console alone
      }
      return link_line_ ? 0x0800 : 0;
    }
    break;
  case Board::Brezza:
    if (address < 0x200000 + kOwnRam) {
      return own_word(address);
    }
    return address == 0x2C0000 ? 0xFFC0 : kNothing;
  case Board::Serializer:
    return read_serializer(address);
  case Board::Mslugx:
    if (address >= 0x2FFFE0 && address < kBankRegister) {
      constexpr std::size_t kPlaceInRam = 0xF00A / 2;
      if (command_ == 1) {
        return static_cast<std::uint16_t>(program_bit(counter_++));
      }
      return static_cast<std::uint16_t>(command_ == 0x0FFF ? program_bit(ram_[kPlaceInRam] - 1U) : 0);
    }
    break;
  case Board::Sma: {
    constexpr std::uint32_t kPresence = 0x2FE446;
    if (address == kPresence) {
      return 0x9A37;
    }
    if (std::ranges::find(kSmaBoards[sma_].random, address) != kSmaBoards[sma_].random.end()) {
      return next_random();
    }
    break;
  }
  case Board::Pvc:
    if (address >= 0x2FE000) {
      return own_word(address);
    }
    break;
  default:
    break;
  }
  return peek_bank(address);
}

void Cartridge::write_bank(std::uint32_t address, std::uint16_t value, int lanes) {
  constexpr std::uint32_t kLargestBank = 7;
  switch (board_) {
  case Board::Linkable:
    if (address == 0x200000) {
      return;
    }
    break;
  case Board::Brezza:
    if (address < 0x200000 + kOwnRam) {
      const std::size_t at = address & (kOwnRam - 2);
      if ((lanes & 1) != 0) {
        own_ram_[at] = static_cast<std::uint8_t>(value & 0xFF);
      }
      if ((lanes & 2) != 0) {
        own_ram_[at + 1] = static_cast<std::uint8_t>(value >> 8);
      }
    }
    return;
  case Board::Serializer:
    write_serializer(address, value);
    break;
  case Board::Kof98:
    if (address == 0x20AAAA) {
      cover_ = value == 0x0090 ? 1 : value == 0x00F0 ? 2 : cover_;
      return;
    }
    break;
  case Board::Mslugx:
    if (address >= 0x2FFFE0 && address < kBankRegister) {
      switch (address & 0xE) {
      case 0x0:
        command_ = 0;
        break;
      case 0x2:
      case 0x4:
        command_ |= value;
        break;
      case 0xA:
        command_ = 0;
        counter_ = 0;
        break;
      default:
        break;
      }
      return;
    }
    break;
  case Board::Sma:
    if (address == kSmaBoards[sma_].bank_register) {
      bank_ = kBankSize + kSmaBoards[sma_].banks[pick(value, kSmaBoards[sma_].bits)];
    }
    return;
  case Board::Pvc:
    if (address >= 0x2FE000) {
      write_pvc(address, value, lanes);
    }
    return;
  default:
    break;
  }
  if (address >= kBankRegister) {
    choose_bank(value & kLargestBank);
  }
}

// ---- the chips ----

unsigned Cartridge::program_bit(std::uint32_t number) const {
  constexpr std::uint32_t kTable = 0xDEDD2;
  const std::uint32_t at = kTable + (number >> 3 & 0xFFF);
  const unsigned both = word(at & ~1U);
  return ((at & 1) != 0 ? both : both >> 8) >> (~number & 7) & 1;
}

std::uint16_t Cartridge::next_random() {
  constexpr std::uint16_t kTaps = 0x98EC; // bits 2, 3, 5, 6, 7, 11, 12 and 15
  const auto now = random_;
  random_ = static_cast<std::uint16_t>(random_ << 1 | (std::popcount(static_cast<std::uint16_t>(random_ & kTaps)) & 1));
  return now;
}

// The chip that hands the graphics' dots out, four bits for each of two buses, holds 32 bits. Address lines are its
// inputs.
std::uint16_t Cartridge::read_serializer(std::uint32_t address) const {
  const bool even = (address >> 2 & 1) != 0;
  const bool other_way = (address >> 3 & 1) != 0;
  const auto dots = [&](unsigned lowest) {
    return (shifted_ >> lowest & 1) | (shifted_ >> (lowest + 8) & 1) << 1 | (shifted_ >> (lowest + 16) & 1) << 2 |
           (shifted_ >> (lowest + 24) & 1) << 3;
  };
  const std::uint32_t first = dots(other_way ? 7 : 0);
  const std::uint32_t second = dots(other_way ? 6 : 1);
  const auto turned = [](std::uint32_t nibble) { return (nibble & 3) << 2 | nibble >> 2; };
  return static_cast<std::uint16_t>(turned(even ? second : first) | turned(even ? first : second) << 4);
}

void Cartridge::write_serializer(std::uint32_t address, std::uint16_t value) {
  constexpr std::array<std::uint8_t, 16> kWiring = {15, 11, 14, 10, 13, 9, 12, 8, 7, 3, 6, 2, 5, 1, 4, 0};
  const bool load = (address >> 1 & 1) != 0;
  const bool other_way = (address >> 3 & 1) != 0;
  if (load) {
    shifted_ = pick(address >> 4 & 0xFFFF, kWiring) << 16 | pick(value, kWiring);
  } else if (other_way) {
    shifted_ = shifted_ << 2 & 0xFCFCFCFC;
  } else {
    shifted_ = shifted_ >> 2 & 0x3F3F3F3F;
  }
}

// The PVC chip: RAM whose last words put colours together, take them apart, and choose the bank to 256 bytes.
void Cartridge::write_pvc(std::uint32_t address, std::uint16_t value, int lanes) {
  constexpr std::uint32_t kPacked = 0x1FE0;
  constexpr std::uint32_t kGreenBlue = 0x1FE8;
  constexpr std::uint32_t kDarkRed = 0x1FEA;
  constexpr std::uint32_t kBankLow = 0x1FF0;
  constexpr std::uint32_t kBankHigh = 0x1FF2;
  const std::uint32_t at = address & (kOwnRam - 2);
  const unsigned mask = ((lanes & 2) != 0 ? 0xFF00U : 0U) | ((lanes & 1) != 0 ? 0x00FFU : 0U);
  put_own_word(at, (own_word(at) & ~mask) | (value & mask));
  if (at == kPacked) {
    const unsigned color = own_word(kPacked);
    const unsigned blue = (color & 0x000F) << 1 | (color >> 12 & 1);
    const unsigned green = (color >> 4 & 0x000F) << 1 | (color >> 13 & 1);
    const unsigned red = (color >> 8 & 0x000F) << 1 | (color >> 14 & 1);
    put_own_word(kPacked + 2, green << 8 | blue);
    put_own_word(kPacked + 4, color >> 15 << 8 | red);
  } else if (at == kGreenBlue || at == kDarkRed) {
    const unsigned green_blue = own_word(kGreenBlue);
    const unsigned dark_red = own_word(kDarkRed);
    put_own_word(kDarkRed + 2, (green_blue >> 1 & 0x000F) | (green_blue >> 5 & 0x00F0) | (dark_red << 7 & 0x0F00) |
                                   (green_blue & 1) << 12 | (green_blue >> 8 & 1) << 13 | (dark_red & 1) << 14 |
                                   (dark_red >> 8 & 1) << 15);
  } else if (at == kBankLow || at == kBankHigh) {
    const std::uint32_t low = own_word(kBankLow);
    const std::uint32_t high = own_word(kBankHigh);
    bank_ = (low >> 8 | high << 8) + kBankSize;
    put_own_word(kBankLow, (low & 0xFE00) | 0x00A0);
    put_own_word(kBankHigh, high & 0x7FFF);
  }
}

void Cartridge::sync_state(emu::StateArchive& archive) {
  archive.sync_array("own_ram", std::span(own_ram_));
  archive.sync("bank", bank_);
  archive.sync("shifted", shifted_);
  archive.sync("random", random_);
  archive.sync("command", command_);
  archive.sync("counter", counter_);
  archive.sync("cover", cover_);
  archive.sync("link_line", link_line_);
}

} // namespace vitrine::cores::neogeo
