// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME src/devices/bus/a7800/ (see cartridge.h), copyright-holders Fabio Priuli

#include "cores/atari7800/cartridge.h"

#include "common/sha1.h"

#include <algorithm>
#include <charconv>
#include <string>
#include <string_view>

namespace vitrine::cores::atari7800 {
namespace {

constexpr std::uint8_t kFloating = 0xFF;
constexpr std::size_t kHeader = 128;

using Banks = Board::Banks;

constexpr Board board_of(Banks banks, bool ram = false, bool pokey = false) {
  Board board;
  board.banks = banks;
  board.ram = ram;
  board.pokey_at_4000 = pokey;
  return board;
}
constexpr Board kPlain = {};
constexpr Board kSuperGame = board_of(Banks::SuperGame);
constexpr Board kNineBanks = board_of(Banks::NineBanks);
constexpr Board kActivision = board_of(Banks::Activision);
constexpr Board kAbsolute = board_of(Banks::Absolute);
constexpr Board kWithRam = board_of(Banks::SuperGame, true);
constexpr Board kWithPokey = board_of(Banks::None, false, true);
constexpr Board kSuperGamePokey = board_of(Banks::SuperGame, false, true);
constexpr Board kNineBanksPokey = [] {
  Board board = kNineBanks;
  board.pokey_at_450 = true;
  return board;
}();
constexpr Board kMirroredRam = [] {
  Board board = board_of(Banks::None, true);
  board.mirrored_ram = true;
  return board;
}();

// The games on other boards than their size tells, or with the light gun, by MAME's hash/a7800.xml. The number is the
// first eight bytes of the image's SHA-1.
struct Known {
  std::uint64_t sha1;
  Board board;
  bool light_gun;
};
constexpr std::array<Known, 36> kKnown = {{
    {0x4df3657f57e3086b, kWithPokey, false},                                               // the development card
    {0xa8629fac962cc20b, kNineBanks, true},                                                // Alien Brigade
    {0x990711ae451d901a, kNineBanks, true},       {0x4eb5424360691a38, kWithPokey, false}, // Ballblazer
    {0x1aa1a508ada1521a, kWithPokey, false},      {0xcbcde3d85c8778de, kSuperGame, true},  // Barnyard Blaster
    {0xa5797cf7e747bbd7, kSuperGame, true},       {0xa3eaff991cec9504, kWithPokey, false}, // Beef Drop
    {0x4a850d4b97bea621, kNineBanksPokey, false}, // Bentley Bear's Crystal Quest
    {0xf8ae7da650ad3867, kSuperGamePokey, false}, // Commando
    {0x2bdad24967fe4f54, kSuperGamePokey, false}, {0xf26d292210a91a71, kNineBanks, true},   // Crossbow
    {0xd5e47da88e232cd9, kNineBanks, true},       {0xdf67dad8bbf3813e, kActivision, false}, // Double Dragon
    {0xda7d495ac858c3b1, kActivision, false},     {0x13a18a6b85db6222, kAbsolute, false},   // F-18 Hornet
    {0x673d912b2f9ab7a4, kAbsolute, false},       {0x586b43ca3acd3530, kWithPokey, false},  // Froggie
    {0x5437c0efb63a3499, kWithRam, false},                                                  // Impossible Mission
    {0xa27c0c376ac10245, kWithRam, false},        {0x9770b61472510aba, kWithRam, false},
    {0x472bc12c437b015a, kWithRam, false},                                                // Jinks
    {0xeb16de0c3d5c4e76, kWithRam, false},        {0xe601c45aaa1cc25f, kSuperGame, true}, // Meltdown
    {0xac448f369c3c6334, kSuperGame, true},       {0xfa55d6a366b23791, kWithRam, false},  // Plutos
    {0x17401f85fe8b453a, kActivision, false},                                             // Rampage
    {0x6653022f38e553d4, kMirroredRam, false},                                            // Rescue on Fractalus
    {0xbd7de03a28b168c9, kSuperGame, true},                                               // Sentinel
    {0x6d85a73a56d2f02f, kSuperGame, true},       {0xcd9f6dea96f10226, kWithRam, false},  // Sirius
    {0x31d46b32a2aa8d5b, kWithRam, false},                                                // Summer Games
    {0x53976013986e0ad3, kWithRam, false},                                                // Tower Toppler
    {0x56e1b795e80382ed, kWithRam, false},        {0xb3725d6f0834c68a, kWithRam, false},  // Winter Games
    {0x361501982f4795c2, kWithRam, false},
}};

[[nodiscard]] Board board_by_size(std::size_t size) {
  constexpr std::size_t kUnbanked = 0x10000;
  constexpr std::size_t kNine = 0x24000;
  return size <= kUnbanked ? kPlain : size == kNine ? kNineBanks : kSuperGame;
}

[[nodiscard]] bool has_header(std::span<const std::uint8_t> image) {
  constexpr std::string_view kMark = "ATARI7800";
  return image.size() > kHeader && std::equal(kMark.begin(), kMark.end(), image.begin() + 1,
                                              [](char a, std::uint8_t b) { return static_cast<std::uint8_t>(a) == b; });
}

// The header that collectors have put before the images, whose bits are often wrong where they contradict each other.
[[nodiscard]] Game read_header(std::span<const std::uint8_t> image) {
  constexpr std::size_t kBits = 53;
  constexpr std::size_t kController = 55;
  constexpr std::uint8_t kGun = 2;
  const unsigned bits = static_cast<unsigned>(image[kBits]) << 8 | image[kBits + 1];
  const auto has = [&](unsigned bit) { return (bits >> bit & 1) != 0; };
  constexpr unsigned kBanked = 0x3E;
  Game game;
  Board& board = game.board;
  if (has(8)) {
    board.banks = Banks::Activision;
  } else if (has(9)) {
    board.banks = Banks::Absolute;
  } else if (has(3)) {
    board.banks = Banks::NineBanks;
  } else if ((bits & kBanked) != 0) {
    board.banks = Banks::SuperGame;
  }
  board.pokey_at_4000 = has(0);
  board.ram = has(2) || has(5) || has(7);
  board.two_rams = has(5);
  board.mirrored_ram = has(7);
  board.pokey_at_450 = has(6);
  board.pokey_at_440 = has(10);
  board.pokey_at_800 = has(15);
  game.light_gun = image[kController] == kGun;
  return game;
}

} // namespace

std::optional<Game> find_game(std::span<const std::uint8_t> image) {
  constexpr std::size_t kDigits = 16;
  constexpr int kHexadecimal = 16;
  if (has_header(image)) {
    return read_header(image);
  }
  const std::string digest = sha1_hex(std::as_bytes(image));
  std::uint64_t first = 0;
  std::from_chars(digest.data(), digest.data() + kDigits, first, kHexadecimal);
  const auto known = std::ranges::find(kKnown, first, &Known::sha1);
  if (known != kKnown.end()) {
    return Game{known->board, known->light_gun};
  }
  // What the console itself looks at: the regions that a game is for, and the page where the signed part begins
  constexpr std::size_t kLeast = 0x1000;
  constexpr std::size_t kRegions = 8; // from the end
  constexpr std::size_t kStart = 7;
  if (image.size() < kLeast) {
    return std::nullopt;
  }
  const std::uint8_t regions = image[image.size() - kRegions];
  const std::uint8_t start = image[image.size() - kStart];
  constexpr std::uint8_t kFirstPage = 0x40;
  if ((regions & 0xF0) == 0xF0 && (start & 0x0B) == 0x03 && start >= kFirstPage) {
    return Game{board_by_size(image.size()), false};
  }
  return std::nullopt;
}

void Cartridge::insert(std::span<const std::uint8_t> image, const Board& board) {
  if (has_header(image)) {
    image = image.subspan(kHeader);
  }
  board_ = board;
  rom_.assign(image.begin(), image.end());
  if (board_.banks != Banks::None) {
    constexpr std::size_t kActivisionSize = 0x20000;
    constexpr std::size_t kAbsoluteSize = 0x10000;
    const std::size_t least = board_.banks == Banks::Activision ? kActivisionSize
                              : board_.banks == Banks::Absolute ? kAbsoluteSize
                                                                : 2 * kBank;
    rom_.resize(std::max(least, (rom_.size() + kBank - 1) / kBank * kBank), kFloating);
  }
  power_on();
}

void Cartridge::power_on() {
  latch_ = 0;
  ram_.fill(0);
}

std::size_t Cartridge::ram_place(std::uint16_t address) const {
  constexpr std::uint8_t kSecondRam = 0x20;
  constexpr std::uint16_t kNoA8 = 0x3EFF;
  if (board_.mirrored_ram) {
    return address & kNoA8;
  }
  return (address & (kBank - 1)) + (board_.two_rams && (latch_ & kSecondRam) != 0 ? kBank : 0);
}

bool Cartridge::is_pokey(std::uint16_t address) const {
  const int row = address & 0xFFF0;
  return present() &&
         ((board_.pokey_at_4000 && address >= 0x4000 && address < 0x8000) || (board_.pokey_at_450 && row == 0x0450) ||
          (board_.pokey_at_440 && row == 0x0440) || (board_.pokey_at_800 && row == 0x0800));
}

std::uint8_t Cartridge::read(std::uint16_t address) const {
  if (rom_.empty()) {
    return kFloating;
  }
  const std::size_t quarter = address / kBank; // 1 to 3
  const std::size_t inside = address % kBank;
  if (board_.ram && quarter == 1) {
    return ram_[ram_place(address)];
  }
  const auto bank = [&](std::size_t number) { return rom_[number % banks() * kBank + inside]; };
  switch (board_.banks) {
  case Banks::None: {
    constexpr std::size_t kTop = 0x10000;
    const std::size_t from_top = kTop - address;
    return from_top <= rom_.size() ? rom_[rom_.size() - from_top] : kFloating;
  }
  case Banks::SuperGame: {
    constexpr std::uint8_t kNumber = 0x1F;
    const std::size_t chosen = latch_ & kNumber;
    return bank(quarter == 1 ? banks() - 2 : quarter == 2 ? chosen : banks() - 1);
  }
  case Banks::NineBanks:
    return bank(quarter == 1 ? 0 : quarter == 2 ? latch_ % (banks() - 1) + 1 : banks() - 1);
  case Banks::Activision: {
    constexpr std::size_t kSwitched = 0xA000;
    constexpr std::size_t kLastPart = 0xE000;
    const std::size_t chosen = latch_ & 7;
    return bank(quarter == 1 ? 6 : address >= kSwitched && address < kLastPart ? chosen : 7);
  }
  case Banks::Absolute:
    return bank(quarter != 1 ? quarter : latch_ == 2 ? 1 : 0);
  }
  return kFloating;
}

void Cartridge::write(std::uint16_t address, std::uint8_t value) {
  constexpr std::uint16_t kUpperHalf = 0x8000;
  constexpr std::uint16_t kActivisionSwitch = 0xE000;
  if (rom_.empty()) {
    return;
  }
  if (address < kUpperHalf) {
    if (board_.ram) {
      ram_[ram_place(address)] = value;
    }
    return;
  }
  switch (board_.banks) {
  case Banks::None:
    break;
  case Banks::SuperGame:
  case Banks::NineBanks:
    if (address / kBank == 2) {
      latch_ = value;
    }
    break;
  case Banks::Activision:
    if (address >= kActivisionSwitch) {
      latch_ = address & 7;
    }
    break;
  case Banks::Absolute:
    if (address == kUpperHalf && (value & 3) != 0) {
      latch_ = (value & 1) != 0 ? 1 : 2;
    }
    break;
  }
}

void Cartridge::sync_state(emu::StateArchive& archive) {
  archive.section("cartridge", 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    archive.sync("latch", latch_);
  });
}

} // namespace vitrine::cores::atari7800
